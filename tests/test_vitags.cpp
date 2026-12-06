/*
 * VitaGS — Host PC Unit Tests (PS2 GIF/GS Parser + VU SIMD Math)
 */

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <vector>

#include "vitags/gif_parser.hpp"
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

} // namespace

int main() {
    test_packed_triangle_and_sprite();
    test_vu_mat4_transform();
    std::cout << "ALL VITAGS HOST TESTS PASSED!\n";
    return 0;
}
