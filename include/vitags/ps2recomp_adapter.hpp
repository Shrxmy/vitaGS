/*
 * VitaGS — Drop-In Hardware `GSRasterBackend` Adapter for `ran-j/PS2Recomp`
 *
 * Implements `ran-j/PS2Recomp`'s `GSRasterBackend` virtual interface
 * (`runtime/gs/gs_backend.h`) directly on top of VitaGS's PowerVR SGX `sceGxm`
 * renderer + PS2 texture decoder (`PSMCT32`, `PSMCT16`, `PSMT8`, `PSMT4` + CLUT).
 *
 * Threading model:
 *   - `gameThread` calls `Submit()`, `UploadImage()`, `ClearFramebuffer()`, etc.
 *     which record vertices/batches under `mutex_` and write to shared PS2 VRAM.
 *   - Main thread calls `Present()` (inside `UploadFrame`) which atomically swaps
 *     the completed frame into `render_vertices_`/`render_batches_`, then
 *     `draw_to_gxm()` submits all batches directly to `sceGxm` inside `BeginDrawing()`.
 *
 * Credit: Targets `ran-j/PS2Recomp` (https://github.com/ran-j/PS2Recomp).
 * License: MIT
 */

#ifndef VITAGS_PS2RECOMP_ADAPTER_HPP
#define VITAGS_PS2RECOMP_ADAPTER_HPP

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <mutex>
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
    ~VitaGSRasterBackend() override = default;

    void Initialize(uint8_t *vram, uint32_t vramSize) override {
        std::lock_guard<std::mutex> lock(mutex_);
        vram_ = vram;
        vram_size_ = vramSize;
        vram_generation_ = 1u;
        pending_vertices_.reserve(8192);
        pending_batches_.reserve(128);
        render_vertices_.reserve(8192);
        render_batches_.reserve(128);
    }

    void Reset() override {
        std::lock_guard<std::mutex> lock(mutex_);
        pending_vertices_.clear();
        pending_batches_.clear();
        trx_active_ = false;
        trx_snapshot_ = GSTransferSnapshot{};
        z_max_seen_ = 65535.0;
        vram_generation_++;
    }

    void Submit(const GSPrimitiveBatch &batch) override {
        if (batch.vertexCount == 0u) {
            return;
        }
        std::lock_guard<std::mutex> lock(mutex_);

        const auto &st = batch.state;
        const float fb_w = static_cast<float>(std::max<uint32_t>(
            st.context.frame.fbw > 0u ? st.context.frame.fbw * 64u : 640u, 64u));
        const float fb_h = (st.context.scissor.y1 > st.context.scissor.y0)
                               ? static_cast<float>(st.context.scissor.y1 - st.context.scissor.y0 + 1u)
                               : 448.0f;
        const float ofx = static_cast<float>(st.context.xyoffset.ofx) / 16.0f;
        const float ofy = static_cast<float>(st.context.xyoffset.ofy) / 16.0f;

        // Keep 4:3 PS2 aspect ratio centered on PS Vita's 16:9 (960x544) OLED.
        constexpr float kAspectX = (640.0f / 448.0f) / (960.0f / 544.0f);

        // PS2 GS TEST_1: bit 16 = ZTE, bits 17..18 = ZTST (0=NEVER, 1=ALWAYS, 2=GEQUAL, 3=GREATER)
        const bool zte = ((st.context.test >> 16u) & 1u) != 0u;
        const uint32_t ztst = static_cast<uint32_t>((st.context.test >> 17u) & 3u);
        const bool is_sprite = (st.prim.type == GS_PRIM_SPRITE);
        const bool depth_test = zte && (ztst >= 2u) && !is_sprite;
        const bool depth_write = (st.context.zbuf.zmask == 0u) && !is_sprite;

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
            const float u = st.prim.fst
                                ? (static_cast<float>(src.u) / (16.0f * static_cast<float>(tex.width)))
                                : (src.q != 0.0f ? (src.s / src.q) : src.s);
            const float v = st.prim.fst
                                ? (static_cast<float>(src.v) / (16.0f * static_cast<float>(tex.height)))
                                : (src.q != 0.0f ? (src.t / src.q) : src.t);
            // PS2 GS color channels peak at 0x80 for textured/modulate and 0xFF for solid;
            // scale alpha 0x80 -> 0xFF for sceGxm blending.
            const uint32_t scaled_a = std::min<uint32_t>(static_cast<uint32_t>(src.a) * 2u, 255u);
            // PS2 uses larger-Z = closer (ZGEQUAL), and many PS2 games leave ZBUF.psm = PSMZ32
            // while only feeding 16-bit or 24-bit Z into XYZ2! Auto-scaling the Z divisor
            // (65535 -> 16777215 -> 4294967295) gives every game full 24-bit S8D24 precision
            // and maps cleanly into [0.02, 0.98] — strictly away from the z=0.999 clear quad!
            if (src.z > z_max_seen_) {
                if (src.z > 16777215.0) {
                    z_max_seen_ = 4294967295.0;
                } else if (src.z > 65535.0) {
                    z_max_seen_ = 16777215.0;
                }
            }
            const float norm_z = static_cast<float>(std::clamp(src.z / z_max_seen_, 0.0, 1.0));
            VitaGsVertex out{};
            out.x    = ((px / (fb_w * 0.5f)) - 1.0f) * kAspectX;
            out.y    = 1.0f - (py / (fb_h * 0.5f));
            out.z    = 0.98f - norm_z * 0.96f;
            out.u    = u;
            out.v    = v;
            out.rgba = static_cast<uint32_t>(src.r) |
                       (static_cast<uint32_t>(src.g) << 8u) |
                       (static_cast<uint32_t>(src.b) << 16u) |
                       (scaled_a << 24u);
            return out;
        };

        auto push_tri = [&](const VitaGsVertex &v0, const VitaGsVertex &v1, const VitaGsVertex &v2) {
            uint32_t tex_slot = 0u;
            if (st.prim.tme && vram_) {
                tex_slot = snapshot_texture_locked(tex);
            }
            const bool need_new =
                pending_batches_.empty() ||
                pending_batches_.back().textured != st.prim.tme ||
                pending_batches_.back().depth_test != depth_test ||
                pending_batches_.back().depth_write != depth_write ||
                (st.prim.tme && pending_batches_.back().vram_generation != tex_slot);
            if (need_new) {
                VitaGsDrawBatch b{};
                b.first_vertex    = static_cast<uint32_t>(pending_vertices_.size());
                b.vertex_count    = 0;
                b.textured        = st.prim.tme;
                b.alpha_blend     = st.prim.abe;
                b.depth_test      = depth_test;
                b.depth_write     = depth_write;
                b.tex             = tex;
                // Store the pre-decoded texture index in `vram_generation` so `draw_batch_list`
                // binds the exact VRAM snapshot from the moment this batch was submitted!
                b.vram_generation = tex_slot;
                pending_batches_.push_back(b);
            }
            pending_vertices_.push_back(v0);
            pending_vertices_.push_back(v1);
            pending_vertices_.push_back(v2);
            pending_batches_.back().vertex_count += 3u;
        };

        if (is_sprite && batch.vertexCount >= 2u) {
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
        // LoadClut reads a palette from VRAM into GS's internal CLUT cache; it does NOT
        // mutate VRAM, and `GsTextureDesc::operator==` already keys on cbp/cpsm/csm/csa!
        // Bumping vram_generation_ here caused PSMCT32 draws (which write TEX0_1 every cube)
        // to duplicate the exact same 256 KiB texture 27 times per frame and wrap CDRAM!
    }

    void BeginTransfer(const GSTransferCommand &command) override {
        std::lock_guard<std::mutex> lock(mutex_);
        trx_cmd_ = command;
        trx_active_ = (command.direction == 0u) && command.trxreg.rrw > 0u && command.trxreg.rrh > 0u;
        trx_snapshot_.x = 0;
        trx_snapshot_.y = 0;
        trx_snapshot_.totalPixels = static_cast<uint32_t>(command.trxreg.rrw) * command.trxreg.rrh;
        trx_snapshot_.copiedPixels = 0;
        trx_snapshot_.direction = command.direction;
    }

    void UploadImage(const uint8_t *data, uint32_t sizeBytes) override {
        std::lock_guard<std::mutex> lock(mutex_);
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
        // GS TEXFLUSH only invalidates the GS hardware texel cache — it does NOT modify
        // VRAM! Bumping vram_generation_ here causes games that emit TEXFLUSH before
        // every draw call (like cubes_demo) to snapshot the exact same VRAM texture
        // dozens of times per frame and wrap the 2 MiB CDRAM pool haha!
    }

    void Sync(GSSyncReason /*reason*/) override {}

    /// Called by the EE game thread at VSync (`sceGsSyncV`) to atomically publish
    /// a 100% completed frame (clear + 3D + 2D HUD) so the main thread never
    /// renders a half-submitted frame!
    void commit_frame() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!pending_batches_.empty()) {
            render_vertices_.swap(pending_vertices_);
            render_batches_.swap(pending_batches_);
            render_textures_.swap(pending_textures_);
            pending_vertices_.clear();
            pending_batches_.clear();
            pending_textures_.clear();
            explicit_commits_ = true;
        }
    }

    PresentationFrame Present(const GSPresentationRequest & /*request*/) override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!explicit_commits_ && !pending_batches_.empty()) {
            render_vertices_.swap(pending_vertices_);
            render_batches_.swap(pending_batches_);
            render_textures_.swap(pending_textures_);
            pending_vertices_.clear();
            pending_batches_.clear();
            pending_textures_.clear();
        }
        PresentationFrame frame{};
        frame.width = 640u;
        frame.height = 448u;
        return frame;
    }

    /// Invoked on the main thread inside `DrawTexturePro` to rasterize all latched
    /// PS2 primitives directly on PowerVR SGX hardware!
    void draw_to_gxm(GxmBackend &gxm) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (render_batches_.empty() || render_vertices_.empty()) {
            return;
        }
        std::vector<GxmBackend::PredecodedTexture> tex_views;
        tex_views.reserve(render_textures_.size());
        for (const auto &t : render_textures_) {
            tex_views.push_back({t.width, t.height, t.rgba.data()});
        }
        gxm.draw_batch_list(
            render_vertices_.data(),
            render_vertices_.size(),
            render_batches_.data(),
            render_batches_.size(),
            vram_,
            tex_views.empty() ? nullptr : tex_views.data(),
            tex_views.size());
    }

    bool ClearFramebuffer(const GSContext & /*context*/, uint32_t rgba) override {
        std::lock_guard<std::mutex> lock(mutex_);
        constexpr float kAspectX = (640.0f / 448.0f) / (960.0f / 544.0f);
        VitaGsVertex quad[6]{};
        const float xs[4] = {-kAspectX, kAspectX, kAspectX, -kAspectX};
        const float ys[4] = {1.0f, 1.0f, -1.0f, -1.0f};
        const int idx[6] = {0, 1, 2, 0, 2, 3};
        for (int i = 0; i < 6; ++i) {
            quad[i].x = xs[idx[i]];
            quad[i].y = ys[idx[i]];
            quad[i].z = 1.0f;
            quad[i].rgba = rgba;
        }
        VitaGsDrawBatch b{};
        b.first_vertex = static_cast<uint32_t>(pending_vertices_.size());
        b.vertex_count = 6u;
        b.textured = false;
        b.depth_test = false;
        b.depth_write = true;
        pending_batches_.push_back(b);
        for (int i = 0; i < 6; ++i) {
            pending_vertices_.push_back(quad[i]);
        }
        return true;
    }

    uint32_t ConsumeLocalToHostBytes(uint8_t * /*dst*/, uint32_t /*maxBytes*/) override {
        return 0u;
    }

    uint32_t ReadVram(uint32_t psm, uint32_t base, uint32_t bw, uint32_t x, uint32_t y) const override {
        std::lock_guard<std::mutex> lock(mutex_);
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
        std::lock_guard<std::mutex> lock(mutex_);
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
        std::lock_guard<std::mutex> lock(mutex_);
        if (vram_ && vram_size_ > 0u) {
            out.assign(vram_, vram_ + vram_size_);
        }
    }

    GSTransferSnapshot GetTransferSnapshot() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return trx_snapshot_;
    }

