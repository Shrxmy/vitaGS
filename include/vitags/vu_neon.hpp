/*
 * VitaGS — PlayStation 2 VU0/VU1 4-Wide Float SIMD Math (ARMv7 NEON Accelerated)
 *
 * The PS2's Vector Units (VU0/VU1) operate natively on 128-bit 4x float32
 * vectors (vf00..vf31). The PS Vita's ARM Cortex-A9 has 128-bit ARMv7 NEON
 * (`float32x4_t`) — a literal 1:1 hardware match!
 *
 * Compiles to real NEON instructions (`vadd.f32`, `vmul.f32`, `vmla.f32`)
 * on PS Vita (`arm-vita-eabi` with `-mfpu=neon`) and clean scalar C++17 on PC.
 *
 * License: MIT
 */

#ifndef VITAGS_VU_NEON_HPP
#define VITAGS_VU_NEON_HPP

#include <cmath>
#include <cstdint>

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#define VITAGS_USE_NEON 1
#else
#define VITAGS_USE_NEON 0
#endif

namespace vitags {

/// 16-byte aligned PS2 VU vector register (`x, y, z, w`).
struct alignas(16) Vf128 {
    float x, y, z, w;

    static constexpr Vf128 make(float x_, float y_, float z_, float w_) noexcept {
        return Vf128{x_, y_, z_, w_};
    }

    /// PS2 `vf00` is hardwired to `(0, 0, 0, 1)` — handy for homogeneous transforms!
    static constexpr Vf128 vf00() noexcept {
        return Vf128{0.0f, 0.0f, 0.0f, 1.0f};
    }
};

/// 4x4 column-major matrix (PS2 VU `m0..m3` columns).
struct alignas(16) VuMat4 {
    Vf128 col[4];
};

inline Vf128 vu_add(const Vf128 &a, const Vf128 &b) noexcept {
#if VITAGS_USE_NEON
    Vf128 out{};
    vst1q_f32(&out.x, vaddq_f32(vld1q_f32(&a.x), vld1q_f32(&b.x)));
    return out;
#else
    return Vf128{a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w};
#endif
}

inline Vf128 vu_sub(const Vf128 &a, const Vf128 &b) noexcept {
#if VITAGS_USE_NEON
    Vf128 out{};
    vst1q_f32(&out.x, vsubq_f32(vld1q_f32(&a.x), vld1q_f32(&b.x)));
    return out;
#else
    return Vf128{a.x - b.x, a.y - b.y, a.z - b.z, a.w - b.w};
#endif
}

inline Vf128 vu_mul(const Vf128 &a, const Vf128 &b) noexcept {
#if VITAGS_USE_NEON
    Vf128 out{};
    vst1q_f32(&out.x, vmulq_f32(vld1q_f32(&a.x), vld1q_f32(&b.x)));
    return out;
#else
    return Vf128{a.x * b.x, a.y * b.y, a.z * b.z, a.w * b.w};
#endif
}

/// Fused multiply-add (`acc + a * b`), matching PS2 VU `VMADD`.
inline Vf128 vu_madd(const Vf128 &acc, const Vf128 &a, const Vf128 &b) noexcept {
#if VITAGS_USE_NEON
    Vf128 out{};
    vst1q_f32(&out.x, vmlaq_f32(vld1q_f32(&acc.x), vld1q_f32(&a.x), vld1q_f32(&b.x)));
    return out;
#else
    return Vf128{
        acc.x + a.x * b.x,
        acc.y + a.y * b.y,
        acc.z + a.z * b.z,
        acc.w + a.w * b.w,
    };
#endif
}

/// Transforms a 4D vertex by a 4x4 matrix (PS2 VU `VMULAx/VMADDAy/VMADDAz/VMADDw`).
inline Vf128 vu_mat4_mul_vec(const VuMat4 &m, const Vf128 &v) noexcept {
#if VITAGS_USE_NEON
    float32x4_t res = vmulq_n_f32(vld1q_f32(&m.col[0].x), v.x);
    res = vmlaq_n_f32(res, vld1q_f32(&m.col[1].x), v.y);
    res = vmlaq_n_f32(res, vld1q_f32(&m.col[2].x), v.z);
    res = vmlaq_n_f32(res, vld1q_f32(&m.col[3].x), v.w);
    Vf128 out{};
    vst1q_f32(&out.x, res);
    return out;
#else
    return Vf128{
        m.col[0].x * v.x + m.col[1].x * v.y + m.col[2].x * v.z + m.col[3].x * v.w,
        m.col[0].y * v.x + m.col[1].y * v.y + m.col[2].y * v.z + m.col[3].y * v.w,
        m.col[0].z * v.x + m.col[1].z * v.y + m.col[2].z * v.z + m.col[3].z * v.w,
        m.col[0].w * v.x + m.col[1].w * v.y + m.col[2].w * v.z + m.col[3].w * v.w,
    };
#endif
}

} // namespace vitags

#endif // VITAGS_VU_NEON_HPP
