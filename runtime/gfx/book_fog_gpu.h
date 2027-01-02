#pragma once
#include <SDL3/SDL.h>
#include "book_fog.h"

#ifdef __cplusplus
extern "C" {
#endif
#ifdef RECOMP_SPIRV_CROSS
SDL_GPUShader *book_fog_metal_shader(SDL_GPUDevice *device, SDL_GPUShaderCreateInfo info);
#endif
int book_fog_apply(SDL_GPUDevice *gpu, SDL_GPUTexture *color, SDL_GPUTextureFormat format,
                   SDL_GPUTexture *depth, unsigned width, unsigned height,
                   float depth_limit, float depth_numerator, const BookFogCamera *camera);
SDL_GPUTexture *book_fog_preview_texture(void);
void book_fog_render_preview(SDL_GPUCommandBuffer *cmd);
#ifdef __cplusplus
}
#endif
