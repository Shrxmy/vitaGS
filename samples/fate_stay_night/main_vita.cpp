/*
 * VitaGS — PS Vita Entry Point for Statically Recompiled Retail PS2 Title:
 *          Fate/stay night [Realta Nua] (SLPM_665.13)
 *
 * Uses VitaGS's zero-bloat host shim (`sceGxm` + `sceCtrl`) + upstream
 * `ps2xRuntime` & `ps2xIOP` (zero raylib, zero SDL2, zero gl4es, zero ffmpeg).
 */

#include "ps2_runtime.h"
#include "ps2_stubs.h"
#include "ps2_syscalls.h"
#include "vitags/host_shim/raylib.h"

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

        VGS_LOG("[VitaGS:FSN] 4/4 Entering runtime.run()...\n");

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
