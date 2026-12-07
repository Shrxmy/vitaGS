/*
 * VitaGS — Standalone PS Vita Hardware Demo (VTGS00001)
 *
 * Demonstrates TWO authentic PlayStation 2 GS hardware pipelines in one 60fps scene:
 *   1. Uploads a 64x64 RGBA32 PS2 texture into virtual GS VRAM via `BITBLTBUF` /
 *      `TRXPOS` / `TRXREG` / `TRXDIR` + `GIFMode::Image`, binds it with `TEX0_1`,
 *      and renders a hardware-textured PS2 `SPRITE` (`PRIM=6 | TME | FST`)!
 *   2. Rotates an RGB PS2 `TRIANGLE` using ARMv7 NEON VU 4x4 matrix math.
 *
 * Press START on PS Vita / Vita3K to exit cleanly.
 * License: MIT
 */

#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "ps2_recompiled_functions.h"
#include "ps2_runtime.h"
#include "vitags/gif_parser.hpp"
#include "vitags/gxm_backend.hpp"
#include "vitags/vu_neon.hpp"

namespace {

inline void push_qw(std::vector<uint64_t> &buf, uint64_t lo, uint64_t hi) {
    buf.push_back(lo);
    buf.push_back(hi);
}

inline uint64_t make_xyz2_packed(float px, float py) {
    const uint64_t x16 = static_cast<uint64_t>((px + 2048.0f) * 16.0f) & 0xFFFFu;
    const uint64_t y16 = static_cast<uint64_t>((py + 2048.0f) * 16.0f) & 0xFFFFu;
    return x16 | (y16 << 32u);
}

inline uint64_t make_uv_packed(float u_texels, float v_texels) {
    const uint64_t u14 = static_cast<uint64_t>(u_texels * 16.0f) & 0x3FFFu;
    const uint64_t v14 = static_cast<uint64_t>(v_texels * 16.0f) & 0x3FFFu;
    return u14 | (v14 << 32u);
}

/// Uploads a 64x64 RGBA32 checkerboard/gradient texture to GS VRAM block 0x0100 (byte 0x10000)
/// using genuine PS2 BITBLTBUF -> TRXPOS -> TRXREG -> TRXDIR -> GIFMode::Image packets!
void upload_demo_texture(vitags::GifParser &parser) {
    std::vector<uint64_t> pkt;
    pkt.reserve(2060);

    // 1) A+D header: 4 GS transfer register writes, EOP = 0
    const uint64_t ad_tag = 4ull | (1ull << 60u);
    push_qw(pkt, ad_tag, 0xEull);
    // BITBLTBUF (0x50): DBP = 0x100 (64 KiB), DBW = 1 (64 px), DPSM = 0 (PSMCT32)
    push_qw(pkt, (0x100ull << 32u) | (1ull << 48u), 0x50ull);
    // TRXPOS (0x51): DSAX = 0, DSAY = 0
    push_qw(pkt, 0ull, 0x51ull);
    // TRXREG (0x52): RRW = 64, RRH = 64
    push_qw(pkt, 64ull | (64ull << 32u), 0x52ull);
    // TRXDIR (0x53): XDIR = 0 (Host -> Local VRAM)
    push_qw(pkt, 0ull, 0x53ull);

    // 2) IMAGE GIFTag: 64*64 pixels / 4 pixels per qword = 1024 qwords, FLG = IMAGE (2), EOP = 1
    const uint64_t img_tag = 1024ull | (1ull << 15u) | (2ull << 58u);
    push_qw(pkt, img_tag, 0ull);

    for (uint32_t y = 0; y < 64u; ++y) {
        for (uint32_t x = 0; x < 64u; x += 4u) {
            uint32_t px[4];
            for (uint32_t k = 0; k < 4u; ++k) {
                const uint32_t xx = x + k;
                const bool checker = (((xx >> 3u) ^ (y >> 3u)) & 1u) != 0;
                const uint8_t r = checker ? static_cast<uint8_t>(xx * 4u) : 32u;
                const uint8_t g = checker ? static_cast<uint8_t>(y * 4u) : 180u;
                const uint8_t b = checker ? 240u : static_cast<uint8_t>(255u - xx * 3u);
                const uint8_t a = 0x80u; // PS2 opaque alpha!
                px[k] = static_cast<uint32_t>(r) |
                        (static_cast<uint32_t>(g) << 8u) |
                        (static_cast<uint32_t>(b) << 16u) |
                        (static_cast<uint32_t>(a) << 24u);
            }
            const uint64_t lo = static_cast<uint64_t>(px[0]) | (static_cast<uint64_t>(px[1]) << 32u);
            const uint64_t hi = static_cast<uint64_t>(px[2]) | (static_cast<uint64_t>(px[3]) << 32u);
            push_qw(pkt, lo, hi);
        }
    }

    parser.submit_packet(pkt.data(), pkt.size() * sizeof(uint64_t));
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

    // Guest PS2 EE RDRAM window (2 MiB is plenty for our recompiled GIF DMA demo!)
    std::vector<uint8_t> rdram(2u * 1024u * 1024u, 0u);
    PS2Runtime ps2_runtime(parser, rdram.data(), static_cast<uint32_t>(rdram.size()));
    R5900Context cpu_ctx{};

    // Upload our 64x64 RGBA32 PS2 texture once into GS VRAM via GIFMode::Image!
    upload_demo_texture(parser);

    // Interactive player position driven by PS Vita D-Pad -> recompiled PS2 MIPS ELF!
    float player_x = 296.0f;
    float player_y = 350.0f;

    float angle = 0.0f;
    std::vector<uint64_t> gif_buf;
    gif_buf.reserve(128);

    SceCtrlData pad{};
    while (true) {
        sceCtrlPeekBufferPositive(0, &pad, 1);
        if (pad.buttons & SCE_CTRL_START) {
            break;
        }

        // Map PS Vita D-Pad / Face buttons -> PS2 DualShock 2 pad state
        uint32_t ps2_pad = 0u;
        if (pad.buttons & SCE_CTRL_UP)    { ps2_pad |= vitags::kPadUp;    player_y -= 4.0f; }
        if (pad.buttons & SCE_CTRL_DOWN)  { ps2_pad |= vitags::kPadDown;  player_y += 4.0f; }
        if (pad.buttons & SCE_CTRL_LEFT)  { ps2_pad |= vitags::kPadLeft;  player_x -= 4.0f; }
        if (pad.buttons & SCE_CTRL_RIGHT) { ps2_pad |= vitags::kPadRight; player_x += 4.0f; }
        if (pad.buttons & SCE_CTRL_CROSS) { ps2_pad |= vitags::kPadCross; }
        ps2_runtime.mini().set_pad_buttons(ps2_pad);

        if (player_x < 0.0f)   player_x = 0.0f;
        if (player_x > 592.0f) player_x = 592.0f;
        if (player_y < 0.0f)   player_y = 0.0f;
        if (player_y > 400.0f) player_y = 400.0f;

        gif_buf.clear();

        // 1) Authentic PS2 fullscreen SPRITE clear (#141824)
        const uint64_t clear_tag = 2ull | (1ull << 46u) | (6ull << 47u) | (2ull << 60u);
        push_qw(gif_buf, clear_tag, 0x51ull);
        push_qw(gif_buf, 0x0000001800000014ull, 0x0000008000000024ull);
        push_qw(gif_buf, make_xyz2_packed(0.0f, 0.0f), 0ull);
        push_qw(gif_buf, 0x0000001800000014ull, 0x0000008000000024ull);
        push_qw(gif_buf, make_xyz2_packed(640.0f, 448.0f), 0ull);

        // 2) Bind TEX0_1 (TBP0=0x100, TBW=1, PSM=0, TW=6 [64], TH=6 [64]) and draw a textured PS2 SPRITE!
        const uint64_t tex_ad_tag = 1ull | (1ull << 60u);
        push_qw(gif_buf, tex_ad_tag, 0xEull);
        const uint64_t tex0_val = 0x100ull | (1ull << 14u) | (6ull << 26u) | (6ull << 30u);
        push_qw(gif_buf, tex0_val, 0x06ull);

        // PRIM = SPRITE(6) | TME(1<<4) | FST/UV(1<<8) = 0x116
        const uint64_t spr_prim = 6ull | (1ull << 4u) | (1ull << 8u);
        const uint64_t spr_tag  = 2ull | (1ull << 46u) | (spr_prim << 47u) | (2ull << 60u);
        // REGS: reg0 = UV (3), reg1 = XYZ2 (5) -> 0x53
        push_qw(gif_buf, spr_tag, 0x53ull);
        const float bob_y = std::sin(angle * 1.5f) * 28.0f;
        push_qw(gif_buf, make_uv_packed(0.0f, 0.0f), 0ull);
        push_qw(gif_buf, make_xyz2_packed(420.0f, 144.0f + bob_y), 0ull);
        push_qw(gif_buf, make_uv_packed(64.0f, 64.0f), 0ull);
        push_qw(gif_buf, make_xyz2_packed(580.0f, 304.0f + bob_y), 0ull);

        // 3) ARMv7 NEON rotated RGB PS2 TRIANGLE on the left!
        const float c = std::cos(angle);
        const float s = std::sin(angle);
        vitags::VuMat4 rot{};
        rot.col[0] = vitags::Vf128::make(c,    s,    0.0f, 0.0f);
        rot.col[1] = vitags::Vf128::make(-s,   c,    0.0f, 0.0f);
        rot.col[2] = vitags::Vf128::make(0.0f, 0.0f, 1.0f, 0.0f);
        rot.col[3] = vitags::Vf128::make(210.0f, 224.0f, 0.0f, 1.0f);

        const vitags::Vf128 p0 = vitags::vu_mat4_mul_vec(rot, vitags::Vf128::make(0.0f, -120.0f, 0.0f, 1.0f));
        const vitags::Vf128 p1 = vitags::vu_mat4_mul_vec(rot, vitags::Vf128::make(135.0f, 100.0f, 0.0f, 1.0f));
        const vitags::Vf128 p2 = vitags::vu_mat4_mul_vec(rot, vitags::Vf128::make(-135.0f, 100.0f, 0.0f, 1.0f));

        const uint64_t tri_tag = 3ull | (1ull << 15u) | (1ull << 46u) | (3ull << 47u) | (2ull << 60u);
        push_qw(gif_buf, tri_tag, 0x51ull);
        push_qw(gif_buf, 0x000000FFull, 0x0000008000000000ull);
        push_qw(gif_buf, make_xyz2_packed(p0.x, p0.y), 0ull);
        push_qw(gif_buf, 0x000000FF00000000ull, 0x0000008000000000ull);
        push_qw(gif_buf, make_xyz2_packed(p1.x, p1.y), 0ull);
        push_qw(gif_buf, 0x0ull, 0x00000080000000FFull);
        push_qw(gif_buf, make_xyz2_packed(p2.x, p2.y), 0ull);

        parser.begin_frame();

        // Copy the main scene GIF packet into guest RDRAM and kick via recompiled `sub_00100000_0x100000`!
        constexpr uint32_t kGuestPacketAddr = 0x00110000u;
        const size_t packet_bytes = gif_buf.size() * sizeof(uint64_t);
        const uint32_t packet_qwc = static_cast<uint32_t>(packet_bytes / 16u);
        std::memcpy(rdram.data() + kGuestPacketAddr, gif_buf.data(), packet_bytes);

        cpu_ctx.r[29].lo = 0x001F0000u;     // $sp = PS2 guest stack top
        cpu_ctx.r[4].lo  = kGuestPacketAddr;
        cpu_ctx.r[5].lo  = packet_qwc;
        cpu_ctx.r[31].lo = 0x00100024u;
        sub_00100000_0x100000(rdram.data(), &cpu_ctx, &ps2_runtime);

        // Now execute the REAL multi-function recompiled PS2 program `entry_0x1000c0`:
        // it saves $ra/$s0 on the guest stack, builds a 5-qword golden 48x48 PS2 SPRITE
        // packet at (player_x, player_y) in EE RDRAM via JAL -> sub_00100028, and kicks
        // GIF DMA via JAL -> sub_00100000! Move it live with the Vita D-Pad!
        const uint32_t box_x = static_cast<uint32_t>(player_x);
        const uint32_t box_y = static_cast<uint32_t>(player_y);
        cpu_ctx.r[29].lo = 0x001F0000u;     // $sp
        cpu_ctx.r[4].lo  = 0x00120000u;     // $a0 = guest RDRAM scratch buffer for MIPS-built GIF packet
        cpu_ctx.r[5].lo  = box_x;           // $a1 = X px
        cpu_ctx.r[6].lo  = box_y;           // $a2 = Y px
        cpu_ctx.r[31].lo = 0x001000FCu;     // $ra
        cpu_ctx.pc       = 0x001000C0u;
        entry_0x1000c0(rdram.data(), &cpu_ctx, &ps2_runtime);

        gxm.begin_scene();
        gxm.draw_batches(parser);
        gxm.end_scene_and_present();

        angle += 0.025f;
    }

    gxm.shutdown();
    sceKernelExitProcess(0);
    return 0;
}
