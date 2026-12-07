/*
 * Minimal zero-bloat `ps2_runtime.h` shim routing `ran-j/PS2Recomp`'s
 * `PS2Runtime::Store32` directly into `vitags::MiniPs2Runtime` -> `sceGxm`!
 */
#ifndef PS2_RUNTIME_H
#define PS2_RUNTIME_H

#include <cstdint>
#include <cstring>

#include "vitags/mini_ps2_runtime.hpp"

struct R5900Context {
    vitags::MiniR5900Reg r[32]{};
    uint32_t pc = 0;
    uint64_t lo = 0;
    uint64_t hi = 0;
};

class PS2Runtime {
public:
    PS2Runtime(vitags::GifParser &gif, uint8_t *rdram, uint32_t rdram_size)
        : mini_(gif, rdram, rdram_size), rdram_size_(rdram_size) {}

    void Store32(uint8_t *rdram, R5900Context * /*ctx*/, uint32_t addr, uint32_t val) {
        if ((addr & 0x1F000000u) == 0x10000000u) {
            mini_.write_mmio32(addr, val);
        } else if (rdram && (addr & 0x01FFFFFFu) + 4u <= rdram_size_) {
            std::memcpy(rdram + (addr & 0x01FFFFFFu), &val, 4u);
        }
    }

private:
    vitags::MiniPs2Runtime mini_;
    uint32_t rdram_size_ = 0;
};

#endif // PS2_RUNTIME_H
