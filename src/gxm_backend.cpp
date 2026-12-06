/*
 * VitaGS — Direct PS Vita `sceGxm` Hardware Renderer Implementation
 *
 * Supports both untextured PS2 GS geometry (`color_v/f`) and hardware-textured
 * PS2 GS primitives (`texture_v/f` + `SceGxmTexture` cached from virtual VRAM).
 *
 * Credit: Uses VitaSDK `sceGxm` patterns and MIT-licensed precompiled shaders
 * from Sergi Granell's `xerpi/libvita2d`.
 * License: MIT
 */

#include "vitags/gxm_backend.hpp"

#if defined(__vita__)

#include <psp2/display.h>
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include <algorithm>
#include <cstddef>
#include <cstring>

extern const SceGxmProgram color_v_gxp_start;
extern const SceGxmProgram color_f_gxp_start;
extern const SceGxmProgram texture_v_gxp_start;
extern const SceGxmProgram texture_f_gxp_start;

namespace vitags {

namespace {

constexpr uint32_t kDisplayBufferCount = 2u;
constexpr uint32_t kDisplayMaxPendingSwaps = 1u;
constexpr uint32_t kMaxTexDim = 1024u;
constexpr uint32_t kTexStagingBytes = kMaxTexDim * kMaxTexDim * 4u; // 4 MiB GPU texture pool

struct DisplayCallbackData {
    void *address;
};

void display_queue_callback(const void *callback_data) {
    const auto *cb = static_cast<const DisplayCallbackData *>(callback_data);
    SceDisplayFrameBuf fb{};
    fb.size        = sizeof(SceDisplayFrameBuf);
    fb.base        = cb->address;
    fb.pitch       = kVitaDisplayStride;
    fb.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;
    fb.width       = kVitaDisplayWidth;
    fb.height      = kVitaDisplayHeight;
    sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
    sceDisplayWaitVblankStart();
}

void *gpu_alloc(SceKernelMemBlockType type, uint32_t size, SceGxmMemoryAttribFlags attribs, SceUID *out_uid) {
    const uint32_t aligned = (type == SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW)
                                 ? ((size + 0x3FFFFu) & ~0x3FFFFu)
                                 : ((size + 0xFFFu) & ~0xFFFu);
    SceUID uid = sceKernelAllocMemBlock("vitags_gpu", type, static_cast<int>(aligned), nullptr);
    if (uid < 0) {
        return nullptr;
    }
    void *mem = nullptr;
    if (sceKernelGetMemBlockBase(uid, &mem) < 0) {
        sceKernelFreeMemBlock(uid);
        return nullptr;
    }
    if (sceGxmMapMemory(mem, aligned, attribs) < 0) {
        sceKernelFreeMemBlock(uid);
        return nullptr;
    }
    *out_uid = uid;
    return mem;
}

void gpu_free(SceUID uid) {
    if (uid < 0) {
        return;
    }
    void *mem = nullptr;
    if (sceKernelGetMemBlockBase(uid, &mem) >= 0 && mem) {
        sceGxmUnmapMemory(mem);
    }
    sceKernelFreeMemBlock(uid);
}

void *patcher_host_alloc(void * /*user_data*/, uint32_t size) {
    return ::operator new(size);
}

void patcher_host_free(void * /*user_data*/, void *mem) {
    ::operator delete(mem);
}

static constexpr float kIdentityWvp[16] = {
    1.0f, 0.0f, 0.0f, 0.0f,
    0.0f, 1.0f, 0.0f, 0.0f,
    0.0f, 0.0f, 1.0f, 0.0f,
    0.0f, 0.0f, 0.0f, 1.0f,
};

} // namespace

struct GxmBackend::Impl {
    SceGxmContext *context = nullptr;
    SceGxmRenderTarget *render_target = nullptr;
    SceGxmShaderPatcher *patcher = nullptr;

    // Untextured color pipeline
    SceGxmShaderPatcherId color_v_id = nullptr;
    SceGxmShaderPatcherId color_f_id = nullptr;
    SceGxmVertexProgram *color_vp = nullptr;
    SceGxmFragmentProgram *color_fp = nullptr;
    const SceGxmProgramParameter *color_wvp = nullptr;

