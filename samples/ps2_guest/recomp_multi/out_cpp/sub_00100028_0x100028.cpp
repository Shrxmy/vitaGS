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

// Function: sub_00100028
// Address: 0x100028 - 0x1000c0
void sub_00100028_0x100028(uint8_t* rdram, R5900Context* ctx, PS2Runtime *runtime) {
#ifdef PS2_FUNCTION_LOG_TRACKER
    PS_LOG_ENTRY("sub_00100028_0x100028");
#endif

    ctx->pc = 0x100028u;

    // 0x100028: 0x34088002  ori         $t0, $zero, 0x8002
    ctx->pc = 0x100028u;
    SET_GPR_U64(ctx, 8, GPR_U64(ctx, 0) | (uint64_t)(uint16_t)32770);
    // 0x10002c: 0xac880000  sw          $t0, 0x0($a0)
    ctx->pc = 0x10002cu;
    WRITE32(ADD32(GPR_U32(ctx, 4), 0), GPR_U32(ctx, 8));
    // 0x100030: 0x3c082003  lui         $t0, 0x2003
    ctx->pc = 0x100030u;
    SET_GPR_S32(ctx, 8, (int32_t)((uint32_t)8195 << 16));
    // 0x100034: 0x35084000  ori         $t0, $t0, 0x4000
    ctx->pc = 0x100034u;
    SET_GPR_U64(ctx, 8, GPR_U64(ctx, 8) | (uint64_t)(uint16_t)16384);
    // 0x100038: 0xac880004  sw          $t0, 0x4($a0)
    ctx->pc = 0x100038u;
    WRITE32(ADD32(GPR_U32(ctx, 4), 4), GPR_U32(ctx, 8));
    // 0x10003c: 0x34080051  ori         $t0, $zero, 0x51
    ctx->pc = 0x10003cu;
    SET_GPR_U64(ctx, 8, GPR_U64(ctx, 0) | (uint64_t)(uint16_t)81);
    // 0x100040: 0xac880008  sw          $t0, 0x8($a0)
    ctx->pc = 0x100040u;
    WRITE32(ADD32(GPR_U32(ctx, 4), 8), GPR_U32(ctx, 8));
    // 0x100044: 0xac80000c  sw          $zero, 0xC($a0)
    ctx->pc = 0x100044u;
    WRITE32(ADD32(GPR_U32(ctx, 4), 12), GPR_U32(ctx, 0));
    // 0x100048: 0x340800ff  ori         $t0, $zero, 0xFF
    ctx->pc = 0x100048u;
    SET_GPR_U64(ctx, 8, GPR_U64(ctx, 0) | (uint64_t)(uint16_t)255);
    // 0x10004c: 0x340900c8  ori         $t1, $zero, 0xC8
    ctx->pc = 0x10004cu;
    SET_GPR_U64(ctx, 9, GPR_U64(ctx, 0) | (uint64_t)(uint16_t)200);
    // 0x100050: 0x340a0030  ori         $t2, $zero, 0x30
    ctx->pc = 0x100050u;
    SET_GPR_U64(ctx, 10, GPR_U64(ctx, 0) | (uint64_t)(uint16_t)48);
    // 0x100054: 0x340b0080  ori         $t3, $zero, 0x80
    ctx->pc = 0x100054u;
    SET_GPR_U64(ctx, 11, GPR_U64(ctx, 0) | (uint64_t)(uint16_t)128);
    // 0x100058: 0xac880010  sw          $t0, 0x10($a0)
    ctx->pc = 0x100058u;
    WRITE32(ADD32(GPR_U32(ctx, 4), 16), GPR_U32(ctx, 8));
    // 0x10005c: 0xac890014  sw          $t1, 0x14($a0)
    ctx->pc = 0x10005cu;
    WRITE32(ADD32(GPR_U32(ctx, 4), 20), GPR_U32(ctx, 9));
    // 0x100060: 0xac8a0018  sw          $t2, 0x18($a0)
    ctx->pc = 0x100060u;
    WRITE32(ADD32(GPR_U32(ctx, 4), 24), GPR_U32(ctx, 10));
    // 0x100064: 0xac8b001c  sw          $t3, 0x1C($a0)
    ctx->pc = 0x100064u;
    WRITE32(ADD32(GPR_U32(ctx, 4), 28), GPR_U32(ctx, 11));
    // 0x100068: 0xac880030  sw          $t0, 0x30($a0)
    ctx->pc = 0x100068u;
    WRITE32(ADD32(GPR_U32(ctx, 4), 48), GPR_U32(ctx, 8));
    // 0x10006c: 0xac890034  sw          $t1, 0x34($a0)
    ctx->pc = 0x10006cu;
    WRITE32(ADD32(GPR_U32(ctx, 4), 52), GPR_U32(ctx, 9));
    // 0x100070: 0xac8a0038  sw          $t2, 0x38($a0)
    ctx->pc = 0x100070u;
    WRITE32(ADD32(GPR_U32(ctx, 4), 56), GPR_U32(ctx, 10));
    // 0x100074: 0xac8b003c  sw          $t3, 0x3C($a0)
    ctx->pc = 0x100074u;
    WRITE32(ADD32(GPR_U32(ctx, 4), 60), GPR_U32(ctx, 11));
    // 0x100078: 0x24a80800  addiu       $t0, $a1, 0x800
    ctx->pc = 0x100078u;
    SET_GPR_S32(ctx, 8, (int32_t)ADD32(GPR_U32(ctx, 5), 2048));
    // 0x10007c: 0x84100  sll         $t0, $t0, 4
    ctx->pc = 0x10007cu;
    SET_GPR_S32(ctx, 8, (int32_t)SLL32(GPR_U32(ctx, 8), 4));
    // 0x100080: 0x24c90800  addiu       $t1, $a2, 0x800
    ctx->pc = 0x100080u;
    SET_GPR_S32(ctx, 9, (int32_t)ADD32(GPR_U32(ctx, 6), 2048));
    // 0x100084: 0x94900  sll         $t1, $t1, 4
    ctx->pc = 0x100084u;
    SET_GPR_S32(ctx, 9, (int32_t)SLL32(GPR_U32(ctx, 9), 4));
    // 0x100088: 0xac880020  sw          $t0, 0x20($a0)
    ctx->pc = 0x100088u;
    WRITE32(ADD32(GPR_U32(ctx, 4), 32), GPR_U32(ctx, 8));
    // 0x10008c: 0xac890024  sw          $t1, 0x24($a0)
    ctx->pc = 0x10008cu;
    WRITE32(ADD32(GPR_U32(ctx, 4), 36), GPR_U32(ctx, 9));
    // 0x100090: 0xac800028  sw          $zero, 0x28($a0)
    ctx->pc = 0x100090u;
    WRITE32(ADD32(GPR_U32(ctx, 4), 40), GPR_U32(ctx, 0));
    // 0x100094: 0xac80002c  sw          $zero, 0x2C($a0)
    ctx->pc = 0x100094u;
    WRITE32(ADD32(GPR_U32(ctx, 4), 44), GPR_U32(ctx, 0));
    // 0x100098: 0x24a80830  addiu       $t0, $a1, 0x830
    ctx->pc = 0x100098u;
    SET_GPR_S32(ctx, 8, (int32_t)ADD32(GPR_U32(ctx, 5), 2096));
    // 0x10009c: 0x84100  sll         $t0, $t0, 4
    ctx->pc = 0x10009cu;
    SET_GPR_S32(ctx, 8, (int32_t)SLL32(GPR_U32(ctx, 8), 4));
    // 0x1000a0: 0x24c90830  addiu       $t1, $a2, 0x830
    ctx->pc = 0x1000a0u;
    SET_GPR_S32(ctx, 9, (int32_t)ADD32(GPR_U32(ctx, 6), 2096));
    // 0x1000a4: 0x94900  sll         $t1, $t1, 4
    ctx->pc = 0x1000a4u;
    SET_GPR_S32(ctx, 9, (int32_t)SLL32(GPR_U32(ctx, 9), 4));
    // 0x1000a8: 0xac880040  sw          $t0, 0x40($a0)
    ctx->pc = 0x1000a8u;
    WRITE32(ADD32(GPR_U32(ctx, 4), 64), GPR_U32(ctx, 8));
    // 0x1000ac: 0xac890044  sw          $t1, 0x44($a0)
    ctx->pc = 0x1000acu;
    WRITE32(ADD32(GPR_U32(ctx, 4), 68), GPR_U32(ctx, 9));
    // 0x1000b0: 0xac800048  sw          $zero, 0x48($a0)
    ctx->pc = 0x1000b0u;
    WRITE32(ADD32(GPR_U32(ctx, 4), 72), GPR_U32(ctx, 0));
    // 0x1000b4: 0xac80004c  sw          $zero, 0x4C($a0)
    ctx->pc = 0x1000b4u;
    WRITE32(ADD32(GPR_U32(ctx, 4), 76), GPR_U32(ctx, 0));
    // 0x1000b8: 0x3e00008  jr          $ra
    ctx->pc = 0x1000B8u;
    {
        const uint32_t jumpTarget = GPR_U32(ctx, 31);
        ctx->pc = jumpTarget;
        #if defined(PS2X_STRICT_RETURN_DIAGNOSTICS) && PS2X_STRICT_RETURN_DIAGNOSTICS
        (void)runtime->dispatchGuestBranch(rdram, ctx, jumpTarget, 0x1000B8u, 0u, PS2Runtime::GuestBranchKind::Return, "JR $ra");
        return;
        #else
        ctx->pc = jumpTarget;
        return;
        #endif
    }
    ctx->pc = 0x1000C0u;
}
