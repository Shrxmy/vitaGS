/*
 * VitaGS — Clean Vita Entry Point for Statically Recompiled PS2 ELFs
 */

#include "ps2_runtime.h"
#include "ps2_stubs.h"
#include "ps2_syscalls.h"
#include "vitags/host_shim/raylib.h"
#include "vitags/ps2recomp_adapter.hpp"

namespace {
template <void (*Fn)(uint8_t *, R5900Context *, PS2Runtime *)>
void hle_return_wrapper(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
    ctx->pc = getRegU32(ctx, 31);
    Fn(rdram, ctx, runtime);
}

void hle_return_zero(uint8_t *, R5900Context *ctx, PS2Runtime *) {
    ctx->pc = getRegU32(ctx, 31);
    setReturnS32(ctx, 0);
}
vitags::VitaGSRasterBackend *g_hw_backend = nullptr;

void hle_vsync_and_commit(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) {
    if (g_hw_backend) {
        g_hw_backend->commit_frame();
    }
    ctx->pc = getRegU32(ctx, 31);
    ps2_stubs::sceGsSyncV(rdram, ctx, runtime);
}
} // namespace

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
unsigned int _newlib_heap_size_user     = 160u * 1024u * 1024u;
unsigned int sceUserMainThreadStackSize = 2u * 1024u * 1024u;
}
#define VGS_LOG(...) do { sceClibPrintf(__VA_ARGS__); } while (0)
#else
#define VGS_LOG(...) do { std::fprintf(stderr, __VA_ARGS__); } while (0)
#endif

