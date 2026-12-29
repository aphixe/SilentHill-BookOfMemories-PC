#!/bin/bash
# Exercise the runtime dependencies without a game, window or save directory.
set -euo pipefail
D=${ATIV_MAC_TOOLCHAIN:-$HOME/toolchains/ativ-mac}
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp "$D/SDL3/lib/libSDL3.0.dylib" "$tmp/"
clang -arch arm64 -mmacosx-version-min=13.0 -I"$D/SDL3/include" -I"$D/spirv-cross/include" -I"$D/ffmpeg/include" \
  "$here/../../gfx/mtl_archive.m" -x c - -x none "$tmp/libSDL3.0.dylib" \
  -Wl,-rpath,@executable_path "$D"/spirv-cross/lib/libspirv-cross-*.a -lc++ \
  "$D/ffmpeg/lib/libavcodec.a" "$D/ffmpeg/lib/libavutil.a" \
  -framework Foundation -framework Metal -o "$tmp/check" <<'C'
#include <stdio.h>
#include <string.h>
#include <SDL3/SDL.h>
#include <spirv_cross/spirv_cross_c.h>
#include <libavcodec/avcodec.h>
int main(void) {
    spvc_context ctx;
    if (spvc_context_create(&ctx) != SPVC_SUCCESS) {
        fprintf(stderr, "SPIRV-Cross initialization failed\n");
        return 1;
    }
    spvc_context_destroy(ctx);
    const char *names[] = {"h264", "aac", "mp3float"};
    for (int i = 0; i < 3; ++i)
        if (!avcodec_find_decoder_by_name(names[i])) {
            fprintf(stderr, "Missing decoder %s\n", names[i]);
            return 1;
        }
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "SDL init failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GPUDevice *gpu = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_MSL, false, "metal");
    if (!gpu) {
        fprintf(stderr, "Metal device failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_GPUTextureCreateInfo info = {
        .type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
        .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, .width = 16, .height = 16,
        .layer_count_or_depth = 1, .num_levels = 1, .sample_count = SDL_GPU_SAMPLECOUNT_1
    };
    SDL_GPUTexture *target = SDL_CreateGPUTexture(gpu, &info);
    SDL_GPUColorTargetInfo color = {
        .texture = target, .clear_color = {64.f/255, 128.f/255, 192.f/255, 1.0f},
        .load_op = SDL_GPU_LOADOP_CLEAR, .store_op = SDL_GPU_STOREOP_STORE
    };
    SDL_GPUTransferBufferCreateInfo download = {
        .usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = info.width * info.height * 4
    };
    SDL_GPUTransferBuffer *buffer = target ? SDL_CreateGPUTransferBuffer(gpu, &download) : NULL;
    SDL_GPUCommandBuffer *cmd = buffer ? SDL_AcquireGPUCommandBuffer(gpu) : NULL;
    SDL_GPURenderPass *pass = cmd ? SDL_BeginGPURenderPass(cmd, &color, 1, NULL) : NULL;
    if (pass) SDL_EndGPURenderPass(pass);
    SDL_GPUCopyPass *copy = pass ? SDL_BeginGPUCopyPass(cmd) : NULL;
    if (copy) {
        SDL_GPUTextureRegion region = {.texture = target, .w = info.width, .h = info.height, .d = 1};
        SDL_GPUTextureTransferInfo dest = {.transfer_buffer = buffer};
        SDL_DownloadFromGPUTexture(copy, &region, &dest);
        SDL_EndGPUCopyPass(copy);
    }
    SDL_GPUFence *fence = copy ? SDL_SubmitGPUCommandBufferAndAcquireFence(cmd) : NULL;
    bool ready = fence && SDL_WaitForGPUFences(gpu, true, &fence, 1);
    const Uint8 *pixels = ready ? SDL_MapGPUTransferBuffer(gpu, buffer, false) : NULL;
    bool ok = pixels != NULL;
    if (!ok) fprintf(stderr, "Metal render or readback failed: %s\n", SDL_GetError());
    if (pixels) {
        const Uint8 expected[] = {64, 128, 192, 255};
        for (Uint32 i = 0; i < download.size; i += 4) {
            if (memcmp(pixels + i, expected, 4)) {
                fprintf(stderr, "Unexpected RGBA at pixel %u: %u %u %u %u\n", i/4,
                        pixels[i], pixels[i+1], pixels[i+2], pixels[i+3]);
                ok = false;
                break;
            }
        }
        SDL_UnmapGPUTransferBuffer(gpu, buffer);
    }
    if (cmd && !copy) SDL_CancelGPUCommandBuffer(cmd);
    if (fence) SDL_ReleaseGPUFence(gpu, fence);
    if (buffer) SDL_ReleaseGPUTransferBuffer(gpu, buffer);
    if (target) SDL_ReleaseGPUTexture(gpu, target);
    if (ok) printf("arm64 GPU %s, RGBA readback verified, audio %s, gamepad present %s, SPIRV-Cross and three decoders available\n",
           SDL_GetGPUDeviceDriver(gpu), SDL_GetCurrentAudioDriver(), SDL_HasGamepad() ? "yes" : "no");
    SDL_DestroyGPUDevice(gpu);
    SDL_Quit();
    return ok ? 0 : 1;
}
C
if [[ $# == 2 && $1 == --package ]]; then
    cp "$tmp/check" "$tmp/libSDL3.0.dylib" "$2/"
else
    "$tmp/check"
fi
