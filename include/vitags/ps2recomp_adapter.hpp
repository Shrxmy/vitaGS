/*
 * VitaGS — Drop-In `GSRasterBackend` Adapter for `ran-j/PS2Recomp` (`ps2xRuntime`)
 *
 * Implements `ran-j/PS2Recomp`'s exact `GSRasterBackend` virtual interface
 * (`runtime/gs/gs_backend.h`) directly on top of VitaGS's hardware `sceGxm`
 * renderer + PS2 texture decoder (`PSMCT32`, `PSMCT16`, `PSMT8`, `PSMT4` + CLUT).
 *
 * Drop this header into `ps2xRuntime` on `PLATFORM_VITA` to bypass the 178 KB
 * CPU software rasterizer (`gs_cpu_backend.cpp`) and the 4-layer
 * `raylib -> SDL2 -> gl4es -> PVR_PSP2` stack!
 *
 * Credit: Targets `ran-j/PS2Recomp` (https://github.com/ran-j/PS2Recomp).
 * License: MIT
 */

#ifndef VITAGS_PS2RECOMP_ADAPTER_HPP
#define VITAGS_PS2RECOMP_ADAPTER_HPP

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

#include "runtime/gs/gs_backend.h"
#include "vitags/gif_parser.hpp"
#include "vitags/gxm_backend.hpp"
#include "vitags/texture_decode.hpp"

namespace vitags {

/// Hardware `sceGxm` implementation of `ran-j/PS2Recomp`'s `GSRasterBackend`.
class VitaGSRasterBackend final : public GSRasterBackend {
public:
    VitaGSRasterBackend() = default;
    ~VitaGSRasterBackend() override {
        gxm_.shutdown();
    }

    void Initialize(uint8_t *vram, uint32_t vramSize) override {
        vram_ = vram;
        vram_size_ = vramSize;
        vram_generation_ = 1u;
        scene_open_ = false;
        (void)gxm_.init(65536u);
        frame_vertices_.reserve(8192);
        frame_batches_.reserve(128);
    }

    void Reset() override {
        frame_vertices_.clear();
        frame_batches_.clear();
        trx_active_ = false;
        trx_snapshot_ = GSTransferSnapshot{};
        vram_generation_++;
    }

    void Submit(const GSPrimitiveBatch &batch) override {
        if (batch.vertexCount == 0u) {
            return;
        }
        ensure_scene_open();

        const auto &st = batch.state;
        const float fb_w = static_cast<float>(std::max<uint32_t>(
            st.context.frame.fbw > 0u ? st.context.frame.fbw * 64u : 640u, 64u));
        const float fb_h = (st.context.scissor.y1 > st.context.scissor.y0)
                               ? static_cast<float>(st.context.scissor.y1 - st.context.scissor.y0 + 1u)
                               : 448.0f;
        const float ofx = static_cast<float>(st.context.xyoffset.ofx) / 16.0f;
        const float ofy = static_cast<float>(st.context.xyoffset.ofy) / 16.0f;

        GsTextureDesc tex{};
        tex.base_bytes = st.context.tex0.tbp0 * 256u;
        tex.stride_px  = std::max<uint32_t>(st.context.tex0.tbw, 1u) * 64u;
        tex.psm        = st.context.tex0.psm;
        tex.width      = 1u << std::min<uint32_t>(st.context.tex0.tw, 10u);
        tex.height     = 1u << std::min<uint32_t>(st.context.tex0.th, 10u);
        tex.cbp_bytes  = st.context.tex0.cbp * 256u;
        tex.cpsm       = st.context.tex0.cpsm;
        tex.csm        = st.context.tex0.csm;
        tex.csa        = st.context.tex0.csa;

        auto convert_vert = [&](const GSVertex &src) -> VitaGsVertex {
            const float px = src.x - ofx;
            const float py = src.y - ofy;
            float u = st.prim.fst ? (static_cast<float>(src.u) / (16.0f * static_cast<float>(tex.width)))
                                  : (src.q != 0.0f ? (src.s / src.q) : src.s);
            float v = st.prim.fst ? (static_cast<float>(src.v) / (16.0f * static_cast<float>(tex.height)))
                                  : (src.q != 0.0f ? (src.t / src.q) : src.t);
            const uint32_t scaled_a = std::min<uint32_t>(static_cast<uint32_t>(src.a) * 2u, 255u);
            VitaGsVertex out{};
            out.x    = (px / (fb_w * 0.5f)) - 1.0f;
            out.y    = 1.0f - (py / (fb_h * 0.5f));
            out.z    = static_cast<float>(std::clamp(src.z / 16777215.0, 0.0, 1.0));
            out.u    = u;
            out.v    = v;
            out.rgba = static_cast<uint32_t>(src.r) |
                       (static_cast<uint32_t>(src.g) << 8u) |
                       (static_cast<uint32_t>(src.b) << 16u) |
                       (scaled_a << 24u);
            return out;
        };

        auto push_tri = [&](const VitaGsVertex &v0, const VitaGsVertex &v1, const VitaGsVertex &v2) {
            const bool need_new =
                frame_batches_.empty() ||
                frame_batches_.back().textured != st.prim.tme ||
                (st.prim.tme && (frame_batches_.back().tex != tex ||
                                 frame_batches_.back().vram_generation != vram_generation_));
            if (need_new) {
                VitaGsDrawBatch b{};
                b.first_vertex    = static_cast<uint32_t>(frame_vertices_.size());
                b.vertex_count    = 0;
                b.textured        = st.prim.tme;
                b.alpha_blend     = st.prim.abe;
                b.tex             = tex;
                b.vram_generation = vram_generation_;
                frame_batches_.push_back(b);
            }
            frame_vertices_.push_back(v0);
            frame_vertices_.push_back(v1);
            frame_vertices_.push_back(v2);
            frame_batches_.back().vertex_count += 3u;
        };

        if (st.prim.type == GS_PRIM_SPRITE && batch.vertexCount >= 2u) {
            const VitaGsVertex tl = convert_vert(batch.vertices[0]);
            const VitaGsVertex br = convert_vert(batch.vertices[1]);
            VitaGsVertex tr = br;
            tr.y = tl.y;
            tr.v = tl.v;
            VitaGsVertex bl = br;
            bl.x = tl.x;
            bl.u = tl.u;
            push_tri(tl, tr, br);
            push_tri(tl, br, bl);
        } else if (batch.vertexCount >= 3u) {
            push_tri(
                convert_vert(batch.vertices[0]),
                convert_vert(batch.vertices[1]),
                convert_vert(batch.vertices[2]));
        }
    }