    // Hardware-textured pipeline
    SceGxmShaderPatcherId tex_v_id = nullptr;
    SceGxmShaderPatcherId tex_f_id = nullptr;
    SceGxmVertexProgram *tex_vp = nullptr;
    SceGxmFragmentProgram *tex_fp = nullptr;
    const SceGxmProgramParameter *tex_wvp = nullptr;

    // GPU texture cache (single 4 MiB linear staging block for Phase 2)
    uint8_t *tex_mem = nullptr;
    SceUID tex_uid = -1;
    SceGxmTexture active_gxm_tex{};
    GsTextureDesc cached_tex_desc{};
    uint32_t cached_vram_gen = 0xFFFFFFFFu;
    bool has_cached_tex = false;

    void *vdm_ring = nullptr;
    void *vertex_ring = nullptr;
    void *fragment_ring = nullptr;
    void *fragment_usse = nullptr;
    SceUID vdm_uid = -1;
    SceUID vertex_uid = -1;
    SceUID fragment_uid = -1;
    SceUID fragment_usse_uid = -1;
    void *host_mem = nullptr;

    void *patcher_buf = nullptr;
    void *patcher_v_usse = nullptr;
    void *patcher_f_usse = nullptr;
    SceUID patcher_buf_uid = -1;
    SceUID patcher_v_uid = -1;
    SceUID patcher_f_uid = -1;

    void *display_bufs[kDisplayBufferCount]{};
    SceUID display_uids[kDisplayBufferCount]{-1, -1};
    SceGxmColorSurface surfaces[kDisplayBufferCount]{};
    SceGxmSyncObject *syncs[kDisplayBufferCount]{};
    uint32_t back_idx = 0;
    uint32_t front_idx = 0;

    VitaGsVertex *vbuf = nullptr;
    uint16_t *ibuf = nullptr;
    SceUID vbuf_uid = -1;
    SceUID ibuf_uid = -1;
    uint32_t max_vertices = 0;
    uint32_t vbuf_cursor = 0;

    void bind_color_pipeline() {
        sceGxmSetVertexProgram(context, color_vp);
        sceGxmSetFragmentProgram(context, color_fp);
        if (color_wvp) {
            void *ubuf = nullptr;
            sceGxmReserveVertexDefaultUniformBuffer(context, &ubuf);
            sceGxmSetUniformDataF(ubuf, color_wvp, 0, 16, kIdentityWvp);
        }
    }

