/*
 * VitaGS — PS Vita Entry Point for Statically Recompiled Retail PS2 Title:
 *          Fate/stay night [Realta Nua] (SLPM_665.13)
 *
 * Uses VitaGS's zero-bloat host shim (`sceGxm` + `sceCtrl`) + upstream
 * `ps2xRuntime` & `ps2xIOP` (zero raylib, zero SDL2, zero gl4es, zero ffmpeg).
 */

#include "ps2_recompiled_functions.h"
#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"
#include "ps2_stubs.h"
#include "ps2_syscalls.h"
#include "vitags/host_shim/raylib.h"
#include "vitags/ps2recomp_adapter.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>
#include <system_error>
#include <thread>

#if defined(__vita__)
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
extern "C" {
unsigned int _newlib_heap_size_user     = 192u * 1024u * 1024u;
unsigned int sceUserMainThreadStackSize = 2u * 1024u * 1024u;
}
#define VGS_LOG(...) do { sceClibPrintf(__VA_ARGS__); } while (0)
#else
#define VGS_LOG(...) do { std::fprintf(stderr, __VA_ARGS__); } while (0)
#endif

namespace {

// `_init` (0x2A98F0) is called indirectly via `jalr $s0` in crt0 (0x100334) right
// before `main` (0x1071A8). Both of its callees (`0x1000A0` frame_dummy and
// `0x24E840` __do_global_ctors_aux) are already statically recompiled!
void hle_crt_init_0x2a98f0(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
    const uint32_t saved_ra = GPR_U32(ctx, 31);
    SET_GPR_U32(ctx, 31, 0x002A9900u);
    ctx->pc = 0x001000A0u;
    sub_001000A0_0x1000a0(rdram, ctx, runtime);
    SET_GPR_U32(ctx, 31, 0x002A9908u);
    ctx->pc = 0x0024E840u;
    sub_0024E840_0x24e840(rdram, ctx, runtime);
    SET_GPR_U32(ctx, 31, saved_ra);
    ctx->pc = saved_ra;
}

template <void (*Fn)(uint8_t *, R5900Context *, PS2Runtime *)>
void hle_return_wrapper(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
    Fn(rdram, ctx, runtime);
    ctx->pc = GPR_U32(ctx, 31);
}

void hle_noop_return(uint8_t * /*rdram*/, R5900Context *ctx, PS2Runtime * /*runtime*/) {
    ctx->pc = GPR_U32(ctx, 31);
}

// Route Fate/stay night's stripped libc `printf` (0x251498) directly to Vita3K's TTY
// log so we avoid stdio's missing-target `__smakebuf` branch AND get live H3D engine logs!
void hle_guest_printf(uint8_t *rdram, R5900Context *ctx, PS2Runtime * /*runtime*/) {
    const uint32_t fmt_addr = GPR_U32(ctx, 4) & 0x01FFFFFFu;
    if (fmt_addr < 32u * 1024u * 1024u) {
        const char *fmt = reinterpret_cast<const char *>(rdram + fmt_addr);
        VGS_LOG("[FSN:printf] %.160s\n", fmt);
    }
    SET_GPR_S32(ctx, 2, 0);
    ctx->pc = GPR_U32(ctx, 31);
}

// `_vfprintf_r` / `fprintf` (0x256D18) takes (reent, FILE*, fmt, ...) -> fmt in $a2!
void hle_guest_vfprintf_r(uint8_t *rdram, R5900Context *ctx, PS2Runtime * /*runtime*/) {
    const uint32_t fmt_addr = GPR_U32(ctx, 6) & 0x01FFFFFFu;
    if (fmt_addr < 32u * 1024u * 1024u) {
        const char *fmt = reinterpret_cast<const char *>(rdram + fmt_addr);
        VGS_LOG("[FSN:fprintf] %.160s\n", fmt);
    }
    SET_GPR_S32(ctx, 2, 0);
    ctx->pc = GPR_U32(ctx, 31);
}

// Reentrant newlib `_malloc_r(reent, size)` / `_free_r(reent, ptr)` take their real
// argument in `$a1` — shift `$a1 -> $a0` and delegate to ps2xRuntime's HLE heap!
template <void (*Fn)(uint8_t *, R5900Context *, PS2Runtime *)>
void hle_reent_1arg_wrapper(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
    SET_GPR_U64(ctx, 4, GPR_U64(ctx, 5));
    Fn(rdram, ctx, runtime);
    ctx->pc = GPR_U32(ctx, 31);
}

} // namespace