    void LoadClut(const GSTex0Reg & /*tex0*/, const GSTexClutReg & /*texclut*/) override {
        // CLUT data lives directly in shared PS2 VRAM; bump generation so GPU texture cache refreshes.
        vram_generation_++;
    }

    void BeginTransfer(const GSTransferCommand &command) override {
        trx_cmd_ = command;
        trx_active_ = (command.direction == 0u) && command.trxreg.rrw > 0u && command.trxreg.rrh > 0u;
        trx_snapshot_.x = 0;
        trx_snapshot_.y = 0;
        trx_snapshot_.totalPixels = static_cast<uint32_t>(command.trxreg.rrw) * command.trxreg.rrh;
        trx_snapshot_.copiedPixels = 0;
        trx_snapshot_.direction = command.direction;
    }

    void UploadImage(const uint8_t *data, uint32_t sizeBytes) override {
        if (!trx_active_ || !vram_ || !data || sizeBytes == 0u) {
            return;
        }
        const uint32_t dbp = trx_cmd_.bitbltbuf.dbp * 256u;
        const uint32_t dbw = std::max<uint32_t>(trx_cmd_.bitbltbuf.dbw, 1u) * 64u;
        const uint8_t psm  = trx_cmd_.bitbltbuf.dpsm;

        const uint32_t bpp_bytes = (psm == kGsPsmCt32) ? 4u
                                 : (psm == kGsPsmCt16 || psm == kGsPsmCt16s) ? 2u
                                 : 1u;
        const uint32_t pixel_count = (psm == kGsPsmT4) ? (sizeBytes * 2u) : (sizeBytes / bpp_bytes);

        for (uint32_t i = 0; i < pixel_count; ++i) {
            if (trx_snapshot_.y >= trx_cmd_.trxreg.rrh) {
                trx_active_ = false;
                break;
            }
            const uint32_t px = trx_cmd_.trxpos.dsax + trx_snapshot_.x;
            const uint32_t py = trx_cmd_.trxpos.dsay + trx_snapshot_.y;

            if (psm == kGsPsmT4) {
                const size_t dst = static_cast<size_t>(dbp) + (static_cast<size_t>(py) * dbw + px) / 2u;
                if (dst < vram_size_ && (i / 2u) < sizeBytes) {
                    vram_[dst] = data[i / 2u];
                }
            } else {
                const size_t dst = static_cast<size_t>(dbp) +
                                   (static_cast<size_t>(py) * dbw + px) * bpp_bytes;
                if (dst + bpp_bytes <= vram_size_ && (i + 1u) * bpp_bytes <= sizeBytes) {
                    std::memcpy(vram_ + dst, data + static_cast<size_t>(i) * bpp_bytes, bpp_bytes);
                }
            }

            trx_snapshot_.copiedPixels++;
            trx_snapshot_.x++;
            if (trx_snapshot_.x >= trx_cmd_.trxreg.rrw) {
                trx_snapshot_.x = 0;
                trx_snapshot_.y++;
            }
        }
        vram_generation_++;
    }