    void bind_texture_pipeline(const GsTextureDesc &desc, uint32_t vram_gen, const std::vector<uint8_t> &vram) {
        const uint32_t w = std::clamp<uint32_t>(desc.width, 8u, kMaxTexDim);
        const uint32_t h = std::clamp<uint32_t>(desc.height, 8u, kMaxTexDim);

        if (!has_cached_tex || cached_tex_desc != desc || cached_vram_gen != vram_gen) {
            // Copy linear RGBA32 rows from virtual PS2 VRAM into GPU texture memory.
            const uint32_t stride_px = std::max<uint32_t>(desc.stride_px, w);
            for (uint32_t row = 0; row < h; ++row) {
                const size_t src_off = static_cast<size_t>(desc.base_bytes) +
                                       static_cast<size_t>(row) * stride_px * 4u;
                const size_t dst_off = static_cast<size_t>(row) * w * 4u;
                if (src_off + w * 4u <= vram.size() && dst_off + w * 4u <= kTexStagingBytes) {
                    std::memcpy(tex_mem + dst_off, vram.data() + src_off, w * 4u);
                }
            }
            sceGxmTextureInitLinear(
                &active_gxm_tex,
                tex_mem,
                SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR,
                w,
                h,
                0);
            sceGxmTextureSetMinFilter(&active_gxm_tex, SCE_GXM_TEXTURE_FILTER_LINEAR);
            sceGxmTextureSetMagFilter(&active_gxm_tex, SCE_GXM_TEXTURE_FILTER_LINEAR);
            sceGxmTextureSetUAddrMode(&active_gxm_tex, SCE_GXM_TEXTURE_ADDR_CLAMP);
            sceGxmTextureSetVAddrMode(&active_gxm_tex, SCE_GXM_TEXTURE_ADDR_CLAMP);

            cached_tex_desc = desc;
            cached_vram_gen = vram_gen;
            has_cached_tex  = true;
        }

        sceGxmSetVertexProgram(context, tex_vp);
        sceGxmSetFragmentProgram(context, tex_fp);
        sceGxmSetFragmentTexture(context, 0, &active_gxm_tex);
        if (tex_wvp) {
            void *ubuf = nullptr;
            sceGxmReserveVertexDefaultUniformBuffer(context, &ubuf);
            sceGxmSetUniformDataF(ubuf, tex_wvp, 0, 16, kIdentityWvp);
        }
    }
};

GxmBackend::~GxmBackend() {
    shutdown();
}

bool GxmBackend::init(uint32_t max_vertices) {
    if (impl_) {
        return true;
    }
    impl_ = new Impl();
    impl_->max_vertices = max_vertices;

    SceGxmInitializeParams init_params{};
    init_params.flags                        = 0;
    init_params.displayQueueMaxPendingCount  = kDisplayMaxPendingSwaps;
    init_params.displayQueueCallback         = display_queue_callback;
    init_params.displayQueueCallbackDataSize = sizeof(DisplayCallbackData);
    init_params.parameterBufferSize          = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
    if (sceGxmInitialize(&init_params) < 0) {
        shutdown();
        return false;
    }

    impl_->host_mem = ::operator new(SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE);
    impl_->vdm_ring = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE,
                                SCE_GXM_MEMORY_ATTRIB_READ, &impl_->vdm_uid);
    impl_->vertex_ring = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                   SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE,
                                   SCE_GXM_MEMORY_ATTRIB_READ, &impl_->vertex_uid);
    impl_->fragment_ring = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                     SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE,
                                     SCE_GXM_MEMORY_ATTRIB_READ, &impl_->fragment_uid);

    const uint32_t usse_size = SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE;
    impl_->fragment_usse_uid = sceKernelAllocMemBlock("vitags_fusse",
        SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, static_cast<int>(usse_size), nullptr);
    uint32_t fragment_usse_offset = 0;
    sceKernelGetMemBlockBase(impl_->fragment_usse_uid, &impl_->fragment_usse);
    sceGxmMapFragmentUsseMemory(impl_->fragment_usse, usse_size, &fragment_usse_offset);

    SceGxmContextParams ctx_params{};
    ctx_params.hostMem                       = impl_->host_mem;
    ctx_params.hostMemSize                   = SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE;
    ctx_params.vdmRingBufferMem              = impl_->vdm_ring;
    ctx_params.vdmRingBufferMemSize          = SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE;
    ctx_params.vertexRingBufferMem           = impl_->vertex_ring;
    ctx_params.vertexRingBufferMemSize       = SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE;
    ctx_params.fragmentRingBufferMem         = impl_->fragment_ring;
    ctx_params.fragmentRingBufferMemSize     = SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE;
    ctx_params.fragmentUsseRingBufferMem     = impl_->fragment_usse;
    ctx_params.fragmentUsseRingBufferMemSize = usse_size;
    ctx_params.fragmentUsseRingBufferOffset  = fragment_usse_offset;
    if (sceGxmCreateContext(&ctx_params, &impl_->context) < 0) {
        shutdown();
        return false;
    }

    SceGxmRenderTargetParams rt_params{};
    rt_params.width           = kVitaDisplayWidth;
    rt_params.height          = kVitaDisplayHeight;
    rt_params.scenesPerFrame  = 1;
    rt_params.multisampleMode = SCE_GXM_MULTISAMPLE_NONE;
    rt_params.driverMemBlock  = -1;
    if (sceGxmCreateRenderTarget(&rt_params, &impl_->render_target) < 0) {
        shutdown();
        return false;
    }

    const uint32_t fb_bytes = kVitaDisplayStride * kVitaDisplayHeight * 4u;
    for (uint32_t i = 0; i < kDisplayBufferCount; ++i) {
        impl_->display_bufs[i] = gpu_alloc(
            SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,
            fb_bytes,
            static_cast<SceGxmMemoryAttribFlags>(SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE),
            &impl_->display_uids[i]);
        std::memset(impl_->display_bufs[i], 0, fb_bytes);
        sceGxmColorSurfaceInit(
            &impl_->surfaces[i],
            SCE_GXM_COLOR_FORMAT_A8B8G8R8,
            SCE_GXM_COLOR_SURFACE_LINEAR,
            SCE_GXM_COLOR_SURFACE_SCALE_NONE,
            SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
            kVitaDisplayWidth,
            kVitaDisplayHeight,
            kVitaDisplayStride,
            impl_->display_bufs[i]);
        sceGxmSyncObjectCreate(&impl_->syncs[i]);
    }

    // Shader patcher
    const uint32_t pbuf_size = 64u * 1024u;
    const uint32_t pusse_size = 64u * 1024u;
    impl_->patcher_buf = gpu_alloc(
        SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
        pbuf_size,
        static_cast<SceGxmMemoryAttribFlags>(SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE),
        &impl_->patcher_buf_uid);

    uint32_t pv_off = 0;
    uint32_t pf_off = 0;
    impl_->patcher_v_uid = sceKernelAllocMemBlock("vitags_pv", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, static_cast<int>(pusse_size), nullptr);
    sceKernelGetMemBlockBase(impl_->patcher_v_uid, &impl_->patcher_v_usse);
    sceGxmMapVertexUsseMemory(impl_->patcher_v_usse, pusse_size, &pv_off);

    impl_->patcher_f_uid = sceKernelAllocMemBlock("vitags_pf", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, static_cast<int>(pusse_size), nullptr);
    sceKernelGetMemBlockBase(impl_->patcher_f_uid, &impl_->patcher_f_usse);
    sceGxmMapFragmentUsseMemory(impl_->patcher_f_usse, pusse_size, &pf_off);

    SceGxmShaderPatcherParams pp{};
    pp.hostAllocCallback   = patcher_host_alloc;
    pp.hostFreeCallback    = patcher_host_free;
    pp.bufferMem           = impl_->patcher_buf;
    pp.bufferMemSize       = pbuf_size;
    pp.vertexUsseMem       = impl_->patcher_v_usse;
    pp.vertexUsseMemSize   = pusse_size;
    pp.vertexUsseOffset    = pv_off;
    pp.fragmentUsseMem     = impl_->patcher_f_usse;
    pp.fragmentUsseMemSize = pusse_size;
    pp.fragmentUsseOffset  = pf_off;
    sceGxmShaderPatcherCreate(&pp, &impl_->patcher);

    // 1) Color shader pipeline
    sceGxmShaderPatcherRegisterProgram(impl_->patcher, &color_v_gxp_start, &impl_->color_v_id);
    sceGxmShaderPatcherRegisterProgram(impl_->patcher, &color_f_gxp_start, &impl_->color_f_id);

    const SceGxmProgramParameter *cp_pos = sceGxmProgramFindParameterByName(&color_v_gxp_start, "aPosition");
    const SceGxmProgramParameter *cp_col = sceGxmProgramFindParameterByName(&color_v_gxp_start, "aColor");
    impl_->color_wvp                     = sceGxmProgramFindParameterByName(&color_v_gxp_start, "wvp");

    SceGxmVertexAttribute c_attrs[2]{};
    c_attrs[0].streamIndex    = 0;
    c_attrs[0].offset         = offsetof(VitaGsVertex, x);
    c_attrs[0].format         = SCE_GXM_ATTRIBUTE_FORMAT_F32;
    c_attrs[0].componentCount = 3;
    c_attrs[0].regIndex       = sceGxmProgramParameterGetResourceIndex(cp_pos);

    c_attrs[1].streamIndex    = 0;
    c_attrs[1].offset         = offsetof(VitaGsVertex, rgba);
    c_attrs[1].format         = SCE_GXM_ATTRIBUTE_FORMAT_U8N;
    c_attrs[1].componentCount = 4;
    c_attrs[1].regIndex       = sceGxmProgramParameterGetResourceIndex(cp_col);

    SceGxmVertexStream stream{};
    stream.stride      = sizeof(VitaGsVertex);
    stream.indexSource = SCE_GXM_INDEX_SOURCE_INDEX_16BIT;

    sceGxmShaderPatcherCreateVertexProgram(
        impl_->patcher, impl_->color_v_id, c_attrs, 2, &stream, 1, &impl_->color_vp);
    sceGxmShaderPatcherCreateFragmentProgram(
        impl_->patcher, impl_->color_f_id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
        SCE_GXM_MULTISAMPLE_NONE, nullptr, &color_v_gxp_start, &impl_->color_fp);

    // 2) Textured shader pipeline (with standard alpha blending for PS2 sprites/UI!)
    sceGxmShaderPatcherRegisterProgram(impl_->patcher, &texture_v_gxp_start, &impl_->tex_v_id);
    sceGxmShaderPatcherRegisterProgram(impl_->patcher, &texture_f_gxp_start, &impl_->tex_f_id);

    const SceGxmProgramParameter *tp_pos = sceGxmProgramFindParameterByName(&texture_v_gxp_start, "aPosition");
    const SceGxmProgramParameter *tp_uv  = sceGxmProgramFindParameterByName(&texture_v_gxp_start, "aTexcoord");
    impl_->tex_wvp                       = sceGxmProgramFindParameterByName(&texture_v_gxp_start, "wvp");

    SceGxmVertexAttribute t_attrs[2]{};
    t_attrs[0].streamIndex    = 0;
    t_attrs[0].offset         = offsetof(VitaGsVertex, x);
    t_attrs[0].format         = SCE_GXM_ATTRIBUTE_FORMAT_F32;
    t_attrs[0].componentCount = 3;
    t_attrs[0].regIndex       = sceGxmProgramParameterGetResourceIndex(tp_pos);

    t_attrs[1].streamIndex    = 0;
    t_attrs[1].offset         = offsetof(VitaGsVertex, u);
    t_attrs[1].format         = SCE_GXM_ATTRIBUTE_FORMAT_F32;
    t_attrs[1].componentCount = 2;
    t_attrs[1].regIndex       = sceGxmProgramParameterGetResourceIndex(tp_uv);

    SceGxmBlendInfo blend{};
    blend.colorMask = SCE_GXM_COLOR_MASK_ALL;
    blend.colorFunc = SCE_GXM_BLEND_FUNC_ADD;
    blend.alphaFunc = SCE_GXM_BLEND_FUNC_ADD;
    blend.colorSrc  = SCE_GXM_BLEND_FACTOR_SRC_ALPHA;
    blend.colorDst  = SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend.alphaSrc  = SCE_GXM_BLEND_FACTOR_ONE;
    blend.alphaDst  = SCE_GXM_BLEND_FACTOR_ZERO;

    sceGxmShaderPatcherCreateVertexProgram(
        impl_->patcher, impl_->tex_v_id, t_attrs, 2, &stream, 1, &impl_->tex_vp);
    sceGxmShaderPatcherCreateFragmentProgram(
        impl_->patcher, impl_->tex_f_id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
        SCE_GXM_MULTISAMPLE_NONE, &blend, &texture_v_gxp_start, &impl_->tex_fp);

    // GPU texture staging buffer (4 MiB CDRAM)
    impl_->tex_mem = static_cast<uint8_t *>(gpu_alloc(
        SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,
        kTexStagingBytes,
        SCE_GXM_MEMORY_ATTRIB_READ, &impl_->tex_uid));

    // GPU dynamic vertex + sequential 16-bit index pool
    impl_->vbuf = static_cast<VitaGsVertex *>(gpu_alloc(
        SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
        max_vertices * sizeof(VitaGsVertex),
        SCE_GXM_MEMORY_ATTRIB_READ, &impl_->vbuf_uid));
    impl_->ibuf = static_cast<uint16_t *>(gpu_alloc(
        SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
        max_vertices * sizeof(uint16_t),
        SCE_GXM_MEMORY_ATTRIB_READ, &impl_->ibuf_uid));
    for (uint32_t i = 0; i < max_vertices; ++i) {
        impl_->ibuf[i] = static_cast<uint16_t>(i & 0xFFFFu);
    }

    return true;
}

