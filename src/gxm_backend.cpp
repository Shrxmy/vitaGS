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
#include "vitags/texture_decode.hpp"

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
constexpr uint32_t kTexPoolPerFrame = 2u * 1024u * 1024u; // 2 MiB CDRAM per frame
constexpr uint32_t kTexStagingBytes = kTexPoolPerFrame * kDisplayBufferCount; // 4 MiB double-buffered
constexpr uint32_t kMaxFrameTextures = 128u;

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

    // Double-buffered GPU texture staging pool (2 MiB per frame in CDRAM) with
    // per-frame bump allocation so multiple PS2 textures in one scene never overwrite
    // each other before PowerVR's deferred sceGxmEndScene!
    struct FrameTexEntry {
        GsTextureDesc desc{};
        uint32_t vram_gen = 0;
        SceGxmTexture gxm_tex{};
    };
    uint8_t *tex_mem = nullptr;
    SceUID tex_uid = -1;
    uint32_t tex_cursor = 0;
    uint32_t frame_tex_count = 0;
    FrameTexEntry frame_textures[kMaxFrameTextures]{};
    SceGxmTexture active_gxm_tex{};

    // Depth-stencil surface for true 3D PS2 Z-buffering
    void *depth_buf = nullptr;
    SceUID depth_uid = -1;
    SceGxmDepthStencilSurface depth_surface{};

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

    void bind_predecoded_texture(uint32_t predecoded_idx, const GxmBackend::PredecodedTexture &pt) {
        if (!pt.rgba || pt.width == 0u || pt.height == 0u) {
            return;
        }
        // Cache by predecoded_idx so identical textures reused across dozens of draw calls
        // (e.g. 27 cube batches + 85 HUD glyphs) upload ONCE per frame instead of wrapping
        // the 2 MiB CDRAM pool and overwriting earlier draws' texture data haha!
        const uint32_t cache_key = 0x80000000u | predecoded_idx;
        const SceGxmTexture *bound_tex = nullptr;
        for (uint32_t i = 0; i < frame_tex_count; ++i) {
            if (frame_textures[i].vram_gen == cache_key) {
                bound_tex = &frame_textures[i].gxm_tex;
                break;
            }
        }

        if (!bound_tex) {
            const uint32_t w = std::clamp<uint32_t>(pt.width, 8u, kMaxTexDim);
            const uint32_t h = std::clamp<uint32_t>(pt.height, 8u, kMaxTexDim);
            const uint32_t stride_px = (w + 7u) & ~7u;
            const uint32_t bytes = (stride_px * h * 4u + 63u) & ~63u;
            uint8_t *frame_base = tex_mem + static_cast<size_t>(back_idx) * kTexPoolPerFrame;
            if (tex_cursor + bytes > kTexPoolPerFrame) {
                tex_cursor = 0;
            }
            uint8_t *dst = frame_base + tex_cursor;
            tex_cursor += bytes;

            if (stride_px == w) {
                std::memcpy(dst, pt.rgba, static_cast<size_t>(w) * h * 4u);
            } else {
                for (uint32_t y = 0; y < h; ++y) {
                    std::memcpy(dst + static_cast<size_t>(y) * stride_px * 4u,
                                pt.rgba + static_cast<size_t>(y) * w,
                                static_cast<size_t>(w) * 4u);
                }
            }

            SceGxmTexture *slot = nullptr;
            if (frame_tex_count < kMaxFrameTextures) {
                FrameTexEntry &e = frame_textures[frame_tex_count++];
                e.desc = GsTextureDesc{};
                e.vram_gen = cache_key;
                slot = &e.gxm_tex;
            } else {
                slot = &active_gxm_tex;
            }
            sceGxmTextureInitLinear(slot, dst, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, w, h, 0);
            sceGxmTextureSetMinFilter(slot, SCE_GXM_TEXTURE_FILTER_LINEAR);
            sceGxmTextureSetMagFilter(slot, SCE_GXM_TEXTURE_FILTER_LINEAR);
            sceGxmTextureSetUAddrMode(slot, SCE_GXM_TEXTURE_ADDR_CLAMP);
            sceGxmTextureSetVAddrMode(slot, SCE_GXM_TEXTURE_ADDR_CLAMP);
            bound_tex = slot;
        }

        sceGxmSetVertexProgram(context, tex_vp);
        sceGxmSetFragmentProgram(context, tex_fp);
        sceGxmSetFragmentTexture(context, 0, bound_tex);
        if (tex_wvp) {
            void *ubuf = nullptr;
            sceGxmReserveVertexDefaultUniformBuffer(context, &ubuf);
            sceGxmSetUniformDataF(ubuf, tex_wvp, 0, 16, kIdentityWvp);
        }
    }

    void bind_texture_pipeline(const GsTextureDesc &desc, uint32_t vram_gen, const uint8_t *vram, size_t vram_size) {
        const uint32_t w = std::clamp<uint32_t>(desc.width, 8u, kMaxTexDim);
        const uint32_t h = std::clamp<uint32_t>(desc.height, 8u, kMaxTexDim);
        const uint32_t stride_px = (w + 7u) & ~7u;

        // Check if this exact PS2 texture was already decoded into this frame's CDRAM slice.
        const SceGxmTexture *bound_tex = nullptr;
        for (uint32_t i = 0; i < frame_tex_count; ++i) {
            if (frame_textures[i].desc == desc && frame_textures[i].vram_gen == vram_gen) {
                bound_tex = &frame_textures[i].gxm_tex;
                break;
            }
        }

        if (!bound_tex) {
            const uint32_t bytes = (stride_px * h * 4u + 63u) & ~63u;
            uint8_t *frame_base = tex_mem + static_cast<size_t>(back_idx) * kTexPoolPerFrame;
            if (tex_cursor + bytes > kTexPoolPerFrame) {
                // Wrap safely if a scene ever exceeds 2 MiB of unique textures.
                tex_cursor = 0;
            }
            uint8_t *dst = frame_base + tex_cursor;
            tex_cursor += bytes;

            decode_gs_texture_rgba32(desc, vram, vram_size, dst, w, h);
            SceGxmTexture *slot = (frame_tex_count < kMaxFrameTextures)
                                      ? &frame_textures[frame_tex_count].gxm_tex
                                      : &active_gxm_tex;
            sceGxmTextureInitLinear(
                slot,
                dst,
                SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR,
                w,
                h,
                0);
            sceGxmTextureSetMinFilter(slot, SCE_GXM_TEXTURE_FILTER_LINEAR);
            sceGxmTextureSetMagFilter(slot, SCE_GXM_TEXTURE_FILTER_LINEAR);
            sceGxmTextureSetUAddrMode(slot, SCE_GXM_TEXTURE_ADDR_CLAMP);
            sceGxmTextureSetVAddrMode(slot, SCE_GXM_TEXTURE_ADDR_CLAMP);

            if (frame_tex_count < kMaxFrameTextures) {
                frame_textures[frame_tex_count].desc     = desc;
                frame_textures[frame_tex_count].vram_gen = vram_gen;
                ++frame_tex_count;
            }
            bound_tex = slot;
        }

        sceGxmSetVertexProgram(context, tex_vp);
        sceGxmSetFragmentProgram(context, tex_fp);
        sceGxmSetFragmentTexture(context, 0, bound_tex);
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

    // GPU texture staging buffer (4 MiB double-buffered CDRAM)
    impl_->tex_mem = static_cast<uint8_t *>(gpu_alloc(
        SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,
        kTexStagingBytes,
        SCE_GXM_MEMORY_ATTRIB_READ, &impl_->tex_uid));

    // Hardware depth-stencil buffer (S8D24 tiled) for 3D PS2 Z-buffering
    const uint32_t depth_w = (kVitaDisplayWidth + SCE_GXM_TILE_SIZEX - 1u) & ~(SCE_GXM_TILE_SIZEX - 1u);
    const uint32_t depth_h = (kVitaDisplayHeight + SCE_GXM_TILE_SIZEY - 1u) & ~(SCE_GXM_TILE_SIZEY - 1u);
    impl_->depth_buf = gpu_alloc(
        SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,
        depth_w * depth_h * 4u,
        static_cast<SceGxmMemoryAttribFlags>(SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE),
        &impl_->depth_uid);
    sceGxmDepthStencilSurfaceInit(
        &impl_->depth_surface,
        SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
        SCE_GXM_DEPTH_STENCIL_SURFACE_TILED,
        depth_w,
        impl_->depth_buf,
        nullptr);
    sceGxmDepthStencilSurfaceSetForceStoreMode(&impl_->depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED);

    // Double-buffered GPU dynamic vertex + sequential 16-bit index pool
    impl_->vbuf = static_cast<VitaGsVertex *>(gpu_alloc(
        SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
        max_vertices * kDisplayBufferCount * sizeof(VitaGsVertex),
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
    impl_->tex_cursor = 0;
    impl_->frame_tex_count = 0;
    sceGxmBeginScene(
        impl_->context, 0, impl_->render_target, nullptr, nullptr,
        impl_->syncs[impl_->back_idx], &impl_->surfaces[impl_->back_idx], &impl_->depth_surface);
    sceGxmSetFrontDepthFunc(impl_->context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetBackDepthFunc(impl_->context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontDepthWriteEnable(impl_->context, SCE_GXM_DEPTH_WRITE_DISABLED);
    sceGxmSetBackDepthWriteEnable(impl_->context, SCE_GXM_DEPTH_WRITE_DISABLED);
    impl_->bind_color_pipeline();
}

void GxmBackend::draw_batches(const GifParser &parser) {
    if (!impl_) {
        return;
    }
    draw_batch_list(
        parser.vertices().data(),
        parser.vertices().size(),
        parser.batches().data(),
        parser.batches().size(),
        parser.vram().data());
}

void GxmBackend::draw_batch_list(const VitaGsVertex *vertices,
                                 size_t vertex_count,
                                 const VitaGsDrawBatch *batches,
                                 size_t batch_count,
                                 const uint8_t *vram,
                                 const PredecodedTexture *predecoded,
                                 size_t predecoded_count) {
    if (!impl_ || !vertices || !batches) {
        return;
    }
    for (size_t i = 0; i < batch_count; ++i) {
        const auto &batch = batches[i];
        if (batch.vertex_count < 3u || batch.first_vertex + batch.vertex_count > vertex_count) {
            continue;
        }
        const SceGxmDepthFunc dfunc =
            batch.depth_test ? SCE_GXM_DEPTH_FUNC_LESS_EQUAL : SCE_GXM_DEPTH_FUNC_ALWAYS;
        const SceGxmDepthWriteMode dwrite =
            batch.depth_write ? SCE_GXM_DEPTH_WRITE_ENABLED : SCE_GXM_DEPTH_WRITE_DISABLED;
        // PS2 GS has no hardware backface culling (both CW and CCW faces draw), so
        // configure BOTH Front and Back depth state or CCW faces ignore Z-testing!
        sceGxmSetFrontDepthFunc(impl_->context, dfunc);
        sceGxmSetBackDepthFunc(impl_->context, dfunc);
        sceGxmSetFrontDepthWriteEnable(impl_->context, dwrite);
        sceGxmSetBackDepthWriteEnable(impl_->context, dwrite);
        if (batch.textured) {
            if (predecoded && batch.vram_generation < predecoded_count) {
                impl_->bind_predecoded_texture(batch.vram_generation, predecoded[batch.vram_generation]);
            } else if (vram) {
                impl_->bind_texture_pipeline(batch.tex, batch.vram_generation, vram, kPs2VramBytes);
            } else {
                impl_->bind_color_pipeline();
            }
        } else {
            impl_->bind_color_pipeline();
        }
        draw_triangles(vertices + batch.first_vertex, batch.vertex_count);
    }
    sceGxmSetFrontDepthFunc(impl_->context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetBackDepthFunc(impl_->context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontDepthWriteEnable(impl_->context, SCE_GXM_DEPTH_WRITE_DISABLED);
    sceGxmSetBackDepthWriteEnable(impl_->context, SCE_GXM_DEPTH_WRITE_DISABLED);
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

    VitaGsVertex *frame_vbuf = impl_->vbuf + static_cast<size_t>(impl_->back_idx) * impl_->max_vertices;
    VitaGsVertex *dst = frame_vbuf + impl_->vbuf_cursor;
    std::memcpy(dst, vertices, aligned_n * sizeof(VitaGsVertex));
    sceGxmSetVertexStream(impl_->context, 0, dst);
    sceGxmDraw(impl_->context, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, impl_->ibuf, aligned_n);
    impl_->vbuf_cursor += aligned_n;
}

void GxmBackend::clear_screen(uint32_t abgr) {
    if (!impl_) {
        return;
    }
    // PowerVR SGX is a tiled renderer, so a quick fullscreen opaque quad with
    // z = 1.0 and ALWAYS + DEPTH_WRITE_ENABLED wipes BOTH color and S8D24 depth!
    sceGxmSetFrontDepthFunc(impl_->context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetBackDepthFunc(impl_->context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontDepthWriteEnable(impl_->context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetBackDepthWriteEnable(impl_->context, SCE_GXM_DEPTH_WRITE_ENABLED);
    impl_->bind_color_pipeline();
    const VitaGsVertex quad[6] = {
        {-1.0f,  1.0f, 0.999f, 0.0f, 0.0f, abgr},
        { 1.0f,  1.0f, 0.999f, 0.0f, 0.0f, abgr},
        {-1.0f, -1.0f, 0.999f, 0.0f, 0.0f, abgr},
        { 1.0f,  1.0f, 0.999f, 0.0f, 0.0f, abgr},
        { 1.0f, -1.0f, 0.999f, 0.0f, 0.0f, abgr},
        {-1.0f, -1.0f, 0.999f, 0.0f, 0.0f, abgr},
    };
    draw_triangles(quad, 6u);
    sceGxmSetFrontDepthWriteEnable(impl_->context, SCE_GXM_DEPTH_WRITE_DISABLED);
    sceGxmSetBackDepthWriteEnable(impl_->context, SCE_GXM_DEPTH_WRITE_DISABLED);
}

void GxmBackend::draw_rgba_quad(const uint32_t *rgba,
                                uint32_t tex_w,
                                uint32_t tex_h,
                                float src_w,
                                float src_h,
                                float dst_x,
                                float dst_y,
                                float dst_w,
                                float dst_h) {
    if (!impl_ || !rgba || !impl_->tex_mem || tex_w == 0u || tex_h == 0u) {
        return;
    }
    const uint32_t w = std::min<uint32_t>(tex_w, kMaxTexDim);
    const uint32_t h = std::min<uint32_t>(tex_h, kMaxTexDim);
    // PowerVR linear textures want an 8-pixel aligned stride (640 is already a multiple of 64,
    // so this is a single memcpy fast path for standard PS2 framebuffers).
    const uint32_t stride_px = (w + 7u) & ~7u;
    if (stride_px * h * 4u > kTexPoolPerFrame) {
        return;
    }
    uint8_t *dst_tex = impl_->tex_mem + static_cast<size_t>(impl_->back_idx) * kTexPoolPerFrame;

    if (stride_px == tex_w) {
        std::memcpy(dst_tex, rgba, static_cast<size_t>(stride_px) * h * 4u);
    } else {
        for (uint32_t y = 0; y < h; ++y) {
            std::memcpy(dst_tex + static_cast<size_t>(y) * stride_px * 4u,
                        rgba + static_cast<size_t>(y) * tex_w,
                        static_cast<size_t>(w) * 4u);
        }
    }

    // X8U8U8U8_1BGR tells PowerVR's sampler to force alpha = 1.0 in hardware, so
    // PS2 framebuffers with 0x80 or 0x00 alpha never show up dim or invisible haha.
    sceGxmTextureInitLinear(
        &impl_->active_gxm_tex,
        dst_tex,
        SCE_GXM_TEXTURE_FORMAT_X8U8U8U8_1BGR,
        w,
        h,
        0);
    sceGxmTextureSetMagFilter(&impl_->active_gxm_tex, SCE_GXM_TEXTURE_FILTER_LINEAR);
    sceGxmTextureSetMinFilter(&impl_->active_gxm_tex, SCE_GXM_TEXTURE_FILTER_LINEAR);
    sceGxmTextureSetUAddrMode(&impl_->active_gxm_tex, SCE_GXM_TEXTURE_ADDR_CLAMP);
    sceGxmTextureSetVAddrMode(&impl_->active_gxm_tex, SCE_GXM_TEXTURE_ADDR_CLAMP);

    sceGxmSetVertexProgram(impl_->context, impl_->tex_vp);
    sceGxmSetFragmentProgram(impl_->context, impl_->tex_fp);
    void *uniform_buf = nullptr;
    if (impl_->tex_wvp &&
        sceGxmReserveVertexDefaultUniformBuffer(impl_->context, &uniform_buf) == 0) {
        sceGxmSetUniformDataF(uniform_buf, impl_->tex_wvp, 0, 16, kIdentityWvp);
    }
    sceGxmSetFragmentTexture(impl_->context, 0, &impl_->active_gxm_tex);

    const float x0 = (dst_x / static_cast<float>(kVitaDisplayWidth)) * 2.0f - 1.0f;
    const float x1 = ((dst_x + dst_w) / static_cast<float>(kVitaDisplayWidth)) * 2.0f - 1.0f;
    const float y0 = 1.0f - (dst_y / static_cast<float>(kVitaDisplayHeight)) * 2.0f;
    const float y1 = 1.0f - ((dst_y + dst_h) / static_cast<float>(kVitaDisplayHeight)) * 2.0f;
    const float u1 = std::min(1.0f, src_w / static_cast<float>(w));
    const float v1 = std::min(1.0f, src_h / static_cast<float>(h));

    const VitaGsVertex quad[6] = {
        {x0, y0, 0.5f, 0.0f, 0.0f, 0xFFFFFFFFu},
        {x1, y0, 0.5f, u1,   0.0f, 0xFFFFFFFFu},
        {x0, y1, 0.5f, 0.0f, v1,   0xFFFFFFFFu},
        {x1, y0, 0.5f, u1,   0.0f, 0xFFFFFFFFu},
        {x1, y1, 0.5f, u1,   v1,   0xFFFFFFFFu},
        {x0, y1, 0.5f, 0.0f, v1,   0xFFFFFFFFu},
    };
    draw_triangles(quad, 6u);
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
    gpu_free(impl_->depth_uid);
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
void GxmBackend::draw_batch_list(const VitaGsVertex *, size_t, const VitaGsDrawBatch *, size_t, const uint8_t *, const PredecodedTexture *, size_t) {}
void GxmBackend::draw_triangles(const VitaGsVertex *, size_t) {}
void GxmBackend::clear_screen(uint32_t) {}
void GxmBackend::draw_rgba_quad(const uint32_t *, uint32_t, uint32_t, float, float, float, float, float, float) {}
void GxmBackend::end_scene_and_present() {}
} // namespace vitags

#endif
