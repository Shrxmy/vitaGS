/*
 * VitaGS — Direct PS Vita `sceGxm` Hardware Renderer Header
 *
 * Replaces the 4-layer raylib -> SDL2 -> gl4es -> PVR_PSP2 stack with direct
 * PowerVR SGX543MP4+ `sceGxm` draw calls.
 *
 * License: MIT
 */

#ifndef VITAGS_GXM_BACKEND_HPP
#define VITAGS_GXM_BACKEND_HPP

#include <cstddef>
#include <cstdint>

#include "vitags/gif_parser.hpp"

namespace vitags {

/// Native PS Vita display dimensions (960x544 OLED/LCD).
constexpr uint32_t kVitaDisplayWidth  = 960u;
constexpr uint32_t kVitaDisplayHeight = 544u;
constexpr uint32_t kVitaDisplayStride = 960u;

/// Thin, zero-bloat PS Vita `sceGxm` backend consuming `vitags::VitaGsVertex` streams.
class GxmBackend {
public:
    GxmBackend() = default;
    ~GxmBackend();

    GxmBackend(const GxmBackend &) = delete;
    GxmBackend &operator=(const GxmBackend &) = delete;

    /// Initializes `sceGxm`, double-buffered display targets, shader patcher,
    /// and a ring-buffered GPU vertex pool (`max_vertices` per frame).
    bool init(uint32_t max_vertices = 65536u);

    /// Shuts down `sceGxm` cleanly and frees all GPU memblocks.
    void shutdown();

    /// Begins a new `sceGxm` scene on the back buffer.
    void begin_scene();

    /// Uploads `vertices` into GPU ring memory and issues a hardware `sceGxmDraw`.
    void draw_triangles(const VitaGsVertex *vertices, size_t count);

    /// Ends the scene, queues the display flip, and waits for VSync.
    void end_scene_and_present();

private:
    struct Impl;
    Impl *impl_ = nullptr;
};

} // namespace vitags

#endif // VITAGS_GXM_BACKEND_HPP