void GxmBackend::begin_scene() {
    if (!impl_) {
        return;
    }
    impl_->vbuf_cursor = 0;
    sceGxmBeginScene(
        impl_->context, 0, impl_->render_target, nullptr, nullptr,
        impl_->syncs[impl_->back_idx], &impl_->surfaces[impl_->back_idx], nullptr);
    impl_->bind_color_pipeline();
}

void GxmBackend::draw_batches(const GifParser &parser) {
    if (!impl_) {
        return;
    }
    const auto &verts = parser.vertices();
    for (const auto &batch : parser.batches()) {
        if (batch.vertex_count < 3u || batch.first_vertex + batch.vertex_count > verts.size()) {
            continue;
        }
        if (batch.textured) {
            impl_->bind_texture_pipeline(batch.tex, batch.vram_generation, parser.vram());
        } else {
            impl_->bind_color_pipeline();
        }
        draw_triangles(verts.data() + batch.first_vertex, batch.vertex_count);
    }
}

void GxmBackend::draw_triangles(const VitaGsVertex *vertices, size_t count) {
    if (!impl_ || !vertices || count < 3u) {
        return;
    }
    const uint32_t room = impl_->max_vertices - impl_->vbuf_cursor;
    const uint32_t n = static_cast<uint32_t>(count < room ? count : room);
    const uint32_t aligned_n = n - (n % 3u);
    if (aligned_n < 3u) {
        return;
    }

    VitaGsVertex *dst = impl_->vbuf + impl_->vbuf_cursor;
    std::memcpy(dst, vertices, aligned_n * sizeof(VitaGsVertex));
    sceGxmSetVertexStream(impl_->context, 0, dst);
    sceGxmDraw(impl_->context, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, impl_->ibuf, aligned_n);
    impl_->vbuf_cursor += aligned_n;
}

