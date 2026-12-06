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
    // PS2 alpha maxes out at 0x80 (128 = opaque), so double & clamp to 255 for normal GPUs haha.
    const uint32_t scaled_a = std::min<uint32_t>(static_cast<uint32_t>(a) * 2u, 255u);
    return static_cast<uint32_t>(r) |
           (static_cast<uint32_t>(g) << 8u) |
           (static_cast<uint32_t>(b) << 16u) |
           (scaled_a << 24u);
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

GifParser::GifParser() {
    vertices_.reserve(4096);
}

void GifParser::begin_frame() {
    vertices_.clear();
    vq_count_ = 0;
}

void GifParser::apply_prim(uint16_t prim_val) noexcept {
    ctx_.prim_type   = static_cast<GsPrimType>(prim_val & 0x7u);
    ctx_.textured    = ((prim_val >> 4u) & 1u) != 0;
    ctx_.alpha_blend = ((prim_val >> 6u) & 1u) != 0;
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
        default:
            break;
    }
}

void GifParser::handle_packed_reg(uint8_t desc, uint64_t lo, uint64_t hi) {
    switch (desc) {
        case 0x0: // PRIM
            apply_prim(static_cast<uint16_t>(lo & 0x7FFu));
            break;
        case 0x1: { // RGBAQ (PACKED layout spreads R,G,B,A across 32-bit lanes!)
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
        case 0x4: // XYZF2 (PACKED: X in lo[15:0], Y in lo[47:32], Z in hi[27:4], ADC in hi[47])
        case 0x5: { // XYZ2
            const float x = static_cast<float>(lo & 0xFFFFu) / 16.0f;
            const float y = static_cast<float>((lo >> 32u) & 0xFFFFu) / 16.0f;
            const float z = static_cast<float>(hi & 0xFFFFFFFFu) / 4294967295.0f;
            const bool adc = ((hi >> 47u) & 1u) != 0; // Bit 47 suppresses drawing kick
            kick_vertex(x, y, z, !adc);
            break;
        }
        case 0xE: // A+D: data in lo, internal GS register address in hi[7:0]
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

VitaGsVertex GifParser::make_vertex(float gs_x, float gs_y, float gs_z) const noexcept {
    const float px = gs_x - ctx_.offset_x;
    const float py = gs_y - ctx_.offset_y;

    VitaGsVertex v{};
    v.x = (px / (ctx_.fb_width * 0.5f)) - 1.0f;
    v.y = 1.0f - (py / (ctx_.fb_height * 0.5f)); // Flip Y: PS2 is Y-down, sceGxm NDC is Y-up
    v.z = std::clamp(gs_z, 0.0f, 1.0f);
    v.u = ctx_.cur_u;
    v.v = ctx_.cur_v;
    v.rgba = ctx_.cur_rgba;
    return v;
}

void GifParser::kick_vertex(float gs_x, float gs_y, float gs_z, bool drawing_kick) {
    const VitaGsVertex v = make_vertex(gs_x, gs_y, gs_z);

    switch (ctx_.prim_type) {
        case GsPrimType::Triangle:
            vq_[vq_count_ % 3u] = v;
            vq_count_++;
            if (vq_count_ >= 3u && (vq_count_ % 3u) == 0u && drawing_kick) {
                vertices_.push_back(vq_[0]);
                vertices_.push_back(vq_[1]);
                vertices_.push_back(vq_[2]);
            }
            break;

        case GsPrimType::TriangleStrip:
            vq_[0] = vq_[1];
            vq_[1] = vq_[2];
            vq_[2] = v;
            vq_count_++;
            if (vq_count_ >= 3u && drawing_kick) {
                vertices_.push_back(vq_[0]);
                vertices_.push_back(vq_[1]);
                vertices_.push_back(vq_[2]);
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
                    vertices_.push_back(vq_[0]);
                    vertices_.push_back(vq_[1]);
                    vertices_.push_back(vq_[2]);
                }
                vq_[1] = v;
            }
            vq_count_++;
            break;

        case GsPrimType::Sprite:
            // PS2 SPRITE: 2 vertices (top-left, bottom-right) -> expand to 2 hardware triangles!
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

                vertices_.push_back(tl);
                vertices_.push_back(tr);
                vertices_.push_back(br);
                vertices_.push_back(tl);
                vertices_.push_back(br);
                vertices_.push_back(bl);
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
            // IMAGE transfers raw texture/framebuffer qwords (handled by VRAM uploader in Phase 2).
            const size_t skip = std::min<size_t>(tag.nloop, total_qwords - qw);
            qw += skip;
        }

        if (tag.eop) {
            break;
        }
    }

    return qw;
}

} // namespace vitags
