/*
 * VitaGS — Standalone PS Vita Hardware Demo (VTGS00001)
 *
 * Feeds authentic 128-bit PlayStation 2 GIF DMA packets (GIFTag + A+D +
 * PRIM + RGBAQ + XYZ2) animated with ARMv7 NEON VU math directly into
 * `vitags::GifParser` -> `vitags::GxmBackend` (`sceGxm`) at 60fps.
 *
 * Press START on PS Vita / Vita3K to exit cleanly.
 * License: MIT
 */

#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>

#include <cmath>
#include <cstdint>
#include <vector>

#include "vitags/gif_parser.hpp"
#include "vitags/gxm_backend.hpp"
#include "vitags/vu_neon.hpp"

namespace {

inline void push_qw(std::vector<uint64_t> &buf, uint64_t lo, uint64_t hi) {
    buf.push_back(lo);
    buf.push_back(hi);
}

inline uint64_t make_xyz2_packed(float px, float py, uint32_t z = 0) {
    const uint64_t x16 = static_cast<uint64_t>((px + 2048.0f) * 16.0f) & 0xFFFFu;
    const uint64_t y16 = static_cast<uint64_t>((py + 2048.0f) * 16.0f) & 0xFFFFu;
    (void)z;
    return x16 | (y16 << 32u);
}

} // namespace

int main() {
    vitags::GxmBackend gxm;
    if (!gxm.init(65536u)) {
        sceKernelExitProcess(1);
        return 1;
    }

    vitags::GifParser parser;
    parser.context().fb_width  = 640.0f;
    parser.context().fb_height = 448.0f;

    float angle = 0.0f;
    std::vector<uint64_t> gif_buf;
    gif_buf.reserve(64);

    SceCtrlData pad{};
    while (true) {
        sceCtrlPeekBufferPositive(0, &pad, 1);
        if (pad.buttons & SCE_CTRL_START) {
            break;
        }

        // Rotate a 3-vertex PS2 triangle using ARMv7 NEON VU4x4 matrix math!
        const float c = std::cos(angle);
        const float s = std::sin(angle);
        vitags::VuMat4 rot{};
        rot.col[0] = vitags::Vf128::make(c,    s,    0.0f, 0.0f);
        rot.col[1] = vitags::Vf128::make(-s,   c,    0.0f, 0.0f);
        rot.col[2] = vitags::Vf128::make(0.0f, 0.0f, 1.0f, 0.0f);
        rot.col[3] = vitags::Vf128::make(320.0f, 224.0f, 0.0f, 1.0f);

        const vitags::Vf128 p0 = vitags::vu_mat4_mul_vec(rot, vitags::Vf128::make(0.0f, -140.0f, 0.0f, 1.0f));
        const vitags::Vf128 p1 = vitags::vu_mat4_mul_vec(rot, vitags::Vf128::make(160.0f, 120.0f, 0.0f, 1.0f));
        const vitags::Vf128 p2 = vitags::vu_mat4_mul_vec(rot, vitags::Vf128::make(-160.0f, 120.0f, 0.0f, 1.0f));

        // 1) Clear the screen the authentic PS2 way: a fullscreen GS SPRITE (PRIM=6)!
        //    Works identically on real PowerVR SGX tiles and Vita3K Vulkan.
        gif_buf.clear();
        const uint64_t clear_tag_lo =
            2ull                         // NLOOP = 2 vertices (top-left, bottom-right)
            | (0ull << 15u)              // EOP = 0 (more packets follow!)
            | (1ull << 46u)              // PRE = 1
            | (6ull << 47u)              // PRIM = SPRITE (6)
            | (0ull << 58u)              // FLG = PACKED (0)
            | (2ull << 60u);             // NREG = 2 (RGBAQ, XYZ2)
        push_qw(gif_buf, clear_tag_lo, 0x51ull);
        // Dark slate background (#141824, PS2 alpha 0x80)
        push_qw(gif_buf, 0x0000001800000014ull, 0x0000008000000024ull);
        push_qw(gif_buf, make_xyz2_packed(0.0f, 0.0f), 0ull);
        push_qw(gif_buf, 0x0000001800000014ull, 0x0000008000000024ull);
        push_qw(gif_buf, make_xyz2_packed(640.0f, 448.0f), 0ull);

        // 2) Build an authentic PS2 PACKED GIF packet: NLOOP=3, EOP=1, PRE=1, PRIM=TRIANGLE(3), NREG=2 (RGBAQ, XYZ2)
        const uint64_t tag_lo =
            3ull                         // NLOOP = 3 vertices
            | (1ull << 15u)              // EOP = 1
            | (1ull << 46u)              // PRE = 1
            | (3ull << 47u)              // PRIM = TRIANGLE (3)
            | (0ull << 58u)              // FLG = PACKED (0)
            | (2ull << 60u);             // NREG = 2
        const uint64_t tag_hi = 0x51ull; // REGS: reg0 = RGBAQ (1), reg1 = XYZ2 (5)
        push_qw(gif_buf, tag_lo, tag_hi);

        // Vertex 0 (Red)
        push_qw(gif_buf, 0x000000FFull, 0x0000008000000000ull);
        push_qw(gif_buf, make_xyz2_packed(p0.x, p0.y), 0ull);
        // Vertex 1 (Green)
        push_qw(gif_buf, 0x000000FF00000000ull, 0x0000008000000000ull);
        push_qw(gif_buf, make_xyz2_packed(p1.x, p1.y), 0ull);
        // Vertex 2 (Blue)
        push_qw(gif_buf, 0x0ull, 0x00000080000000FFull);
        push_qw(gif_buf, make_xyz2_packed(p2.x, p2.y), 0ull);

        parser.begin_frame();
        parser.submit_packet(gif_buf.data(), gif_buf.size() * sizeof(uint64_t));

        gxm.begin_scene();
        gxm.draw_triangles(parser.vertices().data(), parser.vertices().size());
        gxm.end_scene_and_present();

        angle += 0.025f;
    }

    gxm.shutdown();
    sceKernelExitProcess(0);
    return 0;
}
