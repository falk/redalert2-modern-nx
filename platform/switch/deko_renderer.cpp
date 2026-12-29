// SPDX-License-Identifier: GPL-3.0-or-later
// Native deko3d 2D framebuffer presenter for Red Alert 2 on Nintendo Switch.
#include "deko_renderer.hpp"
#include "present_vsh_dksh.h"
#include "present_fsh_dksh.h"

#include <deko3d.hpp>
#include <switch.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace ra2switch {

namespace {
constexpr uint32_t kNumFramebuffers = 3;
constexpr uint32_t kCmdBufSize      = 64 * 1024;
constexpr uint32_t kCodeMemSize     = 128 * 1024;
constexpr uint32_t kDescMemSize     = 16 * 1024;
constexpr uint32_t kUboSlotSize     = 256;
constexpr uint32_t kStagingSlotSize = 1920 * 1080 * 4; // 8.3 MiB per slot (covers 1080p32)

struct PresentUBO {
    float uv_rect[4];
    float ndc_rect[4];
    float cursor_info[4];
    float filter_info[4];
    float hud_info[4];
    float ui_info[4];
    MapView map;
    float radar_src[4];
    float radar_dst[4];
};
static_assert(sizeof(PresentUBO) <= kUboSlotSize);

inline uint32_t align_up(uint32_t v, uint32_t a) { return (v + a - 1u) & ~(a - 1u); }
}  // namespace

struct DekoRenderer::Impl {
    dk::UniqueDevice device;
    dk::UniqueQueue queue;
    dk::UniqueMemBlock code_mem;
    dk::UniqueMemBlock desc_mem;
    dk::UniqueMemBlock ubo_mem;
    dk::UniqueMemBlock cmd_mem[kNumFramebuffers];
    dk::UniqueCmdBuf cmdbuf[kNumFramebuffers];
    DkFence fences[kNumFramebuffers] = {};

    dk::Shader vsh;
    dk::Shader fsh;

    // Swapchain
    dk::UniqueMemBlock fb_mem;
    dk::Image fb_images[kNumFramebuffers];
    dk::UniqueSwapchain swapchain;

    // Game texture + double-buffered staging
    dk::UniqueMemBlock staging_mem;
    dk::UniqueMemBlock tex_mem;
    dk::Image game_tex;
    dk::UniqueMemBlock hud_mem;
    dk::Image hud_tex;
    dk::UniqueMemBlock cursor_mem;
    dk::Image cursor_tex;
    uint32_t cursor_serial = 0; // the picture last uploaded
    int hud_rows = 0;           // of the HUD texture, as last drawn
    bool has_game_tex = false;
    std::vector<uint8_t> menu_pixels;

    uint32_t frame_slot = 0;
    bool initialized = false;
};

DekoRenderer::~DekoRenderer() { shutdown(); }

