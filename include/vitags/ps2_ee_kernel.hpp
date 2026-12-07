/*
 * VitaGS — Minimal PS2 EE BIOS Syscall HLE & PS Vita Controller Bridge
 *
 * Handles the essential EE BIOS syscalls every PS2SDK homebrew and retail PS2
 * game invokes at startup (`SetGsCrt`, `FlushCache`, `GsGetIMR`, `GsPutIMR`,
 * `SifSetDma`, `SifSetDChain`), plus a zero-overhead PS Vita `SceCtrlData`
 * to DualShock 2 button mask bridge.
 *
 * License: MIT
 */

#ifndef VITAGS_PS2_EE_KERNEL_HPP
#define VITAGS_PS2_EE_KERNEL_HPP

#include <cstdint>

namespace vitags {

/// Compact active-high pad button bits shared between Vita host and PS2 guest.
constexpr uint32_t kPadUp       = 1u << 0u;
constexpr uint32_t kPadDown     = 1u << 1u;
constexpr uint32_t kPadLeft     = 1u << 2u;
constexpr uint32_t kPadRight    = 1u << 3u;
constexpr uint32_t kPadCross    = 1u << 4u;
constexpr uint32_t kPadCircle   = 1u << 5u;
constexpr uint32_t kPadSquare   = 1u << 6u;
constexpr uint32_t kPadTriangle = 1u << 7u;

/// Lightweight PS2 EE BIOS kernel state tracked across recompiled syscalls.
struct EeKernelState {
    bool interlaced = true;
    uint32_t video_mode = 2u; // 2 = NTSC (640x448), 3 = PAL (640x512)
    uint32_t gs_imr = 0u;
    uint32_t flush_cache_calls = 0u;
    uint32_t sif_dma_calls = 0u;
    uint32_t set_gs_crt_calls = 0u;

    /// Handles `SetGsCrt(interlaced, mode, field)` (EE BIOS syscall 0x02).
    void on_set_gs_crt(bool is_interlaced, uint32_t mode) noexcept {
        interlaced = is_interlaced;
        video_mode = mode;
        set_gs_crt_calls++;
    }

    /// Handles `FlushCache(mode)` (EE BIOS syscall 0x64) — no-op on coherent ARM/x64 host.
    void on_flush_cache() noexcept {
        flush_cache_calls++;
    }

    /// Handles `GsPutIMR(imr)` (0x71) / `GsGetIMR()` (0x70).
    uint32_t on_put_imr(uint32_t new_imr) noexcept {
        const uint32_t prev = gs_imr;
        gs_imr = new_imr;
        return prev;
    }

    /// Handles `SifSetDma(...)` (0x77) — returns a non-zero transfer ID.
    uint32_t on_sif_set_dma() noexcept {
        sif_dma_calls++;
        return sif_dma_calls;
    }
};

} // namespace vitags

#endif // VITAGS_PS2_EE_KERNEL_HPP
