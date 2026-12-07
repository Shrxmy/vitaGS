/*
 * VitaGS — ARMv7-A (PS Vita Cortex-A9) NEON Compat Shims for AArch64 Intrinsics
 *
 * PS Vita's Cortex-A9 supports ARMv7 NEON (`vmlaq_n_f32`, `vcvtq_s32_f32`) but
 * not ARMv8-only FMA (`vfmaq_n_f32`) or round-to-nearest-ties-away (`vcvtaq_s32_f32`).
 * Providing these tiny inline shims lets upstream `ps2xRuntime/gs_cpu_backend.cpp`
 * compile untouched on VitaSDK!
 */

#ifndef VITAGS_ARM32_NEON_COMPAT_H
#define VITAGS_ARM32_NEON_COMPAT_H

#if defined(__ARM_NEON) && !defined(__aarch64__)
#include <arm_neon.h>

#if !defined(__ARM_FEATURE_FMA)
static inline float32x4_t vfmaq_n_f32(float32x4_t a, float32x4_t b, float32_t c) {
    return vmlaq_n_f32(a, b, c);
}
#endif

static inline int32x4_t vcvtaq_s32_f32(float32x4_t v) {
    // Exact ties-away-from-zero rounding without the `0.49999997f + 0.5f == 1.0f`
    // or `|v| >= 2^23` float-addition edge cases.
    const int32x4_t trunc_i = vcvtq_s32_f32(v);
    const float32x4_t trunc_f = vcvtq_f32_s32(trunc_i);
    const float32x4_t frac = vsubq_f32(v, trunc_f);
    const float32x4_t abs_v = vabsq_f32(v);
    const uint32x4_t in_range = vcltq_f32(abs_v, vdupq_n_f32(8388608.0f));
    const uint32x4_t round_up = vandq_u32(in_range, vcgeq_f32(vabsq_f32(frac), vdupq_n_f32(0.5f)));
    const int32x4_t step = vbslq_s32(vcltq_f32(v, vdupq_n_f32(0.0f)), vdupq_n_s32(-1), vdupq_n_s32(1));
    return vaddq_s32(trunc_i, vbslq_s32(round_up, step, vdupq_n_s32(0)));
}
#endif

#endif // VITAGS_ARM32_NEON_COMPAT_H
