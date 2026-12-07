/*
 * Minimal zero-bloat `ps2_runtime.h` shim routing multi-function `ran-j/PS2Recomp`
 * generated C++ (`JAL` direct dispatch, `LW`/`SW` guest stack & RDRAM, and GIF
 * DMA Channel 2 MMIO kicks) directly into `vitags::MiniPs2Runtime` -> `sceGxm`!
 */
#ifndef PS2_RUNTIME_H
#define PS2_RUNTIME_H

#include <cstdint>
#include <cstring>

#include "vitags/mini_ps2_runtime.hpp"
#include "vitags/ps2_ee_kernel.hpp"

struct R5900Context {
    vitags::MiniR5900Reg r[32]{};
    uint32_t pc = 0;
    uint64_t lo = 0;
    uint64_t hi = 0;
};

class PS2Runtime {
public:
    using RecompiledFunction = void (*)(uint8_t *, R5900Context *, PS2Runtime *);

    enum class GuestBranchKind : uint8_t {
        DirectCall = 0,
        IndirectCall = 1,
        Return = 2,
    };

    PS2Runtime(vitags::GifParser &gif, uint8_t *rdram, uint32_t rdram_size)
        : mini_(gif, rdram, rdram_size), rdram_size_(rdram_size) {}

    vitags::EeKernelState &kernel() noexcept { return kernel_; }
    const vitags::EeKernelState &kernel() const noexcept { return kernel_; }
    vitags::MiniPs2Runtime &mini() noexcept { return mini_; }

    void Store32(uint8_t *rdram, R5900Context * /*ctx*/, uint32_t addr, uint32_t val) {
        if ((addr & 0x1F000000u) == 0x10000000u) {
            mini_.write_mmio32(addr, val);
        } else if (rdram && (addr & 0x01FFFFFFu) + 4u <= rdram_size_) {
            std::memcpy(rdram + (addr & 0x01FFFFFFu), &val, 4u);
        }
    }

    uint32_t Load32(const uint8_t *rdram, R5900Context * /*ctx*/, uint32_t addr) const noexcept {
        if ((addr & 0x1F000000u) == 0x10000000u) {
            return mini_.read_mmio32(addr);
        }
        uint32_t val = 0u;
        if (rdram && (addr & 0x01FFFFFFu) + 4u <= rdram_size_) {
            std::memcpy(&val, rdram + (addr & 0x01FFFFFFu), 4u);
        }
        return val;
    }

    bool dispatchGuestBranch(
        uint8_t *rdram,
        R5900Context *ctx,
        uint32_t target,
        uint32_t /*callsite*/,
        uint32_t /*return_pc*/,
        GuestBranchKind /*kind*/,
        const char * /*mnemonic*/
    );

private:
    vitags::MiniPs2Runtime mini_;
    vitags::EeKernelState kernel_{};
    uint32_t rdram_size_ = 0;
};

extern const uint32_t g_ps2RecompiledFunctionTableBase;
extern const uint32_t g_ps2RecompiledFunctionTableEnd;
extern const uint32_t g_ps2RecompiledFunctionTableSlotCount;
extern PS2Runtime::RecompiledFunction g_ps2RecompiledFunctionTable[];

inline bool PS2Runtime::dispatchGuestBranch(
    uint8_t *rdram,
    R5900Context *ctx,
    uint32_t target,
    uint32_t /*callsite*/,
    uint32_t /*return_pc*/,
    GuestBranchKind /*kind*/,
    const char * /*mnemonic*/
) {
    if (target < g_ps2RecompiledFunctionTableBase) {
        return false;
    }
    const uint32_t slot = (target - g_ps2RecompiledFunctionTableBase) >> 2u;
    if (slot < g_ps2RecompiledFunctionTableSlotCount && g_ps2RecompiledFunctionTable[slot]) {
        g_ps2RecompiledFunctionTable[slot](rdram, ctx, this);
        return true;
    }
    return false;
}

#endif // PS2_RUNTIME_H
