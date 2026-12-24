#pragma once

#include <SDL3/SDL.h>

#ifdef _WIN32
int book_vr_active(void);
int book_vr_key(int key, int down, int repeat);
int book_vr_look(float look[5]);
void book_vr_set_projection(float horizontal);
void book_vr_frame_queued(void);
float book_vr_eye_offset(void);
SDL_GPUTexture *book_vr_create_texture(SDL_GPUDevice *gpu, const SDL_GPUTextureCreateInfo *info);
void book_vr_release_texture(SDL_GPUDevice *gpu, SDL_GPUTexture *texture);
SDL_GPUTexture *book_vr_right_input(SDL_GPUTexture *texture);
SDL_GPUTexture *book_vr_right_target(SDL_GPUDevice *gpu, SDL_GPUCommandBuffer *cmd,
                                     SDL_GPUTexture *texture, int load);
void book_vr_texture_written(SDL_GPUTexture *texture);
void book_vr_present(SDL_GPUDevice *gpu, SDL_GPUTexture *color, unsigned w, unsigned h);
SDL_GPUTexture *book_vr_ui_target(SDL_GPUDevice *gpu, SDL_GPUTextureFormat format, unsigned w, unsigned h);
void book_vr_ui_capture(SDL_GPUDevice *gpu, SDL_GPUCommandBuffer *cmd, unsigned slot,
                        SDL_GPUTexture *overlay, SDL_Rect source, SDL_Rect destination);
void book_vr_ui_complete(SDL_GPUDevice *gpu, unsigned slot);
#else
static inline int book_vr_active(void) { return 0; }
static inline int book_vr_key(int key, int down, int repeat) { return 0; }
static inline int book_vr_look(float look[5]) { return 0; }
static inline void book_vr_set_projection(float horizontal) { (void)horizontal; }
#endif
