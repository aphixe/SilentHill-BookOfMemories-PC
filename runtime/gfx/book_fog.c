#include <SDL3/SDL.h>
#include "gpulock.h"
#include "book_fog_gpu.h"
#include "book_vr.h"
#include "book_fog.spv.h"
#include "settings.h"
#include "vk_shaders.h"
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

extern void *window_gpu_device(void);
extern uint64_t display_frames(void);

int book_fog_supported(void) {
    const char *title = getenv("RECOMP_TITLE");
    SDL_GPUDevice *gpu = window_gpu_device();
    const char *driver = gpu ? SDL_GetGPUDeviceDriver(gpu) : NULL;
    return title && (!strcmp(title, "PCSE00011") || !strcmp(title, "PCSB00115"))
        && driver && !strcmp(driver, "vulkan");
}

static int preview_enabled(void) {
    const char *headless = getenv("RECOMP_HEADLESS");
    return !headless || *headless != '1' || getenv("RECOMP_OVERLAY_DUMP") != NULL;
}

int book_fog_tracks_scene(void) {
    return (settings_int(BOOK_FOG_ENABLED, 0) || preview_enabled()) && book_fog_supported();
}

enum { FOG_GAME, FOG_CAPTURE, FOG_PREVIEW, FOG_PASS_COUNT };
enum { PREVIEW_W = 480, PREVIEW_H = 272, LIGHT_W = 160, LIGHT_H = 90 };
static struct {
    SDL_GPUGraphicsPipeline *pipeline;
    SDL_GPUTextureFormat format;
} passes[FOG_PASS_COUNT];
static SDL_GPUShader *vertex_shader, *fragment_shader;
static SDL_GPUTexture *lighting, *snapshot, *preview;
static SDL_GPUSampler *nearest, *linear;
static struct {
    BookFogCamera camera;
    uint64_t frame, ticks;
} captured;

static SDL_GPUTexture *texture(SDL_GPUDevice *gpu, SDL_GPUTextureFormat format, unsigned width, unsigned height) {
    SDL_GPUTextureCreateInfo info = {
        .type = SDL_GPU_TEXTURETYPE_2D, .format = format,
        .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET,
        .width = width, .height = height, .layer_count_or_depth = 1, .num_levels = 1,
    };
    return SDL_CreateGPUTexture(gpu, &info);
}

static int create_resources(SDL_GPUDevice *gpu) {
    static int attempted;
    if (attempted) return vertex_shader && fragment_shader && nearest && linear && lighting;
    attempted = 1;
    SDL_GPUShaderCreateInfo vert = {
        .code = (const Uint8 *)vk_post_vert, .code_size = sizeof vk_post_vert,
        .entrypoint = "main", .format = SDL_GPU_SHADERFORMAT_SPIRV, .stage = SDL_GPU_SHADERSTAGE_VERTEX,
    };
    SDL_GPUShaderCreateInfo frag = {
        .code = (const Uint8 *)book_fog_spv, .code_size = sizeof book_fog_spv,
        .entrypoint = "main", .format = SDL_GPU_SHADERFORMAT_SPIRV, .stage = SDL_GPU_SHADERSTAGE_FRAGMENT,
        .num_samplers = 2, .num_uniform_buffers = 1,
    };
    vertex_shader = SDL_CreateGPUShader(gpu, &vert);
    fragment_shader = SDL_CreateGPUShader(gpu, &frag);
    SDL_GPUSamplerCreateInfo sampler = {
        .min_filter = SDL_GPU_FILTER_NEAREST, .mag_filter = SDL_GPU_FILTER_NEAREST,
        .address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
        .address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
        .address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
    };
    nearest = SDL_CreateGPUSampler(gpu, &sampler);
    sampler.min_filter = sampler.mag_filter = SDL_GPU_FILTER_LINEAR;
    linear = SDL_CreateGPUSampler(gpu, &sampler);

    lighting = texture(gpu, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, LIGHT_W, LIGHT_H);
    if (vertex_shader && fragment_shader && nearest && linear && lighting) return 1;
    SDL_Log("Custom fog unavailable: %s", SDL_GetError());
    return 0;
}