bool DekoRenderer::init()
{
    if (impl_ && impl_->initialized) return true;
    impl_ = new Impl();

    // Create deko3d device with UpperLeft origin (matches DirectDraw top-to-bottom layout!)
    impl_->device = dk::DeviceMaker{}
        .setFlags(DkDeviceFlags_OriginUpperLeft | DkDeviceFlags_DepthZeroToOne)
        .create();
    if (!impl_->device) {
        fprintf(stderr, "deko3d: failed to create device\n");
        return false;
    }

    impl_->queue = dk::QueueMaker{impl_->device}
        .setFlags(DkQueueFlags_Graphics)
        .create();
    if (!impl_->queue) {
        fprintf(stderr, "deko3d: failed to create queue\n");
        return false;
    }

    // Code memory for vertex + fragment shaders
    impl_->code_mem = dk::MemBlockMaker{impl_->device, kCodeMemSize}
        .setFlags(DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached | DkMemBlockFlags_Code)
        .create();
    uint8_t *code_cpu = (uint8_t *)impl_->code_mem.getCpuAddr();
    uint32_t vsh_off = 0;
    memcpy(code_cpu + vsh_off, present_vsh_dksh, present_vsh_dksh_size);
    uint32_t fsh_off = align_up((uint32_t)present_vsh_dksh_size, DK_SHADER_CODE_ALIGNMENT);
    memcpy(code_cpu + fsh_off, present_fsh_dksh, present_fsh_dksh_size);

    dk::ShaderMaker{impl_->code_mem, vsh_off}.initialize(impl_->vsh);
    dk::ShaderMaker{impl_->code_mem, fsh_off}.initialize(impl_->fsh);

    // Descriptor memory: slot 0 = image descriptor, slot 1 = sampler descriptor
    impl_->desc_mem = dk::MemBlockMaker{impl_->device, kDescMemSize}
        .setFlags(DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached)
        .create();

    // Uniform buffer memory (double buffered)
    impl_->ubo_mem = dk::MemBlockMaker{impl_->device, align_up(kUboSlotSize * kNumFramebuffers, DK_MEMBLOCK_ALIGNMENT)}
        .setFlags(DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached)
        .create();

    // Command buffers (double buffered)
    for (uint32_t i = 0; i < kNumFramebuffers; ++i) {
        impl_->cmd_mem[i] = dk::MemBlockMaker{impl_->device, kCmdBufSize}
            .setFlags(DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached)
            .create();
        impl_->cmdbuf[i] = dk::CmdBufMaker{impl_->device}.create();
        impl_->cmdbuf[i].addMemory(impl_->cmd_mem[i], 0, kCmdBufSize);
    }

    // Double-buffered CPU->GPU staging buffer for RA2 frame uploads (CpuCached + flush is much faster on Tegra X1)
    uint32_t staging_total = align_up(kStagingSlotSize * kNumFramebuffers, DK_MEMBLOCK_ALIGNMENT);
    impl_->staging_mem = dk::MemBlockMaker{impl_->device, staging_total}
        .setFlags(DkMemBlockFlags_CpuCached | DkMemBlockFlags_GpuCached)
        .create();

    // Prepare all three faction dials before the first gameplay frame.
    (void)wheel_art::dial(WheelFaction::Allied);
    dk::ImageLayout hud_layout;
    dk::ImageLayoutMaker{impl_->device}
        .setFlags(0).setFormat(DkImageFormat_BGR565_Unorm)
        .setDimensions(hud_width, hud_height).initialize(hud_layout);
    impl_->hud_mem = dk::MemBlockMaker{impl_->device, align_up(hud_layout.getSize(), DK_MEMBLOCK_ALIGNMENT)}
        .setFlags(DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image).create();
    impl_->hud_tex.initialize(hud_layout, impl_->hud_mem, 0);
    dk::ImageView hud_view{impl_->hud_tex};
    auto *descriptors = static_cast<DkImageDescriptor *>(impl_->desc_mem.getCpuAddr());
    dkImageDescriptorInitialize(descriptors + 1, &hud_view, false, false);

    dk::ImageLayout cursor_layout;
    dk::ImageLayoutMaker{impl_->device}
        .setFlags(0).setFormat(DkImageFormat_RGBA8_Unorm)
        .setDimensions(NativeCursor::size, NativeCursor::size).initialize(cursor_layout);
    impl_->cursor_mem = dk::MemBlockMaker{impl_->device, align_up(cursor_layout.getSize(), DK_MEMBLOCK_ALIGNMENT)}
        .setFlags(DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image).create();
    impl_->cursor_tex.initialize(cursor_layout, impl_->cursor_mem, 0);
    dk::ImageView cursor_view{impl_->cursor_tex};
    dkImageDescriptorInitialize(descriptors + 2, &cursor_view, false, false);

    // Initialize both Nearest (slot 0) and Linear (slot 1) samplers once so
    // present() never overwrites a descriptor still in use by an in-flight frame.
    auto *samplers = reinterpret_cast<DkSamplerDescriptor *>(
        static_cast<uint8_t *>(impl_->desc_mem.getCpuAddr()) + 4096);
    for (int i = 0; i < 2; ++i) {
        DkFilter flt = i ? DkFilter_Linear : DkFilter_Nearest;
        dk::Sampler sampler;
        sampler.setFilter(flt, flt);
        sampler.setWrapMode(DkWrapMode_ClampToEdge, DkWrapMode_ClampToEdge, DkWrapMode_ClampToEdge);
        dkSamplerDescriptorInitialize(samplers + i, &sampler);
    }

    AppletOperationMode mode = appletGetOperationMode();
    int init_w = (mode == AppletOperationMode_Console) ? 1920 : 1280;
    int init_h = (mode == AppletOperationMode_Console) ? 1080 : 720;
    if (!create_swapchain(init_w, init_h)) {
        return false;
    }

    impl_->initialized = true;
    fprintf(stderr, "deko3d: initialized (%dx%d)\n", screen_w_, screen_h_);
    return true;
}

