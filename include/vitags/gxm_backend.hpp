/*
 * VitaGS — Direct PS Vita `sceGxm` Hardware Renderer Header
 *
 * Replaces the 4-layer raylib -> SDL2 -> gl4es -> PVR_PSP2 stack with direct
 * PowerVR SGX543MP4+ `sceGxm` draw calls (untextured + hardware textured).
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

/// Thin, zero-bloat PS Vita `sceGxm` backend consuming `vitags::GifParser` batches.
class GxmBackend {
public:
    GxmBackend() = default;
    ~GxmBackend();

    GxmBackend(const GxmBackend &) = delete;
    GxmBackend &operator=(const GxmBackend &) = delete;

    /// Initializes `sceGxm`, double-buffered display targets, shader patcher
    /// (color + texture pipelines), and a ring-buffered GPU vertex + texture pool.
    bool init(uint32_t max_vertices = 65536u);

    /// Shuts down `sceGxm` cleanly and frees all GPU memblocks.
    void shutdown();

    /// Begins a new `sceGxm` scene on the back buffer.
    void begin_scene();

    /// Draws all untextured and hardware-textured batches produced by `parser`.
    void draw_batches(const GifParser &parser);

    /// Pre-decoded RGBA8888 texture snapshot owned by a frame (avoids VRAM overwrite races
    /// when a PS2 game reuses the same `tbp0` VRAM slot for multiple textures in one frame!).
    struct PredecodedTexture {
        uint32_t width = 0;
        uint32_t height = 0;
        const uint32_t *rgba = nullptr;
    };

    /// Draws an explicit vertex + batch list (used by `VitaGSRasterBackend` on the
    /// main thread to rasterize PS2 geometry directly on PowerVR SGX hardware).
    void draw_batch_list(const VitaGsVertex *vertices,
                         size_t vertex_count,
                         const VitaGsDrawBatch *batches,
                         size_t batch_count,
                         const uint8_t *vram,
                         const PredecodedTexture *predecoded = nullptr,
                         size_t predecoded_count = 0);

    /// Direct untextured triangle draw helper.
    void draw_triangles(const VitaGsVertex *vertices, size_t count);

    /// Fills the entire Vita display (960x544) with a solid ABGR8888 color via GPU quad
    /// (needed because PowerVR SGX TBDR tiles aren't cleared by CPU memset).
    void clear_screen(uint32_t abgr);

    /// Uploads a linear RGBA8888 framebuffer (`tex_w` x `tex_h`) into the GPU texture
    /// staging pool and draws the sub-rect `[0, 0, src_w, src_h]` into screen pixels
    /// `[dst_x, dst_y, dst_w, dst_h]` using hardware `SCE_GXM_TEXTURE_FORMAT_X8U8U8U8_1BGR`.
    void draw_rgba_quad(const uint32_t *rgba,
                        uint32_t tex_w,
                        uint32_t tex_h,
                        float src_w,
                        float src_h,
                        float dst_x,
                        float dst_y,
                        float dst_w,
                        float dst_h);

    /// Ends the scene, queues the display flip, and waits for VSync.
    void end_scene_and_present();

private:
    struct Impl;
    Impl *impl_ = nullptr;
};

} // namespace vitags

#endif // VITAGS_GXM_BACKEND_HPP