static SDL_GPUGraphicsPipeline *prepare(SDL_GPUDevice *gpu, int mode, SDL_GPUTextureFormat format) {
    if (!create_resources(gpu)) return NULL;
    if (passes[mode].format == format) return passes[mode].pipeline;
    if (passes[mode].pipeline) SDL_ReleaseGPUGraphicsPipeline(gpu, passes[mode].pipeline);
    SDL_GPUColorTargetDescription color = {
        .format = format,
        .blend_state = {
            .enable_blend = mode == FOG_GAME,
            .src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE,
            .dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
            .color_blend_op = SDL_GPU_BLENDOP_ADD,
            .src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO,
            .dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE,
            .alpha_blend_op = SDL_GPU_BLENDOP_ADD,
        },
    };
    SDL_GPUGraphicsPipelineCreateInfo info = {
        .vertex_shader = vertex_shader, .fragment_shader = fragment_shader,
        .primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
        .target_info = { .color_target_descriptions = &color, .num_color_targets = 1 },
    };
    passes[mode].format = format;
    passes[mode].pipeline = SDL_CreateGPUGraphicsPipeline(gpu, &info);
    if (!passes[mode].pipeline) SDL_Log("Custom fog pass unavailable: %s", SDL_GetError());
    return passes[mode].pipeline;
}

static float control(int index) {
    const BookControl *opt = &book_fog_controls[index];
    float value = (float)settings_float(opt->key, opt->initial);
    return value >= opt->low && value <= opt->high ? value : opt->initial;
}

typedef struct {
    float projection[4], depth[4], camera[4], orientation[4], noise[4], grain[4], mode[4];
} FogUniforms;

static FogUniforms fog_uniforms(const BookFogCamera *camera, unsigned width, unsigned height,
                                 float depth_limit, float depth_numerator, uint64_t frame, int mode) {
    const int enabled = settings_int(BOOK_FOG_ENABLED, 0);
    const float density = enabled ? control(BOOK_FOG_DENSITY) : 0;
    const float grain = enabled ? control(BOOK_FOG_GRAIN) : 0;
    return (FogUniforms){
        {(float)width, (float)height, 1.0f / camera->projection[0], 1.0f / camera->projection[1]},
        {depth_limit, depth_numerator, fmaxf(1.0f, camera->player_depth + control(BOOK_FOG_START)), density * 0.00054f},
        {camera->position[0], camera->position[1], camera->position[2], 0.18f / control(BOOK_FOG_SCALE)},
        {sinf(camera->yaw), cosf(camera->yaw), sinf(camera->pitch), cosf(camera->pitch)},
        {control(BOOK_FOG_NOISE) * 0.01f, (float)(frame % 1048576) * control(BOOK_FOG_DRIFT) * 0.0001f,
         grain * 0.01f, control(BOOK_FOG_BRIGHTNESS) * 0.0056f},
        {(float)(frame % 128), 960.0f, 544.0f, control(BOOK_FOG_NEAR) * 0.01f},
        {(float)mode},
    };
}

static void light_sample(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *color, unsigned width, unsigned height) {
    SDL_GPUBlitInfo light = {
        .source = { .texture = color, .w = width, .h = height },
        .destination = { .texture = lighting, .w = LIGHT_W, .h = LIGHT_H },
        .load_op = SDL_GPU_LOADOP_DONT_CARE, .filter = SDL_GPU_FILTER_LINEAR,
    };
    SDL_BlitGPUTexture(cmd, &light);
}

static int draw_pass(SDL_GPUCommandBuffer *cmd, SDL_GPUGraphicsPipeline *pipeline, SDL_GPUTexture *dst,
                     SDL_GPULoadOp load, SDL_GPUTexture *depth, SDL_GPUTexture *light, const FogUniforms *uniforms) {
    SDL_GPUColorTargetInfo target = {
        .texture = dst, .load_op = load, .store_op = SDL_GPU_STOREOP_STORE,
    };
    SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(cmd, &target, 1, NULL);
    if (!pass) return 0;
    const SDL_GPUTextureSamplerBinding textures[] = {{depth, nearest}, {light, linear}};
    SDL_BindGPUGraphicsPipeline(pass, pipeline);
    SDL_BindGPUFragmentSamplers(pass, 0, textures, 2);
    SDL_PushGPUFragmentUniformData(cmd, 0, uniforms, sizeof *uniforms);
    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
    SDL_EndGPURenderPass(pass);
    return 1;
}

