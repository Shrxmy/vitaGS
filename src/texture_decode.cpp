#include "vitags/texture_decode.hpp"

#include <algorithm>
#include <cstring>

namespace vitags {

namespace {

inline void unpack_ct16_to_rgba(uint16_t raw, uint8_t *dst) noexcept {
    const uint8_t r5 = static_cast<uint8_t>(raw & 0x1Fu);
    const uint8_t g5 = static_cast<uint8_t>((raw >> 5u) & 0x1Fu);
    const uint8_t b5 = static_cast<uint8_t>((raw >> 10u) & 0x1Fu);
    const uint8_t a1 = static_cast<uint8_t>((raw >> 15u) & 1u);
    dst[0] = static_cast<uint8_t>((r5 << 3u) | (r5 >> 2u));
    dst[1] = static_cast<uint8_t>((g5 << 3u) | (g5 >> 2u));
    dst[2] = static_cast<uint8_t>((b5 << 3u) | (b5 >> 2u));
    dst[3] = a1 ? 255u : 0u;
}

inline void read_clut_entry(
    const GsTextureDesc &desc,
    const uint8_t *vram,
    size_t vram_size,
    uint8_t entry_idx,
    uint8_t *dst_rgba
) noexcept {
    const uint32_t final_idx =
        (desc.psm == kGsPsmT8 && desc.csm == 0u)
            ? static_cast<uint32_t>(csm1_swizzle_index(entry_idx))
            : static_cast<uint32_t>(entry_idx);
    const uint32_t offset_entries = static_cast<uint32_t>(desc.csa) * 16u + final_idx;

    if (desc.cpsm == kGsPsmCt16 || desc.cpsm == kGsPsmCt16s) {
        const size_t off = static_cast<size_t>(desc.cbp_bytes) + static_cast<size_t>(offset_entries) * 2u;
        if (off + 2u <= vram_size) {
            uint16_t raw = 0;
            std::memcpy(&raw, vram + off, 2u);
            unpack_ct16_to_rgba(raw, dst_rgba);
            return;
        }
    } else {
        // Default: PSMCT32 CLUT (4 bytes per entry, PS2 0x80 alpha already scaled or scaled here)
        const size_t off = static_cast<size_t>(desc.cbp_bytes) + static_cast<size_t>(offset_entries) * 4u;
        if (off + 4u <= vram_size) {
            dst_rgba[0] = vram[off + 0];
            dst_rgba[1] = vram[off + 1];
            dst_rgba[2] = vram[off + 2];
            dst_rgba[3] = vram[off + 3];
            return;
        }
    }

    dst_rgba[0] = 255u;
    dst_rgba[1] = 0u;
    dst_rgba[2] = 255u;
    dst_rgba[3] = 255u;
}

} // namespace

void decode_gs_texture_rgba32(
    const GsTextureDesc &desc,
    const uint8_t *vram,
    size_t vram_size,
    uint8_t *out_rgba,
    uint32_t out_width,
    uint32_t out_height
) noexcept {
    if (!vram || !out_rgba || out_width == 0u || out_height == 0u) {
        return;
    }

    const uint32_t stride_px = std::max<uint32_t>(desc.stride_px, out_width);

    for (uint32_t y = 0; y < out_height; ++y) {
        uint8_t *dst_row = out_rgba + static_cast<size_t>(y) * out_width * 4u;

        switch (desc.psm) {
            case kGsPsmCt32: {
                const size_t src_off = static_cast<size_t>(desc.base_bytes) +
                                       static_cast<size_t>(y) * stride_px * 4u;
                if (src_off + static_cast<size_t>(out_width) * 4u <= vram_size) {
                    std::memcpy(dst_row, vram + src_off, static_cast<size_t>(out_width) * 4u);
                }
                break;
            }
            case kGsPsmCt16:
            case kGsPsmCt16s: {
                const size_t row_off = static_cast<size_t>(desc.base_bytes) +
                                       static_cast<size_t>(y) * stride_px * 2u;
                for (uint32_t x = 0; x < out_width; ++x) {
                    const size_t off = row_off + static_cast<size_t>(x) * 2u;
                    if (off + 2u <= vram_size) {
                        uint16_t raw = 0;
                        std::memcpy(&raw, vram + off, 2u);
                        unpack_ct16_to_rgba(raw, dst_row + x * 4u);
                    }
                }
                break;
            }
            case kGsPsmT8: {
                const size_t row_off = static_cast<size_t>(desc.base_bytes) +
                                       static_cast<size_t>(y) * stride_px;
                for (uint32_t x = 0; x < out_width; ++x) {
                    const size_t off = row_off + x;
                    const uint8_t idx = (off < vram_size) ? vram[off] : 0u;
                    read_clut_entry(desc, vram, vram_size, idx, dst_row + x * 4u);
                }
                break;
            }
            case kGsPsmT4: {
                const size_t row_off = static_cast<size_t>(desc.base_bytes) +
                                       (static_cast<size_t>(y) * stride_px) / 2u;
                for (uint32_t x = 0; x < out_width; ++x) {
                    const size_t off = row_off + (x / 2u);
                    const uint8_t byte = (off < vram_size) ? vram[off] : 0u;
                    const uint8_t nibble = (x & 1u) ? static_cast<uint8_t>(byte >> 4u)
                                                    : static_cast<uint8_t>(byte & 0x0Fu);
                    read_clut_entry(desc, vram, vram_size, nibble, dst_row + x * 4u);
                }
                break;
            }
            default:
                std::memset(dst_row, 0xFF, static_cast<size_t>(out_width) * 4u);
                break;
        }
    }
}

} // namespace vitags