private:
    struct DecodedTexSnapshot {
        GsTextureDesc desc{};
        uint32_t vram_gen = 0;
        uint32_t width = 0;
        uint32_t height = 0;
        std::vector<uint32_t> rgba;
    };

    uint32_t snapshot_texture_locked(const GsTextureDesc &desc) {
        for (size_t i = 0; i < pending_textures_.size(); ++i) {
            if (pending_textures_[i].desc == desc &&
                pending_textures_[i].vram_gen == vram_generation_) {
                return static_cast<uint32_t>(i);
            }
        }
        const uint32_t w = std::clamp<uint32_t>(desc.width, 8u, 1024u);
        const uint32_t h = std::clamp<uint32_t>(desc.height, 8u, 1024u);
        DecodedTexSnapshot snap{};
        snap.desc     = desc;
        snap.vram_gen = vram_generation_;
        snap.width    = w;
        snap.height   = h;
        snap.rgba.resize(static_cast<size_t>(w) * h);
        decode_gs_texture_rgba32(
            desc, vram_, vram_size_, reinterpret_cast<uint8_t *>(snap.rgba.data()), w, h);
        pending_textures_.push_back(std::move(snap));
        return static_cast<uint32_t>(pending_textures_.size() - 1u);
    }

    mutable std::mutex mutex_;
    uint8_t *vram_ = nullptr;
    uint32_t vram_size_ = 0;
    uint32_t vram_generation_ = 0;

    GSTransferCommand trx_cmd_{};
    GSTransferSnapshot trx_snapshot_{};
    bool trx_active_ = false;

    std::vector<VitaGsVertex> pending_vertices_;
    std::vector<VitaGsDrawBatch> pending_batches_;
    std::vector<DecodedTexSnapshot> pending_textures_;
    std::vector<VitaGsVertex> render_vertices_;
    std::vector<VitaGsDrawBatch> render_batches_;
    std::vector<DecodedTexSnapshot> render_textures_;
    double z_max_seen_ = 65535.0;
    bool explicit_commits_ = false;
};

} // namespace vitags

#endif // VITAGS_PS2RECOMP_ADAPTER_HPP