void GxmBackend::end_scene_and_present() {
    if (!impl_) {
        return;
    }
    sceGxmEndScene(impl_->context, nullptr, nullptr);
    sceGxmPadHeartbeat(&impl_->surfaces[impl_->back_idx], impl_->syncs[impl_->back_idx]);

    DisplayCallbackData cb{impl_->display_bufs[impl_->back_idx]};
    sceGxmDisplayQueueAddEntry(impl_->syncs[impl_->front_idx], impl_->syncs[impl_->back_idx], &cb);
    impl_->front_idx = impl_->back_idx;
    impl_->back_idx  = (impl_->back_idx + 1u) % kDisplayBufferCount;
}

void GxmBackend::shutdown() {
    if (!impl_) {
        return;
    }
    if (impl_->context) {
        sceGxmFinish(impl_->context);
        sceGxmDisplayQueueFinish();
    }
    gpu_free(impl_->tex_uid);
    gpu_free(impl_->vbuf_uid);
    gpu_free(impl_->ibuf_uid);
    for (uint32_t i = 0; i < kDisplayBufferCount; ++i) {
        if (impl_->syncs[i]) {
            sceGxmSyncObjectDestroy(impl_->syncs[i]);
        }
        gpu_free(impl_->display_uids[i]);
    }
    if (impl_->render_target) {
        sceGxmDestroyRenderTarget(impl_->render_target);
    }
    if (impl_->context) {
        sceGxmDestroyContext(impl_->context);
    }
    gpu_free(impl_->vdm_uid);
    gpu_free(impl_->vertex_uid);
    gpu_free(impl_->fragment_uid);
    ::operator delete(impl_->host_mem);
    sceGxmTerminate();
    delete impl_;
    impl_ = nullptr;
}

} // namespace vitags

#else

namespace vitags {
struct GxmBackend::Impl {};
GxmBackend::~GxmBackend() = default;
bool GxmBackend::init(uint32_t) { return false; }
void GxmBackend::shutdown() {}
void GxmBackend::begin_scene() {}
void GxmBackend::draw_batches(const GifParser &) {}
void GxmBackend::draw_triangles(const VitaGsVertex *, size_t) {}
void GxmBackend::end_scene_and_present() {}
} // namespace vitags

#endif