int main(int argc, char *argv[]) {
    const char *elf_path =
        (argc >= 2 && argv[1] && argv[1][0] != '\0') ? argv[1] : "app0:/cubes_demo.elf";

    VGS_LOG("[VitaGS] Booting PS2 ELF: %s\n", elf_path);
    std::cerr << "[VitaGS] Booting PS2 ELF: " << elf_path << std::endl;

    try {
        VGS_LOG("[VitaGS] 1/4 Constructing PS2Runtime...\n");
        std::cerr << "[VitaGS] 1/4 Constructing PS2Runtime..." << std::endl;
        PS2Runtime runtime;

        VGS_LOG("[VitaGS] 2/4 Initializing PS2Runtime + VitaGS sceGxm...\n");
        std::cerr << "[VitaGS] 2/4 Initializing PS2Runtime + VitaGS sceGxm..." << std::endl;
        if (!runtime.initialize("PS2 Cubes (VitaGS)")) {
            VGS_LOG("[VitaGS] ERROR: runtime.initialize() returned false\n");
            return 1;
        }

        VGS_LOG("[VitaGS] 3/4 Loading ELF %s...\n", elf_path);
        std::cerr << "[VitaGS] 3/4 Loading ELF " << elf_path << std::endl;
        if (!runtime.loadELF(elf_path)) {
            VGS_LOG("[VitaGS] ERROR: runtime.loadELF() returned false\n");
            return 1;
        }

        // cubes_demo.elf is stripped, so PS2SDK's SIF RPC/CMD wrappers weren't
        // matched by symbol name and would spin forever waiting for raw IOP SIF
        // hardware. Route them cleanly to ps2xRuntime's HLE SIF/RPC handlers!
        auto override_fn = [](uint32_t addr, PS2Runtime::RecompiledFunction fn) {
            if (addr >= g_ps2RecompiledFunctionTableBase &&
                addr < g_ps2RecompiledFunctionTableEnd) {
                g_ps2RecompiledFunctionTable[(addr - g_ps2RecompiledFunctionTableBase) >> 2] = fn;
            }
        };
        override_fn(0x00121F70u, &hle_return_wrapper<ps2_syscalls::SifBindRpc>);
        override_fn(0x00122098u, &hle_return_wrapper<ps2_syscalls::SifCallRpc>);
        override_fn(0x00122250u, &hle_return_wrapper<ps2_stubs::sceSifGetOtherData>);
        override_fn(0x00122390u, &hle_return_wrapper<ps2_syscalls::SifCheckStatRpc>);
        override_fn(0x00122648u, &hle_return_wrapper<ps2_syscalls::SifInitRpc>);
        override_fn(0x001228C8u, &hle_return_wrapper<ps2_syscalls::SifInitRpc>);
        override_fn(0x00123EB8u, &hle_return_wrapper<ps2_syscalls::sceSifSendCmd>);
        // PS2SDK libkernel loadfile wrappers (SifLoadFileInit / SifLoadModule)
        override_fn(0x001246C8u, &hle_return_wrapper<ps2_syscalls::SifInitRpc>);
        override_fn(0x00124278u, &hle_return_wrapper<ps2_syscalls::SifLoadModule>);
        override_fn(0x00124380u, &hle_return_wrapper<ps2_syscalls::SifLoadModule>);
        override_fn(0x001245F0u, &hle_return_wrapper<ps2_syscalls::SifLoadModule>);
        // Stripped PS2SDK libpad init/update (avoids raw PADMAN 0x8000010F IOP RPC spin)
        override_fn(0x00116F18u, &hle_return_zero);
        override_fn(0x00117360u, &hle_return_zero);
        // Stripped PS2SDK libgraph graph_wait_vsync (polls GS_CSR bit 3) -> commit
        // completed VitaGS hardware frame + HLE sceGsSyncV for tear-free 60 FPS!
        override_fn(0x0011C978u, &hle_vsync_and_commit);

        // Install VitaGS's hardware PowerVR SGX `sceGxm` rasterizer backend in place
        // of upstream's CPU software rasterizer (`GSCpuBackend`)!
        // Setting PS2X_GS_ASYNC=0 keeps PS2Runtime::run() from replacing our backend.
        ::setenv("PS2X_GS_ASYNC", "0", 1);
        auto hw_backend = std::make_unique<vitags::VitaGSRasterBackend>();
        g_hw_backend = hw_backend.get();
        runtime.gs().setRasterBackend(std::move(hw_backend));
        vitags_host_shim::set_hardware_draw_callback(
            [](vitags::GxmBackend &gxm, void *user) {
                static_cast<vitags::VitaGSRasterBackend *>(user)->draw_to_gxm(gxm);
            },
            g_hw_backend);

        VGS_LOG("[VitaGS] 4/4 Entering runtime.run() (Hardware VitaGSRasterBackend active!)...\n");
        std::cerr << "[VitaGS] 4/4 Entering runtime.run()..." << std::endl;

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
            for (int i = 0; i < 15 && !diag_stop.load(); ++i) {
                std::this_thread::sleep_for(std::chrono::seconds(1));
                const auto &gs = runtime.memory().gs();
                VGS_LOG("[VitaGS:stat] t=%ds pc=0x%08x ra=0x%08x dma=%llu gif=%llu gsw=%llu vif=%llu dispfb1=0x%016llx disp1=0x%016llx\n",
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
        vitags_host_shim::set_hardware_draw_callback(nullptr, nullptr);
        g_hw_backend = nullptr;

        VGS_LOG("[VitaGS] Clean exit.\n");
    } catch (const std::system_error &e) {
        VGS_LOG("[VitaGS] std::system_error code=%d cat=%s what=%s\n",
                e.code().value(), e.code().category().name(), e.what());
        std::cerr << "[VitaGS] std::system_error code=" << e.code().value()
                  << " cat=" << e.code().category().name()
                  << " what=" << e.what() << std::endl;
    } catch (const std::exception &e) {
        VGS_LOG("[VitaGS] std::exception: %s\n", e.what());
        std::cerr << "[VitaGS] std::exception: " << e.what() << std::endl;
    } catch (...) {
        VGS_LOG("[VitaGS] unknown exception\n");
        std::cerr << "[VitaGS] unknown exception" << std::endl;
    }

#if defined(__vita__)
    sceKernelExitProcess(0);
#endif
    return 0;
}
