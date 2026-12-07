/*
 * VitaGS — PlayStation 2 GS Texture Decoder (PSMCT32, PSMCT16, PSMT8, PSMT4 + CLUT)
 *
 * Converts PS2 GS texture formats from 4 MiB virtual VRAM into linear ABGR8888
 * pixels ready for PS Vita's `sceGxmTextureInitLinear(..., SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR)`.
 *
 * Includes the classic PS2 CSM1 256-color CLUT swizzle (swapping 8-entry stripes
 * 1 and 2 inside every 32-entry block — classic Sony GS hardware quirk haha).
 *
 * Reference: Sony PS2 GS User's Manual & PCSX2 / ran-j/PS2Recomp GS docs.
 * License: MIT
 */

#ifndef VITAGS_TEXTURE_DECODE_HPP
#define VITAGS_TEXTURE_DECODE_HPP

#include <cstddef>
#include <cstdint>
#include <vector>

#include "vitags/gif_parser.hpp"

namespace vitags {

/// PS2 GS Pixel Storage Modes (PSM) supported by VitaGS.
constexpr uint8_t kGsPsmCt32  = 0x00u;
constexpr uint8_t kGsPsmCt24  = 0x01u;
constexpr uint8_t kGsPsmCt16  = 0x02u;
constexpr uint8_t kGsPsmCt16s = 0x0Au;
constexpr uint8_t kGsPsmT8    = 0x13u;
constexpr uint8_t kGsPsmT4    = 0x14u;

/// Decodes a PS2 texture described by `desc` from `vram` into `out_rgba`
/// (`width * height * 4` bytes, tightly packed linear RGBA8888 / ABGR8888).
void decode_gs_texture_rgba32(
    const GsTextureDesc &desc,
    const uint8_t *vram,
    size_t vram_size,
    uint8_t *out_rgba,
    uint32_t out_width,
    uint32_t out_height
) noexcept;

/// Computes the PS2 CSM1 swizzled CLUT index for 8-bit (`PSMT8`) palettes.
inline uint8_t csm1_swizzle_index(uint8_t idx) noexcept {
    // Inside each 32-entry block, PS2 swaps [8..15] with [16..23].
    return static_cast<uint8_t>((idx & 0xE7u) | ((idx & 0x08u) << 1u) | ((idx & 0x10u) >> 1u));
}

} // namespace vitags

#endif // VITAGS_TEXTURE_DECODE_HPP