int main(int argc, char *argv[]) {
    const char *elf_path =
        (argc >= 2 && argv[1] && argv[1][0] != '\0') ? argv[1] : "app0:/SLPM_665.13";

    VGS_LOG("[VitaGS:FSN] Booting retail PS2 ELF: %s\n", elf_path);
    std::cerr << "[VitaGS:FSN] Booting retail PS2 ELF: " << elf_path << std::endl;

    try {
        VGS_LOG("[VitaGS:FSN] 1/4 Constructing PS2Runtime...\n");
        PS2Runtime runtime;

        VGS_LOG("[VitaGS:FSN] 2/4 Initializing PS2Runtime + VitaGS sceGxm...\n");
        if (!runtime.initialize("Fate/stay night (VitaGS)")) {
            VGS_LOG("[VitaGS:FSN] ERROR: runtime.initialize() returned false\n");
            return 1;
        }

        VGS_LOG("[VitaGS:FSN] 3/4 Loading ELF %s...\n", elf_path);
        if (!runtime.loadELF(elf_path)) {
            VGS_LOG("[VitaGS:FSN] ERROR: runtime.loadELF() returned false\n");
            return 1;
        }

        // Route crt0's indirect `_init` (0x2A98F0) & `_fini` (0x2A9914) so execution
        // flows straight into `main(argc, argv)` at 0x1071A8!
        auto override_fn = [](uint32_t addr, PS2Runtime::RecompiledFunction fn) {
            if (addr >= g_ps2RecompiledFunctionTableBase &&
                addr < g_ps2RecompiledFunctionTableEnd) {
                g_ps2RecompiledFunctionTable[(addr - g_ps2RecompiledFunctionTableBase) >> 2] = fn;
            }
        };
        override_fn(0x002A98F0u, &hle_crt_init_0x2a98f0);
        override_fn(0x002A9914u, &hle_noop_return);

        // Stripped Sony EE SDK `libsif` RPC & `libcdvd` wrappers — route to ps2xRuntime's
        // HLE IOP/CDVD engine so boot doesn't spin waiting on raw IOP hardware!
        override_fn(0x0025EC08u, &hle_return_wrapper<ps2_syscalls::SifInitRpc>);
        override_fn(0x0025F3A0u, &hle_return_wrapper<ps2_syscalls::SifBindRpc>);
        override_fn(0x0025F570u, &hle_return_wrapper<ps2_syscalls::SifCallRpc>);
        override_fn(0x0025F768u, &hle_return_wrapper<ps2_syscalls::SifCheckStatRpc>);
        override_fn(0x002386C0u, &hle_return_wrapper<ps2_stubs::sceCdInit>);
        override_fn(0x002388E0u, &hle_return_wrapper<ps2_stubs::sceCdDiskReady>);
        override_fn(0x00251498u, &hle_guest_printf);
        override_fn(0x00256D18u, &hle_guest_vfprintf_r);
        // Stripped newlib dlmalloc (`malloc`/`_malloc_r`/`free`/`_free_r`) -> HLE guest heap
        override_fn(0x00250518u, &hle_return_wrapper<ps2_stubs::malloc>);
        override_fn(0x002507B0u, &hle_reent_1arg_wrapper<ps2_stubs::malloc>);
        override_fn(0x00250538u, &hle_return_wrapper<ps2_stubs::free>);
        override_fn(0x0024F1C8u, &hle_reent_1arg_wrapper<ps2_stubs::free>);

        // Swap upstream GSCpuBackend -> VitaGS hardware PowerVR SGX (sceGxm) backend!
        ::setenv("PS2X_GS_ASYNC", "0", 1);
        auto hw_backend = std::make_unique<vitags::VitaGSRasterBackend>();
        vitags::VitaGSRasterBackend *hw_ptr = hw_backend.get();
        runtime.gs().setRasterBackend(std::move(hw_backend));
        vitags_host_shim::set_hardware_draw_callback(
            [](vitags::GxmBackend &gxm, void *user) {
                static_cast<vitags::VitaGSRasterBackend *>(user)->draw_to_gxm(gxm);
            },
            hw_ptr);

        VGS_LOG("[VitaGS:FSN] 4/4 Entering runtime.run() (Hardware VitaGSRasterBackend active!)...\n");

        std::atomic<bool> diag_stop{false};
        struct DiagGuard {
            std::atomic<bool> &stop;
            std::thread worker;
            ~DiagGuard() {
                stop.store(true);
                if (worker.joinable()) {
                    worker.join();
                }
            }
        } diag{diag_stop, std::thread([&]() {
            for (int i = 0; i < 20 && !diag_stop.load(); ++i) {
                std::this_thread::sleep_for(std::chrono::seconds(1));
                const auto &gs = runtime.memory().gs();
                VGS_LOG("[VitaGS:FSN] t=%ds pc=0x%08x ra=0x%08x dma=%llu gif=%llu gsw=%llu vif=%llu dispfb1=0x%016llx disp1=0x%016llx\n",
                        i + 1,
                        runtime.m_debugPc.load(),
                        runtime.m_debugRa.load(),
                        static_cast<unsigned long long>(runtime.memory().dmaStartCount()),
                        static_cast<unsigned long long>(runtime.memory().gifCopyCount()),
                        static_cast<unsigned long long>(runtime.memory().gsWriteCount()),
                        static_cast<unsigned long long>(runtime.memory().vifWriteCount()),
                        static_cast<unsigned long long>(gs.dispfb1),
                        static_cast<unsigned long long>(gs.display1));
            }
        })};

        runtime.run();
        VGS_LOG("[VitaGS:FSN] Clean exit.\n");
    } catch (const std::system_error &e) {
        VGS_LOG("[VitaGS:FSN] std::system_error code=%d cat=%s what=%s\n",
                e.code().value(), e.code().category().name(), e.what());
    } catch (const std::exception &e) {
        VGS_LOG("[VitaGS:FSN] std::exception: %s\n", e.what());
    } catch (...) {
        VGS_LOG("[VitaGS:FSN] unknown exception\n");
    }

#if defined(__vita__)
    sceKernelExitProcess(0);
#endif
    return 0;
}