void DekoRenderer::shutdown()
{
    if (!impl_) return;
    if (impl_->queue) {
        impl_->queue.waitIdle();
    }
    destroy_game_texture();
    destroy_swapchain();
    delete impl_;
    impl_ = nullptr;
}

bool DekoRenderer::create_swapchain(int w, int h)
{
    destroy_swapchain();

    dk::ImageLayout fb_layout;
    dk::ImageLayoutMaker{impl_->device}
        .setFlags(DkImageFlags_UsageRender | DkImageFlags_UsagePresent | DkImageFlags_HwCompression)
        .setFormat(DkImageFormat_RGBA8_Unorm)
        .setDimensions((uint32_t)w, (uint32_t)h)
        .initialize(fb_layout);

    uint32_t fb_size = align_up((uint32_t)fb_layout.getSize(), (uint32_t)fb_layout.getAlignment());
    uint32_t total_size = align_up(fb_size * kNumFramebuffers, DK_MEMBLOCK_ALIGNMENT);

    impl_->fb_mem = dk::MemBlockMaker{impl_->device, total_size}
        .setFlags(DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image)
        .create();

    DkImage const *swap_imgs[kNumFramebuffers];
    for (uint32_t i = 0; i < kNumFramebuffers; ++i) {
        impl_->fb_images[i].initialize(fb_layout, impl_->fb_mem, i * fb_size);
        swap_imgs[i] = &impl_->fb_images[i];
    }

    NWindow *win = nwindowGetDefault();
    nwindowSetDimensions(win, (u32)w, (u32)h);

    impl_->swapchain = dk::SwapchainMaker{impl_->device, win, swap_imgs, kNumFramebuffers}.create();
    if (!impl_->swapchain) {
        fprintf(stderr, "deko3d: failed to create swapchain (%dx%d)\n", w, h);
        return false;
    }

    screen_w_ = w;
    screen_h_ = h;
    return true;
}

void DekoRenderer::destroy_swapchain()
{
    if (!impl_) return;
    if (impl_->queue) impl_->queue.waitIdle();
    impl_->swapchain = nullptr;
    impl_->fb_mem = nullptr;
}

void DekoRenderer::check_operation_mode()
{
    if (!impl_ || !impl_->initialized) return;
    AppletOperationMode mode = appletGetOperationMode();
    int want_w = (mode == AppletOperationMode_Console) ? 1920 : 1280;
    int want_h = (mode == AppletOperationMode_Console) ? 1080 : 720;
    if (want_w != screen_w_ || want_h != screen_h_) {
        fprintf(stderr, "deko3d: operation mode changed -> %dx%d\n", want_w, want_h);
        create_swapchain(want_w, want_h);
    }
}

