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

// Function: entry
// Address: 0x1000c0 - 0x1000fc
void entry_0x1000c0(uint8_t* rdram, R5900Context* ctx, PS2Runtime *runtime) {
#ifdef PS2_FUNCTION_LOG_TRACKER
    PS_LOG_ENTRY("entry_0x1000c0");
#endif

    switch (ctx->pc) {
        case 0x1000d8u: goto label_1000d8;
        case 0x1000e8u: goto label_1000e8;
        default: break;
    }

    ctx->pc = 0x1000c0u;

    // 0x1000c0: 0x27bdfff0  addiu       $sp, $sp, -0x10
    ctx->pc = 0x1000c0u;
    SET_GPR_S32(ctx, 29, (int32_t)ADD32(GPR_U32(ctx, 29), 4294967280));
    // 0x1000c4: 0xafbf000c  sw          $ra, 0xC($sp)
    ctx->pc = 0x1000c4u;
    WRITE32(ADD32(GPR_U32(ctx, 29), 12), GPR_U32(ctx, 31));
    // 0x1000c8: 0xafb00008  sw          $s0, 0x8($sp)
    ctx->pc = 0x1000c8u;
    WRITE32(ADD32(GPR_U32(ctx, 29), 8), GPR_U32(ctx, 16));
    // 0x1000cc: 0x24900000  addiu       $s0, $a0, 0x0
    ctx->pc = 0x1000ccu;
    SET_GPR_S32(ctx, 16, (int32_t)ADD32(GPR_U32(ctx, 4), 0));
    // 0x1000d0: 0xc04000a  jal         func_100028
    ctx->pc = 0x1000D0u;
    SET_GPR_U32(ctx, 31, 0x1000D8u);
    ctx->pc = 0x100028u;
    if (!runtime->dispatchGuestBranch(rdram, ctx, 0x100028u, 0x1000D0u, 0x1000D8u, PS2Runtime::GuestBranchKind::DirectCall, "JAL")) {
        return;
    }
    ctx->pc = 0x1000D8u;
label_1000d8:
    // 0x1000d8: 0x26040000  addiu       $a0, $s0, 0x0
    ctx->pc = 0x1000d8u;
    SET_GPR_S32(ctx, 4, (int32_t)ADD32(GPR_U32(ctx, 16), 0));
    // 0x1000dc: 0x24050005  addiu       $a1, $zero, 0x5
    ctx->pc = 0x1000dcu;
    SET_GPR_S32(ctx, 5, (int32_t)ADD32(GPR_U32(ctx, 0), 5));
    // 0x1000e0: 0xc040000  jal         func_100000
    ctx->pc = 0x1000E0u;
    SET_GPR_U32(ctx, 31, 0x1000E8u);
    ctx->pc = 0x100000u;
    if (!runtime->dispatchGuestBranch(rdram, ctx, 0x100000u, 0x1000E0u, 0x1000E8u, PS2Runtime::GuestBranchKind::DirectCall, "JAL")) {
        return;
    }
    ctx->pc = 0x1000E8u;
label_1000e8:
    // 0x1000e8: 0x8fb00008  lw          $s0, 0x8($sp)
    ctx->pc = 0x1000e8u;
    SET_GPR_S32(ctx, 16, (int32_t)READ32(ADD32(GPR_U32(ctx, 29), 8)));
    // 0x1000ec: 0x8fbf000c  lw          $ra, 0xC($sp)
    ctx->pc = 0x1000ecu;
    SET_GPR_S32(ctx, 31, (int32_t)READ32(ADD32(GPR_U32(ctx, 29), 12)));
    // 0x1000f0: 0x27bd0010  addiu       $sp, $sp, 0x10
    ctx->pc = 0x1000f0u;
    SET_GPR_S32(ctx, 29, (int32_t)ADD32(GPR_U32(ctx, 29), 16));
    // 0x1000f4: 0x3e00008  jr          $ra
    ctx->pc = 0x1000F4u;
    {
        const uint32_t jumpTarget = GPR_U32(ctx, 31);
        ctx->pc = jumpTarget;
        #if defined(PS2X_STRICT_RETURN_DIAGNOSTICS) && PS2X_STRICT_RETURN_DIAGNOSTICS
        (void)runtime->dispatchGuestBranch(rdram, ctx, jumpTarget, 0x1000F4u, 0u, PS2Runtime::GuestBranchKind::Return, "JR $ra");
        return;
        #else
        ctx->pc = jumpTarget;
        return;
        #endif
    }
    ctx->pc = 0x1000FCu;
}