int book_fog_apply(SDL_GPUDevice *gpu, SDL_GPUTexture *color, SDL_GPUTextureFormat format,
                   SDL_GPUTexture *depth, unsigned width, unsigned height,
                   float depth_limit, float depth_numerator, const BookFogCamera *camera, float eye_offset) {
    const uint64_t frame = display_frames();
    const FogUniforms world = settings_int(BOOK_FOG_ENABLED, 0)
        ? fog_uniforms(camera, width, height, depth_limit, depth_numerator, frame, FOG_GAME)
        : (FogUniforms){0};
    SDL_GPUGraphicsPipeline *game = world.depth[3] || world.noise[2] ? prepare(gpu, FOG_GAME, format) : NULL;
#ifdef _WIN32
    SDL_GPUTexture *right = game ? book_vr_right_input(color) : NULL;
    SDL_GPUTexture *right_depth = right ? book_vr_right_input(depth) : NULL;
    // An independently rendered eye needs the matching depth buffer.
    if (right && !right_depth && eye_offset != 0.0f) game = NULL;
#endif
    SDL_GPUGraphicsPipeline *copy = NULL;
    if (preview_enabled() && (!captured.frame || captured.frame != frame)) {
        copy = prepare(gpu, FOG_CAPTURE, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT);
        if (copy && !snapshot) snapshot = texture(gpu, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, PREVIEW_W, PREVIEW_H);
    }
    if (!game && !(copy && snapshot)) return 0;
    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(gpu);
    if (!cmd) return 0;

    int saved = 0, applied = 0;
    if (copy && snapshot) {
        const FogUniforms capture = {
            .projection = {PREVIEW_W, PREVIEW_H},
            .depth = {depth_limit, depth_numerator},
            .mode = {FOG_CAPTURE},
        };
        saved = draw_pass(cmd, copy, snapshot, SDL_GPU_LOADOP_DONT_CARE, depth, color, &capture);
    }
    if (game) {
        light_sample(cmd, color, width, height);
        applied = draw_pass(cmd, game, color, SDL_GPU_LOADOP_LOAD, depth, lighting, &world);
#ifdef _WIN32
        if (applied && right) {
            FogUniforms eye = world;
            eye.mode[1] = eye_offset / camera->projection[0];
            light_sample(cmd, right, width, height);
            draw_pass(cmd, game, right, SDL_GPU_LOADOP_LOAD, right_depth ? right_depth : depth, lighting, &eye);
        }
#endif
    }
    if (!SDL_SubmitGPUCommandBuffer(cmd)) return 0;
    if (saved) {
        captured.camera = *camera;
        captured.frame = frame;
        captured.ticks = SDL_GetTicks();
    }
    return applied;
}

SDL_GPUTexture *book_fog_preview_texture(void) {
    if (!captured.frame || display_frames() - captured.frame > 4) return NULL;
    SDL_GPUDevice *gpu = window_gpu_device();
    if (!gpu || !prepare(gpu, FOG_PREVIEW, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM)) return NULL;
    if (!preview) preview = texture(gpu, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, PREVIEW_W, PREVIEW_H);
    return preview;
}

void book_fog_render_preview(SDL_GPUCommandBuffer *cmd) {
    uint64_t frame = captured.frame + (SDL_GetTicks() - captured.ticks) * 60 / 1000;
    const FogUniforms fog = fog_uniforms(&captured.camera, PREVIEW_W, PREVIEW_H, 0, 0, frame, FOG_PREVIEW);
    light_sample(cmd, snapshot, PREVIEW_W, PREVIEW_H);
    draw_pass(cmd, passes[FOG_PREVIEW].pipeline, preview, SDL_GPU_LOADOP_DONT_CARE, snapshot, lighting, &fog);
}