bool DekoRenderer::ensure_game_texture(int w, int h, int bits)
{
    if (impl_->has_game_tex && w == last_game_w_ && h == last_game_h_ && bits == last_game_bits_) {
        return true;
    }

    impl_->queue.waitIdle();
    destroy_game_texture();

    // DirectDraw packs blue in bits 0..4 and red in bits 11..15.
    DkImageFormat fmt = (bits == 16) ? DkImageFormat_BGR565_Unorm : DkImageFormat_BGRX8_Unorm;
    dk::ImageLayout layout;
    dk::ImageLayoutMaker{impl_->device}
        .setFlags(0)
        .setFormat(fmt)
        .setDimensions((uint32_t)w, (uint32_t)h)
        .initialize(layout);

    uint32_t mem_size = align_up((uint32_t)layout.getSize(), DK_MEMBLOCK_ALIGNMENT);
    impl_->tex_mem = dk::MemBlockMaker{impl_->device, mem_size}
        .setFlags(DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image)
        .create();
    impl_->game_tex.initialize(layout, impl_->tex_mem, 0);

    // Write image descriptor at slot 0 of desc_mem
    dk::ImageView view{impl_->game_tex};
    DkImageDescriptor *img_desc = (DkImageDescriptor *)impl_->desc_mem.getCpuAddr();
    dkImageDescriptorInitialize(img_desc, &view, false, false);

    impl_->has_game_tex = true;
    last_game_w_ = w;
    last_game_h_ = h;
    last_game_bits_ = bits;
    return true;
}

void DekoRenderer::destroy_game_texture()
{
    if (!impl_) return;
    impl_->has_game_tex = false;
    impl_->menu_pixels.clear();
    impl_->tex_mem = nullptr;
    last_game_w_ = 0;
    last_game_h_ = 0;
    last_game_bits_ = 0;
}

void DekoRenderer::present_solid(float r, float g, float b)
{
    if (!impl_ || !impl_->initialized) return;
    uint32_t slot = impl_->frame_slot;
    dkFenceWait(&impl_->fences[slot], -1);

    int fb_idx = impl_->queue.acquireImage(impl_->swapchain);
    dk::CmdBuf &cb = impl_->cmdbuf[slot];
    cb.clear();

    dk::ImageView color_target{impl_->fb_images[fb_idx]};
    cb.bindRenderTargets(&color_target);
    cb.setViewports(0, {{0.0f, 0.0f, (float)screen_w_, (float)screen_h_, 0.0f, 1.0f}});
    cb.setScissors(0, {{0, 0, (uint32_t)screen_w_, (uint32_t)screen_h_}});
    cb.clearColor(0, DkColorMask_RGBA, r, g, b, 1.0f);
    cb.barrier(DkBarrier_None, DkInvalidateFlags_Image);
    cb.signalFence(impl_->fences[slot]);

    impl_->queue.submitCommands(cb.finishList());
    impl_->queue.presentImage(impl_->swapchain, fb_idx);
    impl_->frame_slot = (slot + 1) % kNumFramebuffers;
}

