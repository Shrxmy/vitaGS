#include <stdexcept>
#include "ps2_runtime_macros.h"
#include "ps2_runtime.h"
#include <ps2_recompiled_functions.h>
#include <ps2_recompiled_stubs.h>

#include "ps2_syscalls.h"
#include "ps2_stubs.h"

#ifdef PS2_FUNCTION_LOG_TRACKER
#include "ps2_log.h"
#endif

// Function: sub_00100000
// Address: 0x100000 - 0x100024
void sub_00100000_0x100000(uint8_t* rdram, R5900Context* ctx, PS2Runtime *runtime) {
#ifdef PS2_FUNCTION_LOG_TRACKER
    PS_LOG_ENTRY("sub_00100000_0x100000");
#endif

    ctx->pc = 0x100000u;

    // 0x100000: 0x3c081000  lui         $t0, 0x1000
    ctx->pc = 0x100000u;
    SET_GPR_S32(ctx, 8, (int32_t)((uint32_t)4096 << 16));
    // 0x100004: 0x3508a000  ori         $t0, $t0, 0xA000
    ctx->pc = 0x100004u;
    SET_GPR_U64(ctx, 8, GPR_U64(ctx, 8) | (uint64_t)(uint16_t)40960);
    // 0x100008: 0xad040010  sw          $a0, 0x10($t0)
    ctx->pc = 0x100008u;
    runtime->Store32(rdram, ctx, 0x1000A010u, GPR_U32(ctx, 4));
    // 0x10000c: 0xad050020  sw          $a1, 0x20($t0)
    ctx->pc = 0x10000cu;
    runtime->Store32(rdram, ctx, 0x1000A020u, GPR_U32(ctx, 5));
    // 0x100010: 0x24090101  addiu       $t1, $zero, 0x101
    ctx->pc = 0x100010u;
    SET_GPR_S32(ctx, 9, (int32_t)ADD32(GPR_U32(ctx, 0), 257));
    // 0x100014: 0xad090000  sw          $t1, 0x0($t0)
    ctx->pc = 0x100014u;
    runtime->Store32(rdram, ctx, 0x1000A000u, GPR_U32(ctx, 9));
    // 0x100018: 0x24a20000  addiu       $v0, $a1, 0x0
    ctx->pc = 0x100018u;
    SET_GPR_S32(ctx, 2, (int32_t)ADD32(GPR_U32(ctx, 5), 0));
    // 0x10001c: 0x3e00008  jr          $ra
    ctx->pc = 0x10001Cu;
    {
        const uint32_t jumpTarget = GPR_U32(ctx, 31);
        ctx->pc = jumpTarget;
        #if defined(PS2X_STRICT_RETURN_DIAGNOSTICS) && PS2X_STRICT_RETURN_DIAGNOSTICS
        (void)runtime->dispatchGuestBranch(rdram, ctx, jumpTarget, 0x10001Cu, 0u, PS2Runtime::GuestBranchKind::Return, "JR $ra");
        return;
        #else
        ctx->pc = jumpTarget;
        return;
        #endif
    }
    ctx->pc = 0x100024u;
}
