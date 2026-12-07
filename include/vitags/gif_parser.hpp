/*
 * VitaGS — PlayStation 2 GIF/GS Packet Parser -> Batched Hardware Vertex Stream
 *
 * Parses raw 128-bit PS2 GIF DMA packets (GIFTag + PACKED / REGLIST / IMAGE / A+D)
 * into flat, GPU-ready triangle batches + a 4 MiB virtual PS2 GS VRAM buffer so
 * PS Vita's `sceGxm` can draw both untextured and textured PS2 primitives directly.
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

/// Real PlayStation 2 GS embedded DRAM is 4 MiB!
constexpr size_t kPs2VramBytes = 4u * 1024u * 1024u;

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

/// GPU-ready vertex emitted by the GIF parser (24 bytes, tight & cache-friendly for sceGxm).
struct VitaGsVertex {
    float x;       // Normalized device X (-1.0 .. +1.0)
    float y;       // Normalized device Y (-1.0 .. +1.0, Y-up for sceGxm)
    float z;       // Normalized depth (0.0 .. 1.0)
    float u;       // Normalized texture U (0.0 .. 1.0)
    float v;       // Normalized texture V (0.0 .. 1.0)
    uint32_t rgba; // Packed ABGR8888 (PS2 RGBAQ -> Vita U8N color)
};

/// Active texture descriptor decoded from `TEX0_1` / `TEX0_2` (including CLUT fields!).
struct GsTextureDesc {
    uint32_t base_bytes = 0;  // TBP0 * 256
    uint32_t stride_px = 64;  // TBW * 64
    uint8_t psm = 0;          // 0x00=PSMCT32, 0x02=PSMCT16, 0x13=PSMT8, 0x14=PSMT4
    uint32_t width = 64;      // 1 << TW
    uint32_t height = 64;     // 1 << TH
    uint32_t cbp_bytes = 0;   // CBP * 256 (CLUT palette base in VRAM)
    uint8_t cpsm = 0;         // CLUT pixel format (0x0=PSMCT32, 0x2=PSMCT16)
    uint8_t csm = 0;          // 0=CSM1 (swizzled 256-color), 1=CSM2 (linear)
    uint8_t csa = 0;          // CLUT entry offset in 16-entry units

    bool operator==(const GsTextureDesc &o) const noexcept {
        return base_bytes == o.base_bytes && stride_px == o.stride_px &&
               psm == o.psm && width == o.width && height == o.height &&
               cbp_bytes == o.cbp_bytes && cpsm == o.cpsm &&
               csm == o.csm && csa == o.csa;
    }
    bool operator!=(const GsTextureDesc &o) const noexcept { return !(*this == o); }
};

/// A contiguous range of emitted vertices sharing the same shader & texture state.
struct VitaGsDrawBatch {
    uint32_t first_vertex = 0;
    uint32_t vertex_count = 0;
    bool textured = false;
    bool alpha_blend = false;
    bool depth_test = false;
    bool depth_write = false;
    GsTextureDesc tex{};
    uint32_t vram_generation = 0;
};

/// Internal GS drawing & transfer context tracked across GIF packets.
struct GsContext {
    GsPrimType prim_type = GsPrimType::Triangle;
    bool textured = false;
    bool alpha_blend = false;
    bool use_uv = false; // PRIM bit 8 (FST): 1 = UV texels, 0 = ST normalized

    // PS2 GS viewport origin offset in 12.4 fixed-point (usually 2048.0, 2048.0).
    float offset_x = 2048.0f;
    float offset_y = 2048.0f;

    // Virtual PS2 framebuffer resolution used to map GS pixel coords -> NDC.
    float fb_width = 640.0f;
    float fb_height = 448.0f;

    // Active texture descriptor (`TEX0_1` / `TEX0_2`).
    GsTextureDesc tex0{};

    // Host->Local VRAM upload state (`BITBLTBUF`, `TRXPOS`, `TRXREG`, `TRXDIR`).
    uint32_t trx_dbp_bytes = 0;
    uint32_t trx_dbw_px = 64;
    uint8_t trx_dpsm = 0;
    uint32_t trx_dsax = 0;
    uint32_t trx_dsay = 0;
    uint32_t trx_rrw = 0;
    uint32_t trx_rrh = 0;
    uint32_t trx_cur_x = 0;
    uint32_t trx_cur_y = 0;
    bool trx_active = false;

    // Active vertex attributes latched before each XYZ2/XYZF2 kick.
    uint32_t cur_rgba = 0x80808080u;
    float cur_u = 0.0f;
    float cur_v = 0.0f;
};

/// Stateful PS2 GIF stream parser that maintains virtual 4 MiB GS VRAM and
/// emits batched hardware triangle lists for `sceGxm`.
class GifParser {
public:
    GifParser();

    /// Resets the emitted triangle & batch buffers for a new frame (keeps GS context & VRAM).
    void begin_frame();

    /// Feeds raw 128-bit-aligned PS2 GIF packet bytes into the parser.
    /// Returns the number of 128-bit qwords consumed.
    size_t submit_packet(const void *data, size_t byte_len);

    /// Read-only access to emitted hardware triangles (3 vertices per triangle).
    const std::vector<VitaGsVertex> &vertices() const noexcept { return vertices_; }

    /// Read-only access to draw batches (separated by textured/untextured & TEX0 state).
    const std::vector<VitaGsDrawBatch> &batches() const noexcept { return batches_; }

    /// Read-only access to the 4 MiB virtual PS2 GS VRAM buffer.
    const std::vector<uint8_t> &vram() const noexcept { return vram_; }

    /// Monotonically incremented whenever `GIFMode::Image` writes new pixels into VRAM.
    uint32_t vram_generation() const noexcept { return vram_generation_; }

    /// Mutable access to GS context (e.g. to set virtual FB resolution 640x448 or 640x512).
    GsContext &context() noexcept { return ctx_; }
    const GsContext &context() const noexcept { return ctx_; }

private:
    void apply_prim(uint16_t prim_val) noexcept;
    void write_gs_reg(uint8_t reg_addr, uint64_t val);
    void handle_packed_reg(uint8_t desc, uint64_t lo, uint64_t hi);
    void handle_reglist_reg(uint8_t desc, uint64_t val);
    void upload_image_qword(const uint8_t *qword16);
    void emit_triangle(const VitaGsVertex &v0, const VitaGsVertex &v1, const VitaGsVertex &v2);
    void kick_vertex(float gs_x, float gs_y, float gs_z, bool drawing_kick);
    VitaGsVertex make_vertex(float gs_x, float gs_y, float gs_z) const noexcept;

    GsContext ctx_{};
    VitaGsVertex vq_[3]{};
    uint32_t vq_count_ = 0;
    std::vector<VitaGsVertex> vertices_;
    std::vector<VitaGsDrawBatch> batches_;
    std::vector<uint8_t> vram_;
    uint32_t vram_generation_ = 0;
};

} // namespace vitags

#endif // VITAGS_GIF_PARSER_HPP