void DekoRenderer::present(const void *pixels, int width, int height, int pitch, int bits,
                           bool linear_filter, const OverlayState *overlay)
{
    if (!impl_ || !impl_->initialized || width <= 0 || height <= 0) return;
    if (!pixels) {
        if (!impl_->has_game_tex || width != last_game_w_ || height != last_game_h_) return;
        bits = last_game_bits_;
    }
    if (bits != 16 && bits != 32) return;

    check_operation_mode();
    if (!ensure_game_texture(width, height, bits)) return;

    uint32_t slot = impl_->frame_slot;
    uint64_t t_wait0 = armGetSystemTick();
    dkFenceWait(&impl_->fences[slot], -1);
    uint64_t t_wait1 = armGetSystemTick();

    // Copy pixels into current frame slot's staging buffer
    uint64_t t_up0 = t_wait1;
    uint32_t bpp = (bits == 16) ? 2u : 4u;
    uint32_t row_bytes = (uint32_t)width * bpp;
    uint32_t staging_off = slot * kStagingSlotSize;
    uint8_t *dst = (uint8_t *)impl_->staging_mem.getCpuAddr() + staging_off;
    const uint8_t *src = (const uint8_t *)pixels;
    // DirectDraw Unlock has no dirty rectangle. In menus, compare with
    // the last uploaded image to skip unchanged rows around software cursor
    // writes. Gameplay retains its single contiguous full-frame copy.
    int first = 0, end = pixels ? height : 0;
    auto &cache = impl_->menu_pixels;
    if (pixels && overlay && overlay->menu) {
        const size_t size = (size_t)height * row_bytes;
        if (cache.size() == size) {
            auto same = [&](int y) {
                return memcmp(cache.data() + (size_t)y * row_bytes,
                              src + (size_t)y * pitch, row_bytes) == 0;
            };
            while (first < end && same(first)) ++first;
            while (end > first && same(end - 1)) --end;
        } else {
            cache.resize(size);
        }
    } else if (pixels) {
        cache.clear();
    }
    const size_t upload_bytes = (size_t)(end - first) * row_bytes;
    int hud_rows = 0;
    constexpr uint32_t hud_offset = kStagingSlotSize - hud_width * hud_height * 2;
    if (upload_bytes > kStagingSlotSize) return;
    if (upload_bytes) {
        if ((uint32_t)pitch == row_bytes) {
            memcpy(dst, src + (size_t)first * pitch, upload_bytes);
        } else {
            for (int y = first; y < end; ++y)
                memcpy(dst + (size_t)(y - first) * row_bytes, src + (size_t)y * pitch, row_bytes);
        }
        if (!cache.empty()) memcpy(cache.data() + (size_t)first * row_bytes, dst, upload_bytes);
        if (overlay && !overlay->menu && bits == 16 && !first && end == height && upload_bytes <= hud_offset) {
            hud_rows = draw_hud(overlay->wheel, reinterpret_cast<uint16_t *>(dst + hud_offset), width, height,
                                static_cast<const uint16_t *>(pixels), pitch / 2);
            if (hud_rows)
                impl_->staging_mem.flushCpuCache(staging_off + hud_offset, hud_width * hud_rows * 2);
        }
        impl_->staging_mem.flushCpuCache(staging_off, upload_bytes);
    }
    constexpr uint32_t cursor_bytes = sizeof(NativeCursor::pixels);
    constexpr uint32_t cursor_offset = hud_offset - cursor_bytes;
    const NativeCursor *cursor = overlay && overlay->cursor && overlay->cursor->serial ? overlay->cursor : nullptr;
    const bool cursor_upload = cursor && cursor->serial != impl_->cursor_serial && upload_bytes <= cursor_offset;
    if (cursor_upload) {
        memcpy(dst + cursor_offset, cursor->pixels, cursor_bytes);
        impl_->staging_mem.flushCpuCache(staging_off + cursor_offset, cursor_bytes);
        impl_->cursor_serial = cursor->serial;
    }

    // Aspect-ratio preserving fit into screen_w_ x screen_h_
    float game_aspect = (float)width / (float)height;
    float screen_aspect = (float)screen_w_ / (float)screen_h_;
    float scale_x = 1.0f, scale_y = 1.0f;
    if (game_aspect > screen_aspect) {
        scale_y = screen_aspect / game_aspect;
    } else {
        scale_x = game_aspect / screen_aspect;
    }

    // Update UBO for this slot.
    // deko3d clip-space y=+1 is top of screen, while DirectDraw row 0 (v=0) is top of image,
    // so map y0 (-scale_y, bottom) -> v=1.0 and y1 (+scale_y, top) -> v=0.0.
    uint32_t ubo_off = slot * kUboSlotSize;
    PresentUBO *ubo = (PresentUBO *)((uint8_t *)impl_->ubo_mem.getCpuAddr() + ubo_off);
    ubo->uv_rect[0] = 0.0f; ubo->uv_rect[1] = 1.0f; ubo->uv_rect[2] = 1.0f; ubo->uv_rect[3] = 0.0f;
    ubo->ndc_rect[0] = -scale_x; ubo->ndc_rect[1] = -scale_y;
    ubo->ndc_rect[2] = scale_x; ubo->ndc_rect[3] = scale_y;
    if (cursor) {
        // The picture's top left corner and texel size, in frame pixels.
        const float texel = overlay->cursor_scale * (float)height / (720.0f * scale_y);
        ubo->cursor_info[0] = std::floor(overlay->cursor_u * (float)width) + 0.5f - ((float)cursor->hot_x + 0.5f) * texel;
        ubo->cursor_info[1] = std::floor(overlay->cursor_v * (float)height) + 0.5f - ((float)cursor->hot_y + 0.5f) * texel;
        ubo->cursor_info[2] = texel;
    } else {
        ubo->cursor_info[0] = ubo->cursor_info[1] = ubo->cursor_info[2] = 0.0f;
    }
    ubo->cursor_info[3] = overlay ? overlay->map_detail : 1.0f;

    ubo->ui_info[0] = overlay && overlay->menu ? 1.0f : 0.0f;
    // The HUD texture stays as it is under a cursor-only update.
    if (pixels || !overlay || overlay->menu)
        impl_->hud_rows = hud_rows;
    const bool show_wheel = impl_->hud_rows && overlay->wheel.layer;
    ubo->ui_info[1] = show_wheel ? overlay->wheel.x : 0;
    // The status strip ends where the map does.
    const float map_bottom = overlay && overlay->map.full.h > 0 ? overlay->map.full.y + overlay->map.full.h : height - 32;
    ubo->ui_info[2] = show_wheel ? overlay->wheel.y : map_bottom - impl_->hud_rows;
    ubo->ui_info[3] = show_wheel ? ProductionWheel::radius * overlay->wheel.scale : -impl_->hud_rows;
    ubo->map = overlay ? overlay->map : MapView{};
    if (overlay && overlay->radar.active()) {
        ubo->radar_src[0] = float(overlay->radar.sx);
        ubo->radar_src[1] = float(overlay->radar.sy);
        ubo->radar_src[2] = float(overlay->radar.sw);
        ubo->radar_src[3] = float(overlay->radar.sh);
        ubo->radar_dst[0] = float(overlay->radar.dx);
        ubo->radar_dst[1] = float(overlay->radar.dy);
        ubo->radar_dst[2] = float(overlay->radar.dw);
        ubo->radar_dst[3] = float(overlay->radar.dh);
    } else {
        ubo->radar_src[0] = ubo->radar_src[1] = ubo->radar_src[2] = ubo->radar_src[3] = 0.0f;
        ubo->radar_dst[0] = ubo->radar_dst[1] = ubo->radar_dst[2] = ubo->radar_dst[3] = 0.0f;
    }
    if (overlay) {
        ubo->filter_info[0] = overlay->rcas_sharpness;
        ubo->filter_info[3] = (float)overlay->effects;
        ubo->hud_info[0]    = overlay->hud_bldg_frac;
        ubo->hud_info[1]    = overlay->hud_unit_frac;
        ubo->hud_info[2]    = overlay->slowmo ? 1.0f : 0.0f;
        ubo->hud_info[3]    = overlay->time_s;
    } else {
        ubo->filter_info[0] = 0.0f; ubo->filter_info[3] = 0.0f;
        ubo->hud_info[0] = -1.0f; ubo->hud_info[1] = -1.0f; ubo->hud_info[2] = 0.0f; ubo->hud_info[3] = 0.0f;
    }
    ubo->filter_info[1] = 1.0f / (float)width;
    ubo->filter_info[2] = 1.0f / (float)height;

    uint64_t t_acq0 = armGetSystemTick();
    int fb_idx = impl_->queue.acquireImage(impl_->swapchain);
    uint64_t t_acq1 = armGetSystemTick();
    dk::CmdBuf &cb = impl_->cmdbuf[slot];
    cb.clear();

    // Upload staging buffer -> GPU game texture
    if (upload_bytes || hud_rows || cursor_upload)
        cb.barrier(DkBarrier_Primitives, 0);
    if (upload_bytes) {
        DkCopyBuf copy_src{impl_->staging_mem.getGpuAddr() + staging_off, row_bytes, (uint32_t)(end - first)};
        dk::ImageView tex_view{impl_->game_tex};
        DkImageRect copy_dst{0, (uint32_t)first, 0, (uint32_t)width, (uint32_t)(end - first), 1};
        cb.copyBufferToImage(copy_src, tex_view, copy_dst);
    }
    if (hud_rows) {
        DkCopyBuf from{impl_->staging_mem.getGpuAddr() + staging_off + hud_offset, hud_width * 2, uint32_t(hud_rows)};
        DkImageRect to{0, 0, 0, hud_width, uint32_t(hud_rows), 1};
        cb.copyBufferToImage(from, dk::ImageView{impl_->hud_tex}, to);
    }
    if (cursor_upload) {
        constexpr uint32_t size = NativeCursor::size;
        DkCopyBuf from{impl_->staging_mem.getGpuAddr() + staging_off + cursor_offset, size * 4, size};
        DkImageRect to{0, 0, 0, size, size, 1};
        cb.copyBufferToImage(from, dk::ImageView{impl_->cursor_tex}, to);
    }
    cb.barrier(DkBarrier_Full, DkInvalidateFlags_Image | DkInvalidateFlags_Descriptors);

    // Bind render target & clear letterbox bars to black
    dk::ImageView color_target{impl_->fb_images[fb_idx]};
    cb.bindRenderTargets(&color_target);
    cb.setViewports(0, {{0.0f, 0.0f, (float)screen_w_, (float)screen_h_, 0.0f, 1.0f}});
    cb.setScissors(0, {{0, 0, (uint32_t)screen_w_, (uint32_t)screen_h_}});
    cb.clearColor(0, DkColorMask_RGBA, 0.0f, 0.0f, 0.0f, 1.0f);

    // Bind pipeline state
    dk::RasterizerState rast;
    rast.setCullMode(DkFace_None);
    dk::ColorState color_state;
    dk::ColorWriteState color_write;
    cb.bindRasterizerState(rast);
    cb.bindColorState(color_state);
    cb.bindColorWriteState(color_write);

    cb.bindShaders(DkStageFlag_GraphicsMask, {&impl_->vsh, &impl_->fsh});
    cb.bindImageDescriptorSet(impl_->desc_mem.getGpuAddr(), 3);
    cb.bindSamplerDescriptorSet(impl_->desc_mem.getGpuAddr() + 4096, 2);
    cb.bindTextures(DkStage_Fragment, 0, {dkMakeTextureHandle(0, linear_filter ? 1 : 0),
                                             dkMakeTextureHandle(1, 1), dkMakeTextureHandle(2, 1)});

    DkGpuAddr ubo_gpu = impl_->ubo_mem.getGpuAddr() + ubo_off;
    cb.bindUniformBuffer(DkStage_Vertex, 0, ubo_gpu, sizeof(PresentUBO));
    cb.bindUniformBuffer(DkStage_Fragment, 0, ubo_gpu, sizeof(PresentUBO));

    cb.draw(DkPrimitive_TriangleStrip, 4, 1, 0, 0);
    cb.barrier(DkBarrier_None, DkInvalidateFlags_Image);
    cb.signalFence(impl_->fences[slot]);

    impl_->queue.submitCommands(cb.finishList());
    impl_->queue.presentImage(impl_->swapchain, fb_idx);
    uint64_t t_done = armGetSystemTick();
    last_vsync_wait_ms_ = (double)armTicksToNs((t_wait1 - t_wait0) + (t_acq1 - t_acq0)) * 1e-6;
    last_upload_ms_ = (double)armTicksToNs((t_acq0 - t_up0) + (t_done - t_acq1)) * 1e-6;
    impl_->frame_slot = (slot + 1) % kNumFramebuffers;
}

}  // namespace ra2switch
