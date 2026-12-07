/*
 * Minimal zero-bloat `ps2_runtime_macros.h` shim for compiling multi-function
 * `ran-j/PS2Recomp` generated C++ directly on PS Vita with VitaGS.
 */
#ifndef PS2_RUNTIME_MACROS_H
#define PS2_RUNTIME_MACROS_H

#include <cstdint>
#include <cstring>

#define GPR_U32(ctx, reg)          (static_cast<uint32_t>((ctx)->r[(reg)].lo))
#define GPR_U64(ctx, reg)          ((ctx)->r[(reg)].lo)
#define SET_GPR_S32(ctx, reg, val) do { if constexpr ((reg) != 0) { (ctx)->r[(reg)].lo = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(val))); } } while (0)
#define SET_GPR_U32(ctx, reg, val) do { if constexpr ((reg) != 0) { (ctx)->r[(reg)].lo = static_cast<uint64_t>(static_cast<uint32_t>(val)); } } while (0)
#define SET_GPR_U64(ctx, reg, val) do { if constexpr ((reg) != 0) { (ctx)->r[(reg)].lo = static_cast<uint64_t>(val); } } while (0)
#define ADD32(a, b)                (static_cast<uint32_t>(a) + static_cast<uint32_t>(b))
#define SLL32(a, sh)               (static_cast<uint32_t>(a) << ((sh) & 31u))

#define WRITE32(addr, val)         runtime->Store32(rdram, ctx, static_cast<uint32_t>(addr), static_cast<uint32_t>(val))
#define READ32(addr)               runtime->Load32(rdram, ctx, static_cast<uint32_t>(addr))

#endif // PS2_RUNTIME_MACROS_H
