/*
 * Zero-bloat `ps2_syscalls.h` shim wiring `ran-j/PS2Recomp` syscall stubs
 * (`SetGsCrt`, `FlushCache`, `GsGetIMR`, `GsPutIMR`, `SifSetDma`) into
 * `vitags::EeKernelState`.
 */
#ifndef PS2_SYSCALLS_H
#define PS2_SYSCALLS_H

#include "ps2_runtime.h"

namespace ps2_syscalls {

inline void SetGsCrt(uint8_t * /*rdram*/, R5900Context *ctx, PS2Runtime *runtime) {
    if (runtime && ctx) {
        runtime->kernel().on_set_gs_crt(ctx->r[4].lo != 0u, static_cast<uint32_t>(ctx->r[5].lo));
        ctx->r[2].lo = 0u;
    }
}

inline void FlushCache(uint8_t * /*rdram*/, R5900Context *ctx, PS2Runtime *runtime) {
    if (runtime) {
        runtime->kernel().on_flush_cache();
    }
    if (ctx) {
        ctx->r[2].lo = 0u;
    }
}

inline void GsGetIMR(uint8_t * /*rdram*/, R5900Context *ctx, PS2Runtime *runtime) {
    if (runtime && ctx) {
        ctx->r[2].lo = runtime->kernel().gs_imr;
    }
}

inline void GsPutIMR(uint8_t * /*rdram*/, R5900Context *ctx, PS2Runtime *runtime) {
    if (runtime && ctx) {
        ctx->r[2].lo = runtime->kernel().on_put_imr(static_cast<uint32_t>(ctx->r[4].lo));
    }
}

inline void SifSetDma(uint8_t * /*rdram*/, R5900Context *ctx, PS2Runtime *runtime) {
    if (runtime && ctx) {
        ctx->r[2].lo = runtime->kernel().on_sif_set_dma();
    }
}

} // namespace ps2_syscalls

#endif // PS2_SYSCALLS_H