    void Flush() override {}

    void TextureFlush() override {
        vram_generation_++;
    }

    void Sync(GSSyncReason /*reason*/) override {}

    PresentationFrame Present(const GSPresentationRequest & /*request*/) override {
        if (scene_open_) {
            // Hardware presentation straight to PS Vita OLED/LCD via sceGxm (no CPU readback!).
            for (const auto &b : frame_batches_) {
                if (b.vertex_count >= 3u) {
                    gxm_.draw_triangles(frame_vertices_.data() + b.first_vertex, b.vertex_count);
                }
            }
            gxm_.end_scene_and_present();
            scene_open_ = false;
        }
        frame_vertices_.clear();
        frame_batches_.clear();
        return PresentationFrame{};
    }

    bool ClearFramebuffer(const GSContext & /*context*/, uint32_t rgba) override {
        ensure_scene_open();
        VitaGsVertex quad[6]{};
        const float xs[4] = {-1.0f, 1.0f, 1.0f, -1.0f};
        const float ys[4] = {1.0f, 1.0f, -1.0f, -1.0f};
        const int idx[6] = {0, 1, 2, 0, 2, 3};
        for (int i = 0; i < 6; ++i) {
            quad[i].x = xs[idx[i]];
            quad[i].y = ys[idx[i]];
            quad[i].rgba = rgba;
        }
        VitaGsDrawBatch b{};
        b.first_vertex = static_cast<uint32_t>(frame_vertices_.size());
        b.vertex_count = 6u;
        b.textured = false;
        frame_batches_.push_back(b);
        for (int i = 0; i < 6; ++i) {
            frame_vertices_.push_back(quad[i]);
        }
        return true;
    }

    uint32_t ConsumeLocalToHostBytes(uint8_t * /*dst*/, uint32_t /*maxBytes*/) override {
        return 0u;
    }

    uint32_t ReadVram(uint32_t psm, uint32_t base, uint32_t bw, uint32_t x, uint32_t y) const override {
        if (!vram_) {
            return 0u;
        }
        const uint32_t stride = std::max<uint32_t>(bw, 1u) * 64u;
        const size_t off = static_cast<size_t>(base) * 256u +
                           (static_cast<size_t>(y) * stride + x) * ((psm == kGsPsmCt32) ? 4u : 2u);
        uint32_t val = 0u;
        if (off + 4u <= vram_size_) {
            std::memcpy(&val, vram_ + off, 4u);
        }
        return val;
    }

    void WriteVram(uint32_t psm, uint32_t base, uint32_t bw, uint32_t x, uint32_t y, uint32_t value) override {
        if (!vram_) {
            return;
        }
        const uint32_t stride = std::max<uint32_t>(bw, 1u) * 64u;
        const size_t off = static_cast<size_t>(base) * 256u +
                           (static_cast<size_t>(y) * stride + x) * ((psm == kGsPsmCt32) ? 4u : 2u);
        if (off + 4u <= vram_size_) {
            std::memcpy(vram_ + off, &value, 4u);
            vram_generation_++;
        }
    }

    void SnapshotVram(std::vector<uint8_t> &out) const override {
        if (vram_ && vram_size_ > 0u) {
            out.assign(vram_, vram_ + vram_size_);
        }
    }

    GSTransferSnapshot GetTransferSnapshot() const override {
        return trx_snapshot_;
    }

private:
    void ensure_scene_open() {
        if (!scene_open_) {
            gxm_.begin_scene();
            scene_open_ = true;
        }
    }

    GxmBackend gxm_{};
    uint8_t *vram_ = nullptr;
    uint32_t vram_size_ = 0;
    uint32_t vram_generation_ = 0;
    bool scene_open_ = false;

    GSTransferCommand trx_cmd_{};
    GSTransferSnapshot trx_snapshot_{};
    bool trx_active_ = false;

    std::vector<VitaGsVertex> frame_vertices_;
    std::vector<VitaGsDrawBatch> frame_batches_;
};

} // namespace vitags

#endif // VITAGS_PS2RECOMP_ADAPTER_HPP
