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

static inline float32x4_t vfmaq_n_f32(float32x4_t a, float32x4_t b, float32_t c) {
    return vmlaq_n_f32(a, b, c);
}

static inline int32x4_t vcvtaq_s32_f32(float32x4_t v) {
    const float32x4_t half = vdupq_n_f32(0.5f);
    const float32x4_t zero = vdupq_n_f32(0.0f);
    const uint32x4_t neg = vcltq_f32(v, zero);
    const float32x4_t bias = vbslq_f32(neg, vdupq_n_f32(-0.5f), half);
    return vcvtq_s32_f32(vaddq_f32(v, bias));
}
#endif

#endif // VITAGS_ARM32_NEON_COMPAT_H
