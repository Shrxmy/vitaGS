#include "vitags/gif_parser.hpp"

#include <algorithm>
#include <cstring>

namespace vitags {

namespace {

inline uint64_t read_u64_le(const uint8_t *p) noexcept {
    uint64_t v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

/// Packs PS2 RGBA (0..255, with PS2's famous 0x80 = 1.0 alpha!) into ABGR8888.
inline uint32_t pack_ps2_rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a) noexcept {
    const uint32_t scaled_a = std::min<uint32_t>(static_cast<uint32_t>(a) * 2u, 255u);
    return static_cast<uint32_t>(r) |
           (static_cast<uint32_t>(g) << 8u) |
           (static_cast<uint32_t>(b) << 16u) |
           (scaled_a << 24u);
}

inline uint32_t decode_tex_dim(uint32_t pow2_bits) noexcept {
    const uint32_t clamped = std::min<uint32_t>(pow2_bits, 10u); // PS2 max 1024x1024
    return 1u << clamped;
}

} // namespace

GifTag GifTag::decode(uint64_t lo, uint64_t hi) noexcept {
    GifTag tag{};
    tag.nloop = static_cast<uint16_t>(lo & 0x7FFFu);
    tag.eop   = ((lo >> 15u) & 1u) != 0;
    tag.pre   = ((lo >> 46u) & 1u) != 0;
    tag.prim  = static_cast<uint16_t>((lo >> 47u) & 0x7FFu);
    tag.flg   = static_cast<GifMode>((lo >> 58u) & 0x3u);
    const uint8_t raw_nreg = static_cast<uint8_t>((lo >> 60u) & 0xFu);
    tag.nreg  = (raw_nreg == 0u) ? 16u : raw_nreg;
    tag.regs  = hi;
    return tag;
}

uint8_t GifTag::reg_descriptor(uint8_t idx) const noexcept {
    return static_cast<uint8_t>((regs >> (static_cast<uint64_t>(idx & 0xFu) * 4u)) & 0xFu);
}

GifParser::GifParser()
    : vram_(kPs2VramBytes, 0u) {
    vertices_.reserve(4096);
    batches_.reserve(64);
}

void GifParser::begin_frame() {
    vertices_.clear();
    batches_.clear();
    vq_count_ = 0;
}

void GifParser::apply_prim(uint16_t prim_val) noexcept {
    ctx_.prim_type   = static_cast<GsPrimType>(prim_val & 0x7u);
    ctx_.textured    = ((prim_val >> 4u) & 1u) != 0;
    ctx_.alpha_blend = ((prim_val >> 6u) & 1u) != 0;
    ctx_.use_uv      = ((prim_val >> 8u) & 1u) != 0;
    vq_count_ = 0;
}

void GifParser::write_gs_reg(uint8_t reg_addr, uint64_t val) {
    switch (reg_addr) {
        case 0x00: // PRIM
            apply_prim(static_cast<uint16_t>(val & 0x7FFu));
            break;
        case 0x01: // RGBAQ
            ctx_.cur_rgba = pack_ps2_rgba(
                static_cast<uint8_t>(val & 0xFFu),
                static_cast<uint8_t>((val >> 8u) & 0xFFu),
                static_cast<uint8_t>((val >> 16u) & 0xFFu),
                static_cast<uint8_t>((val >> 24u) & 0xFFu));
            break;
        case 0x02: { // ST
            uint32_t s_bits = static_cast<uint32_t>(val & 0xFFFFFFFFu);
            uint32_t t_bits = static_cast<uint32_t>(val >> 32u);
            std::memcpy(&ctx_.cur_u, &s_bits, sizeof(float));
            std::memcpy(&ctx_.cur_v, &t_bits, sizeof(float));
            break;
        }
        case 0x03: // UV (10.4 fixed-point texel coords)
            ctx_.cur_u = static_cast<float>(val & 0x3FFFu) / 16.0f;
            ctx_.cur_v = static_cast<float>((val >> 16u) & 0x3FFFu) / 16.0f;
            break;
        case 0x04: // XYZF2 (drawing kick)
        case 0x05: { // XYZ2 (drawing kick)
            const float x = static_cast<float>(val & 0xFFFFu) / 16.0f;
            const float y = static_cast<float>((val >> 16u) & 0xFFFFu) / 16.0f;
            const float z = static_cast<float>((val >> 32u) & 0xFFFFFFu) / 16777215.0f;
            kick_vertex(x, y, z, true);
            break;
        }
        case 0x06: // TEX0_1
        case 0x07: { // TEX0_2
            const uint32_t tbp0 = static_cast<uint32_t>(val & 0x3FFFu);
            const uint32_t tbw  = static_cast<uint32_t>((val >> 14u) & 0x3Fu);
            const uint8_t psm   = static_cast<uint8_t>((val >> 20u) & 0x3Fu);
            const uint32_t tw   = static_cast<uint32_t>((val >> 26u) & 0xFu);
            const uint32_t th   = static_cast<uint32_t>((val >> 30u) & 0xFu);
            const uint32_t cbp  = static_cast<uint32_t>((val >> 37u) & 0x3FFFu);
            const uint8_t cpsm  = static_cast<uint8_t>((val >> 51u) & 0xFu);
            const uint8_t csm   = static_cast<uint8_t>((val >> 55u) & 0x1u);
            const uint8_t csa   = static_cast<uint8_t>((val >> 56u) & 0x1Fu);
            ctx_.tex0.base_bytes = tbp0 * 256u;
            ctx_.tex0.stride_px  = (tbw == 0u ? 1u : tbw) * 64u;
            ctx_.tex0.psm        = psm;
            ctx_.tex0.width      = decode_tex_dim(tw);
            ctx_.tex0.height     = decode_tex_dim(th);
            ctx_.tex0.cbp_bytes  = cbp * 256u;
            ctx_.tex0.cpsm       = cpsm;
            ctx_.tex0.csm        = csm;
            ctx_.tex0.csa        = csa;
            break;
        }
        case 0x0C: // XYZF3 (no drawing kick)
        case 0x0D: { // XYZ3 (no drawing kick)
            const float x = static_cast<float>(val & 0xFFFFu) / 16.0f;
            const float y = static_cast<float>((val >> 16u) & 0xFFFFu) / 16.0f;
            const float z = static_cast<float>((val >> 32u) & 0xFFFFFFu) / 16777215.0f;
            kick_vertex(x, y, z, false);
            break;
        }
        case 0x18: // XYOFFSET_1
        case 0x19: // XYOFFSET_2
            ctx_.offset_x = static_cast<float>(val & 0xFFFFu) / 16.0f;
            ctx_.offset_y = static_cast<float>((val >> 32u) & 0xFFFFu) / 16.0f;
            break;
        case 0x50: { // BITBLTBUF
            const uint32_t dbp = static_cast<uint32_t>((val >> 32u) & 0x3FFFu);
            const uint32_t dbw = static_cast<uint32_t>((val >> 48u) & 0x3Fu);
            ctx_.trx_dbp_bytes = dbp * 256u;
            ctx_.trx_dbw_px    = (dbw == 0u ? 1u : dbw) * 64u;
            ctx_.trx_dpsm      = static_cast<uint8_t>((val >> 56u) & 0x3Fu);
            break;
        }
        case 0x51: // TRXPOS
            ctx_.trx_dsax = static_cast<uint32_t>((val >> 32u) & 0x7FFu);
            ctx_.trx_dsay = static_cast<uint32_t>((val >> 48u) & 0x7FFu);
            break;
        case 0x52: // TRXREG
            ctx_.trx_rrw = static_cast<uint32_t>(val & 0xFFFu);
            ctx_.trx_rrh = static_cast<uint32_t>((val >> 32u) & 0xFFFu);
            break;
        case 0x53: // TRXDIR
            ctx_.trx_cur_x  = 0;
            ctx_.trx_cur_y  = 0;
            ctx_.trx_active = ((val & 0x3u) == 0u) && ctx_.trx_rrw > 0u && ctx_.trx_rrh > 0u;
            break;
        default:
            break;
    }
}

void GifParser::handle_packed_reg(uint8_t desc, uint64_t lo, uint64_t hi) {
    switch (desc) {
        case 0x0: // PRIM
            apply_prim(static_cast<uint16_t>(lo & 0x7FFu));
            break;
        case 0x1: { // RGBAQ (PACKED spreads R,G,B,A across 32-bit lanes)
            const uint8_t r = static_cast<uint8_t>(lo & 0xFFu);
            const uint8_t g = static_cast<uint8_t>((lo >> 32u) & 0xFFu);
            const uint8_t b = static_cast<uint8_t>(hi & 0xFFu);
            const uint8_t a = static_cast<uint8_t>((hi >> 32u) & 0xFFu);
            ctx_.cur_rgba = pack_ps2_rgba(r, g, b, a);
            break;
        }
        case 0x2: { // ST
            uint32_t s_bits = static_cast<uint32_t>(lo & 0xFFFFFFFFu);
            uint32_t t_bits = static_cast<uint32_t>(lo >> 32u);
            std::memcpy(&ctx_.cur_u, &s_bits, sizeof(float));
            std::memcpy(&ctx_.cur_v, &t_bits, sizeof(float));
            break;
        }
        case 0x3: // UV
            ctx_.cur_u = static_cast<float>(lo & 0x3FFFu) / 16.0f;
            ctx_.cur_v = static_cast<float>((lo >> 32u) & 0x3FFFu) / 16.0f;
            break;
        case 0x4: // XYZF2
        case 0x5: { // XYZ2
            const float x = static_cast<float>(lo & 0xFFFFu) / 16.0f;
            const float y = static_cast<float>((lo >> 32u) & 0xFFFFu) / 16.0f;
            const float z = static_cast<float>(hi & 0xFFFFFFFFu) / 4294967295.0f;
            const bool adc = ((hi >> 47u) & 1u) != 0;
            kick_vertex(x, y, z, !adc);
            break;
        }
        case 0x6: // TEX0_1
        case 0x7: // TEX0_2
            write_gs_reg(desc, lo);
            break;
        case 0xE: // A+D
            write_gs_reg(static_cast<uint8_t>(hi & 0xFFu), lo);
            break;
        case 0xF: // NOP
        default:
            break;
    }
}

void GifParser::handle_reglist_reg(uint8_t desc, uint64_t val) {
    if (desc <= 0xDu) {
        write_gs_reg(desc, val);
    }
}

void GifParser::upload_image_qword(const uint8_t *qword16) {
    if (!ctx_.trx_active) {
        return;
    }

    auto advance_pixel = [&]() {
        ctx_.trx_cur_x++;
        if (ctx_.trx_cur_x >= ctx_.trx_rrw) {
            ctx_.trx_cur_x = 0;
            ctx_.trx_cur_y++;
        }
    };

    if (ctx_.trx_dpsm == 0x00u) {
        // PSMCT32: 4 RGBA32 pixels per 128-bit qword
        for (uint32_t p = 0; p < 4u; ++p) {
            if (ctx_.trx_cur_y >= ctx_.trx_rrh) {
                ctx_.trx_active = false;
                return;
            }
            const uint32_t px = ctx_.trx_dsax + ctx_.trx_cur_x;
            const uint32_t py = ctx_.trx_dsay + ctx_.trx_cur_y;
            const size_t dst = static_cast<size_t>(ctx_.trx_dbp_bytes) +
                               (static_cast<size_t>(py) * ctx_.trx_dbw_px + px) * 4u;
            if (dst + 4u <= vram_.size()) {
                const uint8_t *src = qword16 + p * 4u;
                vram_[dst + 0] = src[0];
                vram_[dst + 1] = src[1];
                vram_[dst + 2] = src[2];
                vram_[dst + 3] = static_cast<uint8_t>(std::min<uint32_t>(static_cast<uint32_t>(src[3]) * 2u, 255u));
            }
            advance_pixel();
        }
    } else if (ctx_.trx_dpsm == 0x02u || ctx_.trx_dpsm == 0x0Au) {
        // PSMCT16 / PSMCT16S: 8 pixels (16-bit) per qword
        for (uint32_t p = 0; p < 8u; ++p) {
            if (ctx_.trx_cur_y >= ctx_.trx_rrh) {
                ctx_.trx_active = false;
                return;
            }
            const uint32_t px = ctx_.trx_dsax + ctx_.trx_cur_x;
            const uint32_t py = ctx_.trx_dsay + ctx_.trx_cur_y;
            const size_t dst = static_cast<size_t>(ctx_.trx_dbp_bytes) +
                               (static_cast<size_t>(py) * ctx_.trx_dbw_px + px) * 2u;
            if (dst + 2u <= vram_.size()) {
                vram_[dst + 0] = qword16[p * 2u + 0];
                vram_[dst + 1] = qword16[p * 2u + 1];
            }
            advance_pixel();
        }
    } else if (ctx_.trx_dpsm == 0x13u) {
        // PSMT8: 16 indexed bytes per qword
        for (uint32_t p = 0; p < 16u; ++p) {
            if (ctx_.trx_cur_y >= ctx_.trx_rrh) {
                ctx_.trx_active = false;
                return;
            }
            const uint32_t px = ctx_.trx_dsax + ctx_.trx_cur_x;
            const uint32_t py = ctx_.trx_dsay + ctx_.trx_cur_y;
            const size_t dst = static_cast<size_t>(ctx_.trx_dbp_bytes) +
                               static_cast<size_t>(py) * ctx_.trx_dbw_px + px;
            if (dst < vram_.size()) {
                vram_[dst] = qword16[p];
            }
            advance_pixel();
        }
    } else if (ctx_.trx_dpsm == 0x14u) {
        // PSMT4: 32 4-bit pixels (16 bytes) per qword
        for (uint32_t b = 0; b < 16u; ++b) {
            if (ctx_.trx_cur_y >= ctx_.trx_rrh) {
                ctx_.trx_active = false;
                return;
            }
            const uint32_t px = ctx_.trx_dsax + ctx_.trx_cur_x;
            const uint32_t py = ctx_.trx_dsay + ctx_.trx_cur_y;
            const size_t dst = static_cast<size_t>(ctx_.trx_dbp_bytes) +
                               (static_cast<size_t>(py) * ctx_.trx_dbw_px + px) / 2u;
            if (dst < vram_.size()) {
                vram_[dst] = qword16[b];
            }
            advance_pixel();
            advance_pixel();
        }
    }
}

VitaGsVertex GifParser::make_vertex(float gs_x, float gs_y, float gs_z) const noexcept {
    const float px = gs_x - ctx_.offset_x;
    const float py = gs_y - ctx_.offset_y;

    float u = ctx_.cur_u;
    float v = ctx_.cur_v;
    if (ctx_.use_uv && ctx_.tex0.width > 0u && ctx_.tex0.height > 0u) {
        u /= static_cast<float>(ctx_.tex0.width);
        v /= static_cast<float>(ctx_.tex0.height);
    }

    VitaGsVertex out{};
    out.x = (px / (ctx_.fb_width * 0.5f)) - 1.0f;
    out.y = 1.0f - (py / (ctx_.fb_height * 0.5f));
    out.z = std::clamp(gs_z, 0.0f, 1.0f);
    out.u = u;
    out.v = v;
    out.rgba = ctx_.cur_rgba;
    return out;
}

void GifParser::emit_triangle(const VitaGsVertex &v0, const VitaGsVertex &v1, const VitaGsVertex &v2) {
    const bool need_new_batch =
        batches_.empty() ||
        batches_.back().textured != ctx_.textured ||
        batches_.back().alpha_blend != ctx_.alpha_blend ||
        (ctx_.textured && (batches_.back().tex != ctx_.tex0 ||
                           batches_.back().vram_generation != vram_generation_));

    if (need_new_batch) {
        VitaGsDrawBatch batch{};
        batch.first_vertex    = static_cast<uint32_t>(vertices_.size());
        batch.vertex_count    = 0;
        batch.textured        = ctx_.textured;
        batch.alpha_blend     = ctx_.alpha_blend;
        batch.tex             = ctx_.tex0;
        batch.vram_generation = vram_generation_;
        batches_.push_back(batch);
    }

    vertices_.push_back(v0);
    vertices_.push_back(v1);
    vertices_.push_back(v2);
    batches_.back().vertex_count += 3u;
}

void GifParser::kick_vertex(float gs_x, float gs_y, float gs_z, bool drawing_kick) {
    const VitaGsVertex v = make_vertex(gs_x, gs_y, gs_z);

    switch (ctx_.prim_type) {
        case GsPrimType::Triangle:
            vq_[vq_count_ % 3u] = v;
            vq_count_++;
            if (vq_count_ >= 3u && (vq_count_ % 3u) == 0u && drawing_kick) {
                emit_triangle(vq_[0], vq_[1], vq_[2]);
            }
            break;

        case GsPrimType::TriangleStrip:
            vq_[0] = vq_[1];
            vq_[1] = vq_[2];
            vq_[2] = v;
            vq_count_++;
            if (vq_count_ >= 3u && drawing_kick) {
                emit_triangle(vq_[0], vq_[1], vq_[2]);
            }
            break;

        case GsPrimType::TriangleFan:
            if (vq_count_ == 0u) {
                vq_[0] = v;
            } else if (vq_count_ == 1u) {
                vq_[1] = v;
            } else {
                vq_[2] = v;
                if (drawing_kick) {
                    emit_triangle(vq_[0], vq_[1], vq_[2]);
                }
                vq_[1] = v;
            }
            vq_count_++;
            break;

        case GsPrimType::Sprite:
            if ((vq_count_ & 1u) == 0u) {
                vq_[0] = v;
            } else if (drawing_kick) {
                const VitaGsVertex &tl = vq_[0];
                const VitaGsVertex &br = v;
                VitaGsVertex tr = br;
                tr.y = tl.y;
                tr.v = tl.v;
                VitaGsVertex bl = br;
                bl.x = tl.x;
                bl.u = tl.u;

                emit_triangle(tl, tr, br);
                emit_triangle(tl, br, bl);
            }
            vq_count_++;
            break;

        default:
            break;
    }
}

size_t GifParser::submit_packet(const void *data, size_t byte_len) {
    if (!data || byte_len < 16u) {
        return 0;
    }
    const auto *bytes = static_cast<const uint8_t *>(data);
    const size_t total_qwords = byte_len / 16u;
    size_t qw = 0;

    while (qw < total_qwords) {
        const uint64_t tag_lo = read_u64_le(bytes + qw * 16u);
        const uint64_t tag_hi = read_u64_le(bytes + qw * 16u + 8u);
        qw++;

        const GifTag tag = GifTag::decode(tag_lo, tag_hi);
        if (tag.pre && tag.flg != GifMode::Image) {
            apply_prim(tag.prim);
        }

        if (tag.flg == GifMode::Packed) {
            for (uint16_t loop = 0; loop < tag.nloop; ++loop) {
                for (uint8_t r = 0; r < tag.nreg; ++r) {
                    if (qw >= total_qwords) {
                        return qw;
                    }
                    const uint64_t lo = read_u64_le(bytes + qw * 16u);
                    const uint64_t hi = read_u64_le(bytes + qw * 16u + 8u);
                    qw++;
                    handle_packed_reg(tag.reg_descriptor(r), lo, hi);
                }
            }
        } else if (tag.flg == GifMode::Reglist) {
            const size_t total_regs = static_cast<size_t>(tag.nloop) * tag.nreg;
            const size_t reg_qwords = (total_regs + 1u) / 2u;
            if (qw + reg_qwords > total_qwords) {
                return total_qwords;
            }
            for (size_t idx = 0; idx < total_regs; ++idx) {
                const uint8_t desc = tag.reg_descriptor(static_cast<uint8_t>(idx % tag.nreg));
                const uint64_t val = read_u64_le(bytes + (qw * 16u) + idx * 8u);
                handle_reglist_reg(desc, val);
            }
            qw += reg_qwords;
        } else if (tag.flg == GifMode::Image) {
            const size_t count = std::min<size_t>(tag.nloop, total_qwords - qw);
            for (size_t i = 0; i < count; ++i) {
                upload_image_qword(bytes + (qw + i) * 16u);
            }
            if (count > 0u) {
                vram_generation_++;
            }
            qw += count;
        }

        if (tag.eop) {
            break;
        }
    }

    return qw;
}

} // namespace vitags
