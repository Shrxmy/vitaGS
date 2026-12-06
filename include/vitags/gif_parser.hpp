/*
 * VitaGS — PlayStation 2 GIF/GS Packet Parser -> Flat Hardware Vertex Stream
 *
 * Parses raw 128-bit PS2 GIF DMA packets (GIFTag + PACKED / REGLIST / A+D)
 * into flat, GPU-ready triangles so PS Vita's `sceGxm` can draw them directly
 * without dragging raylib, SDL2, gl4es, or PVR_PSP2 along for the ride.
 *
 * Reference: Sony PS2 EE User's Manual (GIF/GS chapters) & PCSX2 GS docs.
 * License: MIT
 */

#ifndef VITAGS_GIF_PARSER_HPP
#define VITAGS_GIF_PARSER_HPP

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitags {

/// PS2 GS Primitive types (PRIM bits [2:0]).
enum class GsPrimType : uint8_t {
    Point         = 0,
    Line          = 1,
    LineStrip     = 2,
    Triangle      = 3,
    TriangleStrip = 4,
    TriangleFan   = 5,
    Sprite        = 6, // 2-vertex axis-aligned 2D quad (huge in 2D PS2 games & VNs!)
    Reserved      = 7,
};

/// GIFTag FLG field (bits [59:58]).
enum class GifMode : uint8_t {
    Packed  = 0,
    Reglist = 1,
    Image   = 2,
    Disable = 3,
};

/// Decoded 128-bit PS2 GIFTag.
struct GifTag {
    uint16_t nloop = 0;   // Repeat count (bits 14..0)
    bool eop = false;     // End of packet (bit 15)
    bool pre = false;     // Apply PRIM field automatically (bit 46)
    uint16_t prim = 0;    // 11-bit PRIM register value (bits 57..47)
    GifMode flg = GifMode::Packed;
    uint8_t nreg = 16;    // 0 in hardware means 16 registers — classic Sony quirk haha
    uint64_t regs = 0;    // 16 x 4-bit register descriptors

    static GifTag decode(uint64_t lo, uint64_t hi) noexcept;
    uint8_t reg_descriptor(uint8_t idx) const noexcept;
};

/// GPU-ready vertex emitted by the GIF parser (28 bytes, tight & cache-friendly for sceGxm).
struct VitaGsVertex {
    float x;     // Normalized device X (-1.0 .. +1.0)
    float y;     // Normalized device Y (-1.0 .. +1.0, Y-up for sceGxm)
    float z;     // Normalized depth (0.0 .. 1.0)
    float u;     // Texture U
    float v;     // Texture V
    uint32_t rgba; // Packed ABGR8888 (PS2 RGBAQ -> Vita U8N color)
};

/// Internal GS drawing context tracked across GIF packets.
struct GsContext {
    GsPrimType prim_type = GsPrimType::Triangle;
    bool textured = false;
    bool alpha_blend = false;

    // PS2 GS viewport origin offset in 12.4 fixed-point (usually 2048.0, 2048.0).
    float offset_x = 2048.0f;
    float offset_y = 2048.0f;

    // Virtual PS2 framebuffer resolution used to map GS pixel coords -> NDC.
    float fb_width = 640.0f;
    float fb_height = 448.0f;

    // Active vertex attributes latched before each XYZ2/XYZF2 kick.
    uint32_t cur_rgba = 0x80808080u;
    float cur_u = 0.0f;
    float cur_v = 0.0f;
};

/// Stateful PS2 GIF stream parser that emits flat triangle lists for `sceGxm`.
class GifParser {
public:
    GifParser();

    /// Resets the emitted triangle vertex buffer for a new frame (keeps GS context).
    void begin_frame();

    /// Feeds raw 128-bit-aligned PS2 GIF packet bytes into the parser.
    /// Returns the number of 128-bit qwords consumed.
    size_t submit_packet(const void *data, size_t byte_len);

    /// Read-only access to emitted hardware triangles (3 vertices per triangle).
    const std::vector<VitaGsVertex> &vertices() const noexcept { return vertices_; }

    /// Mutable access to GS context (e.g. to set virtual FB resolution 640x448 or 640x512).
    GsContext &context() noexcept { return ctx_; }
    const GsContext &context() const noexcept { return ctx_; }

private:
    void apply_prim(uint16_t prim_val) noexcept;
    void write_gs_reg(uint8_t reg_addr, uint64_t val);
    void handle_packed_reg(uint8_t desc, uint64_t lo, uint64_t hi);
    void handle_reglist_reg(uint8_t desc, uint64_t val);
    void kick_vertex(float gs_x, float gs_y, float gs_z, bool drawing_kick);
    VitaGsVertex make_vertex(float gs_x, float gs_y, float gs_z) const noexcept;

    GsContext ctx_{};
    VitaGsVertex vq_[3]{}; // 3-entry GS vertex queue (V0, V1, V2)
    uint32_t vq_count_ = 0;
    std::vector<VitaGsVertex> vertices_;
};

} // namespace vitags

#endif // VITAGS_GIF_PARSER_HPP
