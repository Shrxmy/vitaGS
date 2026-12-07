/*
 * VitaGS — Host PC Unit Tests (PS2 GIF/GS Parser + VU SIMD Math)
 */

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <vector>

#include "ps2_recompiled_functions.h"
#include "ps2_runtime.h"
#include "ps2_syscalls.h"
#include "vitags/gif_parser.hpp"
#include "vitags/texture_decode.hpp"
#include "vitags/vu_neon.hpp"

#define VGS_CHECK(expr)                                                               \
    do {                                                                              \
        if (!(expr)) {                                                                \
            std::cerr << "CHECK FAILED at line " << __LINE__ << ": " #expr "\n";     \
            std::exit(1);                                                             \
        }                                                                             \
    } while (0)

namespace {

void push_qw(std::vector<uint64_t> &buf, uint64_t lo, uint64_t hi) {
    buf.push_back(lo);
    buf.push_back(hi);
}

void test_packed_triangle_and_sprite() {
    vitags::GifParser parser;
    parser.context().fb_width  = 640.0f;
    parser.context().fb_height = 448.0f;

    std::vector<uint64_t> pkt;

    // 1) A+D packet setting XYOFFSET_1 = (2048.0, 2048.0) and kicking a 2-vertex PS2 SPRITE!
    //    SPRITE (6) should expand into 2 triangles = 6 vertices!
    const uint64_t tag_lo =
        4ull              // NLOOP = 4 A+D writes
        | (1ull << 15u)   // EOP = 1
        | (1ull << 60u);  // NREG = 1
    const uint64_t tag_hi = 0xEull; // A+D
    push_qw(pkt, tag_lo, tag_hi);

    // XYOFFSET_1 (0x18): OFX = 2048*16 = 0x8000, OFY = 2048*16 = 0x8000
    push_qw(pkt, 0x0000800000008000ull, 0x18ull);
    // PRIM (0x00): SPRITE = 6
    push_qw(pkt, 6ull, 0x00ull);
    // XYZ2 (0x05): top-left (0, 0) -> (2048*16, 2048*16)
    push_qw(pkt, 0x000080008000ull, 0x05ull);
    // XYZ2 (0x05): bottom-right (640, 448) -> (2688*16=0xA800, 2496*16=0x9C00)
    push_qw(pkt, 0x00009C00A800ull, 0x05ull);

    parser.begin_frame();
    const size_t consumed = parser.submit_packet(pkt.data(), pkt.size() * sizeof(uint64_t));
    VGS_CHECK(consumed == 5u);
    VGS_CHECK(parser.vertices().size() == 6u);

    // Top-left (0,0) maps to NDC (-1.0, +1.0); bottom-right (640,448) maps to (+1.0, -1.0).
    VGS_CHECK(std::fabs(parser.vertices()[0].x - (-1.0f)) < 0.001f);
    VGS_CHECK(std::fabs(parser.vertices()[0].y - 1.0f) < 0.001f);
    VGS_CHECK(std::fabs(parser.vertices()[2].x - 1.0f) < 0.001f);
    VGS_CHECK(std::fabs(parser.vertices()[2].y - (-1.0f)) < 0.001f);
    std::cout << "[PASS] PS2 GIFTag A+D + SPRITE -> 6 sceGxm vertices\n";
}

void test_vu_mat4_transform() {
    vitags::VuMat4 m{};
    m.col[0] = vitags::Vf128::make(2.0f, 0.0f, 0.0f, 0.0f);
    m.col[1] = vitags::Vf128::make(0.0f, 3.0f, 0.0f, 0.0f);
    m.col[2] = vitags::Vf128::make(0.0f, 0.0f, 1.0f, 0.0f);
    m.col[3] = vitags::Vf128::make(10.0f, 20.0f, 0.0f, 1.0f);

    const vitags::Vf128 out = vitags::vu_mat4_mul_vec(m, vitags::Vf128::make(5.0f, 4.0f, 0.0f, 1.0f));
    VGS_CHECK(std::fabs(out.x - 20.0f) < 0.0001f);
    VGS_CHECK(std::fabs(out.y - 32.0f) < 0.0001f);
    VGS_CHECK(std::fabs(out.w - 1.0f) < 0.0001f);
    std::cout << "[PASS] PS2 VU 4x4 matrix vector math\n";
}

void test_vram_image_upload_and_textured_batch() {
    vitags::GifParser parser;
    parser.context().fb_width  = 640.0f;
    parser.context().fb_height = 448.0f;

    std::vector<uint64_t> pkt;
    // 1) A+D transfer setup: DBP=0x100 (byte 0x10000), DBW=1 (64px), 4x1 RGBA32 pixels
    push_qw(pkt, 4ull | (1ull << 60u), 0xEull);
    push_qw(pkt, (0x100ull << 32u) | (1ull << 48u), 0x50ull); // BITBLTBUF
    push_qw(pkt, 0ull, 0x51ull);                              // TRXPOS (0,0)
    push_qw(pkt, 4ull | (1ull << 32u), 0x52ull);              // TRXREG (4x1)
    push_qw(pkt, 0ull, 0x53ull);                              // TRXDIR (Host->Local)

    // 2) IMAGE packet: 1 qword = 4 RGBA32 pixels (R=0xAA, G=0xBB, B=0xCC, A=0x80 -> scaled to 0xFF)
    push_qw(pkt, 1ull | (2ull << 58u), 0ull);
    const uint64_t px = 0x80CCBBAAull;
    push_qw(pkt, px | (px << 32u), px | (px << 32u));

    // 3) Bind TEX0_1 (TBP0=0x100, TBW=1, TW=6 [64], TH=6 [64]) and draw a textured UV SPRITE
    push_qw(pkt, 1ull | (1ull << 60u), 0xEull);
    push_qw(pkt, 0x100ull | (1ull << 14u) | (6ull << 26u) | (6ull << 30u), 0x06ull);

    const uint64_t prim = 6ull | (1ull << 4u) | (1ull << 8u); // SPRITE | TME | FST(UV)
    push_qw(pkt, 2ull | (1ull << 15u) | (1ull << 46u) | (prim << 47u) | (2ull << 60u), 0x53ull);
    push_qw(pkt, 0ull, 0ull); // UV (0, 0)
    push_qw(pkt, 0x000080008000ull, 0ull); // XYZ2 (0, 0)
    push_qw(pkt, (64ull * 16ull) | ((64ull * 16ull) << 32u), 0ull); // UV (64, 64)
    push_qw(pkt, 0x000088008800ull, 0ull); // XYZ2 (128, 128)

    parser.begin_frame();
    const size_t consumed = parser.submit_packet(pkt.data(), pkt.size() * sizeof(uint64_t));
    VGS_CHECK(consumed > 0u);
    VGS_CHECK(parser.vram_generation() == 1u);
    VGS_CHECK(parser.vram()[0x10000] == 0xAAu);
    VGS_CHECK(parser.vram()[0x10001] == 0xBBu);
    VGS_CHECK(parser.vram()[0x10002] == 0xCCu);
    VGS_CHECK(parser.vram()[0x10003] == 0xFFu); // PS2 0x80 alpha scaled to 0xFF!
    VGS_CHECK(parser.batches().size() == 1u);
    VGS_CHECK(parser.batches()[0].textured);
    VGS_CHECK(parser.batches()[0].tex.width == 64u);
    VGS_CHECK(parser.batches()[0].tex.height == 64u);
    VGS_CHECK(std::fabs(parser.vertices()[2].u - 1.0f) < 0.001f);
    VGS_CHECK(std::fabs(parser.vertices()[2].v - 1.0f) < 0.001f);
    std::cout << "[PASS] PS2 BITBLTBUF/IMAGE VRAM upload + TEX0_1 + UV normalization\n";
}

void test_psmt8_psmt4_and_ct16_clut_decode() {
    std::vector<uint8_t> vram(vitags::kPs2VramBytes, 0u);

    // 1) PSMT8 with CSM1 swizzle: index 8 maps to swizzled CLUT slot 16!
    const uint32_t clut_base = 0x20000u; // CBP = 0x200
    const uint32_t swizzled_slot = vitags::csm1_swizzle_index(8u);
    VGS_CHECK(swizzled_slot == 16u);
    vram[clut_base + swizzled_slot * 4u + 0] = 0x11u;
    vram[clut_base + swizzled_slot * 4u + 1] = 0x22u;
    vram[clut_base + swizzled_slot * 4u + 2] = 0x33u;
    vram[clut_base + swizzled_slot * 4u + 3] = 0xFFu;

    const uint32_t tex8_base = 0x10000u;
    vram[tex8_base] = 8u; // pixel (0,0) -> index 8

    vitags::GsTextureDesc d8{};
    d8.base_bytes = tex8_base;
    d8.stride_px  = 64u;
    d8.psm        = vitags::kGsPsmT8;
    d8.width      = 8u;
    d8.height     = 8u;
    d8.cbp_bytes  = clut_base;
    d8.cpsm       = vitags::kGsPsmCt32;
    d8.csm        = 0u; // CSM1 swizzled!

    std::vector<uint8_t> out8(8u * 8u * 4u, 0u);
    vitags::decode_gs_texture_rgba32(d8, vram.data(), vram.size(), out8.data(), 8u, 8u);
    VGS_CHECK(out8[0] == 0x11u && out8[1] == 0x22u && out8[2] == 0x33u && out8[3] == 0xFFu);

    // 2) PSMT4: byte 0x31 -> even pixel = nibble 1, odd pixel = nibble 3 (with CSA=1 -> +16 offset)
    const uint32_t tex4_base = 0x18000u;
    vram[tex4_base] = 0x31u;
    // CLUT entry (16 + 1) = Red, entry (16 + 3) = Green
    vram[clut_base + 17u * 4u + 0] = 0xFFu;
    vram[clut_base + 17u * 4u + 3] = 0xFFu;
    vram[clut_base + 19u * 4u + 1] = 0xFFu;
    vram[clut_base + 19u * 4u + 3] = 0xFFu;

    vitags::GsTextureDesc d4{};
    d4.base_bytes = tex4_base;
    d4.stride_px  = 64u;
    d4.psm        = vitags::kGsPsmT4;
    d4.width      = 8u;
    d4.height     = 8u;
    d4.cbp_bytes  = clut_base;
    d4.cpsm       = vitags::kGsPsmCt32;
    d4.csa        = 1u;

    std::vector<uint8_t> out4(8u * 8u * 4u, 0u);
    vitags::decode_gs_texture_rgba32(d4, vram.data(), vram.size(), out4.data(), 8u, 8u);
    VGS_CHECK(out4[0] == 0xFFu && out4[1] == 0x00u && out4[3] == 0xFFu);
    VGS_CHECK(out4[4] == 0x00u && out4[5] == 0xFFu && out4[7] == 0xFFu);

    std::cout << "[PASS] PS2 PSMT8 (CSM1 swizzle) + PSMT4 (CSA nibbles) CLUT decoding\n";
}

void test_recompiled_ps2_elf_kicks_gif_dma() {
    vitags::GifParser parser;
    parser.context().fb_width  = 640.0f;
    parser.context().fb_height = 448.0f;

    std::vector<uint8_t> rdram(2u * 1024u * 1024u, 0u);
    PS2Runtime runtime(parser, rdram.data(), static_cast<uint32_t>(rdram.size()));
    R5900Context ctx{};

    // Execute the REAL multi-function `ran-j/PS2Recomp`-generated PS2 ELF:
    // entry_0x1000c0 -> JAL sub_00100028 (builds 5-qword PS2 SPRITE in EE RDRAM)
    //                -> JAL sub_00100000 (kicks GIF DMA Ch2 -> VitaGS!)
    ctx.r[29].lo = 0x001F0000u; // $sp
    ctx.r[4].lo  = 0x00120000u; // $a0 = dst pkt addr
    ctx.r[5].lo  = 100u;        // $a1 = x
    ctx.r[6].lo  = 120u;        // $a2 = y
    ctx.r[31].lo = 0x001000FCu; // $ra
    ctx.pc       = 0x001000C0u;

    parser.begin_frame();
    entry_0x1000c0(rdram.data(), &ctx, &runtime);

    VGS_CHECK(ctx.r[2].lo == 5u);        // $v0 returned QWC=5 from kick_gif_dma!
    VGS_CHECK(ctx.r[29].lo == 0x001F0000u); // $sp cleanly balanced!
    VGS_CHECK(parser.vertices().size() == 6u);
    std::cout << "[PASS] Multi-function ran-j/PS2Recomp ELF (2 JALs + $sp stack) built & kicked GIF DMA -> 6 VitaGS vertices\n";
}

void test_source_chain_dma_and_ee_syscalls() {
    vitags::GifParser parser;
    parser.context().fb_width  = 640.0f;
    parser.context().fb_height = 448.0f;

    std::vector<uint8_t> rdram(2u * 1024u * 1024u, 0u);
    PS2Runtime runtime(parser, rdram.data(), static_cast<uint32_t>(rdram.size()));
    R5900Context ctx{};

    // 1) Test EE BIOS syscalls (SetGsCrt + FlushCache + SifSetDma)
    ctx.r[4].lo = 1u; // interlaced
    ctx.r[5].lo = 2u; // NTSC
    ps2_syscalls::SetGsCrt(rdram.data(), &ctx, &runtime);
    ps2_syscalls::FlushCache(rdram.data(), &ctx, &runtime);
    ps2_syscalls::SifSetDma(rdram.data(), &ctx, &runtime);
    VGS_CHECK(runtime.kernel().set_gs_crt_calls == 1u);
    VGS_CHECK(runtime.kernel().flush_cache_calls == 1u);
    VGS_CHECK(ctx.r[2].lo == 1u); // SifSetDma transfer ID

    // 2) Build a real PS2 Source Chain DMA list at 0x00130000:
    //    Tag 0 (REF, ID=3, QWC=5, ADDR=0x00140000) -> references a 5-qword PS2 SPRITE packet
    //    Tag 1 (END, ID=7, QWC=0)                 -> terminates the chain!
    std::vector<uint64_t> sprite_pkt;
    const uint64_t gif_tag = 2ull | (1ull << 15u) | (1ull << 46u) | (6ull << 47u) | (2ull << 60u);
    push_qw(sprite_pkt, gif_tag, 0x51ull);
    push_qw(sprite_pkt, 0x000000FF000000FFull, 0x0000008000000000ull);
    push_qw(sprite_pkt, 0x0000800000008000ull, 0ull);
    push_qw(sprite_pkt, 0x000000FF000000FFull, 0x0000008000000000ull);
    push_qw(sprite_pkt, 0x0000840000008400ull, 0ull);
    std::memcpy(rdram.data() + 0x00140000u, sprite_pkt.data(), sprite_pkt.size() * sizeof(uint64_t));

    std::vector<uint64_t> chain;
    // DMATag 0: QWC=5, ID=3 (REF), ADDR=0x00140000
    push_qw(chain, 5ull | (3ull << 28u) | (0x00140000ull << 32u), 0ull);
    // DMATag 1: QWC=0, ID=7 (END)
    push_qw(chain, 0ull | (7ull << 28u), 0ull);
    std::memcpy(rdram.data() + 0x00130000u, chain.data(), chain.size() * sizeof(uint64_t));

    // Kick GIF DMA Channel 2 in Source Chain Mode (D2_TADR=0x00130000, D2_CHCR=0x105 [MOD=1, STR=1])
    parser.begin_frame();
    runtime.Store32(rdram.data(), &ctx, vitags::kEeD2TadrAddr, 0x00130000u);
    runtime.Store32(rdram.data(), &ctx, vitags::kEeD2ChcrAddr, 0x00000105u);
    VGS_CHECK(parser.vertices().size() == 6u);
    std::cout << "[PASS] PS2 Source Chain DMA (REF -> END) + EE BIOS syscalls -> 6 VitaGS vertices\n";
}

} // namespace

int main() {
    test_packed_triangle_and_sprite();
    test_vu_mat4_transform();
    test_vram_image_upload_and_textured_batch();
    test_psmt8_psmt4_and_ct16_clut_decode();
    test_recompiled_ps2_elf_kicks_gif_dma();
    test_source_chain_dma_and_ee_syscalls();
    std::cout << "ALL VITAGS HOST TESTS PASSED!\n";
    return 0;
}
