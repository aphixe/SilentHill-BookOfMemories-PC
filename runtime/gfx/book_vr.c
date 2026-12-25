#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "book_vr.h"
#include "book_vr_shared.h"

static BookVrShared *shared;
static HANDLE lock;
static INIT_ONCE init_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK connect_viewer(PINIT_ONCE once, PVOID param, PVOID *context) {
    const char *name = getenv(BOOK_VR_ENV);
    if (!name || !*name || strlen(name) >= 100) return TRUE;
    HANDLE mapping = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, name);
    if (!mapping) return TRUE;
    BookVrShared *view = MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(*view));
    CloseHandle(mapping);
    if (!view) return TRUE;
    char mutex_name[110];
    snprintf(mutex_name, sizeof mutex_name, "%s.lock", name);
    lock = OpenMutexA(SYNCHRONIZE | MUTEX_MODIFY_STATE, FALSE, mutex_name);
    if (lock && view->version == BOOK_VR_VERSION) shared = view;
    else {
        if (lock) CloseHandle(lock);
        UnmapViewOfFile(view);
    }
    return TRUE;
}

static LONG read_flag(volatile LONG *value) { return InterlockedCompareExchange(value, 0, 0); }

int book_vr_active(void) {
    InitOnceExecuteOnce(&init_once, connect_viewer, NULL, NULL);
    return shared && read_flag(&shared->alive);
}

static int try_lock(void) {
    const DWORD status = WaitForSingleObject(lock, 0);
    return status == WAIT_OBJECT_0 || status == WAIT_ABANDONED;
}

int book_vr_key(int key, int down, int repeat) {
    if (!book_vr_active() || !down) return 0;
    int open = read_flag(&shared->menu_open);
    if (key != SDL_SCANCODE_GRAVE &&
        !(open && (key == SDL_SCANCODE_UP || key == SDL_SCANCODE_DOWN ||
                   key == SDL_SCANCODE_LEFT || key == SDL_SCANCODE_RIGHT ||
                   key == SDL_SCANCODE_ESCAPE || key == SDL_SCANCODE_HOME))) return 0;
    if (!repeat || key == SDL_SCANCODE_LEFT || key == SDL_SCANCODE_RIGHT) {
        LONG write = read_flag(&shared->key_write);
        LONG next = (write + 1) % 32;
        if (next != read_flag(&shared->key_read)) {
            shared->keys[write] = key;
            InterlockedExchange(&shared->key_write, next);
            /* Reserve the arrows immediately when the menu opens. */
            if (key == SDL_SCANCODE_GRAVE && !repeat)
                InterlockedExchange(&shared->menu_open, !open);
        }
    }
    return 1;
}

int book_vr_look(float look[5]) {
    static float last[5];
    static uint64_t sampled;
    if (!book_vr_active()) return 0;
    if (try_lock()) {
        sampled = shared->look_time;
        memcpy(last, shared->look, sizeof last);
        ReleaseMutex(lock);
    }
    if (!sampled || GetTickCount64() - sampled > 250) return 0;
    memcpy(look, last, sizeof last);
    InterlockedExchange(&shared->tracking_applied, 1);
    return 1;
}


/* Right-eye attachments live alongside the original render targets. The GPU
 * renderer owns this table under its lock and retires entries with their source.
 * Saved render targets from earlier frames are shared until this frame writes
 * eye-dependent pixels to them. */
typedef struct VrTexture {
    struct VrTexture *next;
    SDL_GPUTexture *left, *right;
    SDL_GPUTextureCreateInfo info;
    uint32_t generation;
    int valid;
} VrTexture;
static VrTexture *textures[128];
static uint32_t render_generation = 1;
static LONG projection_bits;
static float eye_offset;
static int stereo_prepared;

static unsigned bucket(SDL_GPUTexture *texture) {
    return (unsigned)(((uintptr_t)texture >> 5) ^ ((uintptr_t)texture >> 12)) & 127u;
}

static VrTexture *find_texture(SDL_GPUTexture *texture) {
    for (VrTexture *entry = textures[bucket(texture)]; entry; entry = entry->next)
        if (entry->left == texture) return entry;
    return NULL;
}

SDL_GPUTexture *book_vr_create_texture(SDL_GPUDevice *gpu, const SDL_GPUTextureCreateInfo *info) {
    SDL_GPUTexture *texture = SDL_CreateGPUTexture(gpu, info);
    if (texture && info->type == SDL_GPU_TEXTURETYPE_2D && info->num_levels == 1 && book_vr_active()) {
        VrTexture *entry = calloc(1, sizeof *entry);
        if (entry) {
            entry->left = texture;
            entry->info = *info;
            entry->info.props = 0;
            const unsigned i = bucket(texture);
            entry->next = textures[i];
            textures[i] = entry;
        }
    }
    return texture;
}

void book_vr_release_texture(SDL_GPUDevice *gpu, SDL_GPUTexture *texture) {
    for (VrTexture **link = &textures[bucket(texture)]; *link; link = &(*link)->next) {
        VrTexture *entry = *link;
        if (entry->left != texture) continue;
        *link = entry->next;
        if (entry->right) SDL_ReleaseGPUTexture(gpu, entry->right);
        free(entry);
        break;
    }
    SDL_ReleaseGPUTexture(gpu, texture);
}

void book_vr_set_projection(float horizontal) {
    if (horizontal < .3f || horizontal > 4.f || !book_vr_active()) return;
    LONG bits;
    memcpy(&bits, &horizontal, sizeof bits);
    InterlockedExchange(&projection_bits, bits);
}

void book_vr_frame_queued(void) {
    ++render_generation;
    stereo_prepared = 0;
}

float book_vr_eye_offset(void) {
    if (!stereo_prepared) {
        stereo_prepared = 1;
        const LONG bits = read_flag(&projection_bits);
        float projection;
        memcpy(&projection, &bits, sizeof projection);
        const LONG separation = book_vr_active() ? read_flag(&shared->eye_separation_tenths_mm) : 0;
        const float horizontal = projection > 0 ? projection : 1.f;
        eye_offset = -horizontal * (float)separation * .0001f;
    }
    return eye_offset;
}

SDL_GPUTexture *book_vr_right_input(SDL_GPUTexture *texture) {
    VrTexture *entry = find_texture(texture);
    return entry && entry->valid && entry->generation == render_generation ? entry->right : NULL;
}

SDL_GPUTexture *book_vr_right_target(SDL_GPUDevice *gpu, SDL_GPUCommandBuffer *cmd,
                                     SDL_GPUTexture *texture, int load) {
    VrTexture *entry = find_texture(texture);
    if (!entry) return NULL;
    if (entry->valid && entry->generation == render_generation) return entry->right;
    if (!entry->right) {
        entry->right = SDL_CreateGPUTexture(gpu, &entry->info);
        if (!entry->right) return NULL;
    }
    if (load) {
        SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(cmd);
        const SDL_GPUTextureLocation src = { .texture = texture }, dst = { .texture = entry->right };
        SDL_CopyGPUTextureToTexture(pass, &src, &dst, entry->info.width, entry->info.height, 1, false);
        SDL_EndGPUCopyPass(pass);
    }
    entry->generation = render_generation;
    entry->valid = 1;
    return entry->right;
}

void book_vr_texture_written(SDL_GPUTexture *texture) {
    VrTexture *entry = find_texture(texture);
    if (entry) entry->valid = 0;
}

static SDL_GPUTexture *scaled_color[2];
static int capture_failed;
static uint32_t serial;
enum { TRANSFER_BYTES = BOOK_VR_PIXELS * 4 };
typedef struct Pending {
    SDL_GPUTransferBuffer *transfer;
    SDL_GPUFence *fence;
    unsigned stereo;
    uint32_t serial;
} Pending;
static Pending pending[3];

static SDL_GPUTexture *make_scaled_texture(SDL_GPUDevice *gpu) {
    const SDL_GPUTextureCreateInfo ci = {
        .type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
        .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER,
        .width = BOOK_VR_WIDTH, .height = BOOK_VR_HEIGHT,
        .layer_count_or_depth = 1, .num_levels = 1, .sample_count = SDL_GPU_SAMPLECOUNT_1
    };
    return SDL_CreateGPUTexture(gpu, &ci);
}

static void publish_ready(SDL_GPUDevice *gpu) {
    Pending *latest = NULL;
    for (int i = 0; i < 3; ++i) {
        Pending *p = &pending[i];
        if (!p->fence || !SDL_QueryGPUFence(gpu, p->fence)) continue;
        SDL_ReleaseGPUFence(gpu, p->fence);
        p->fence = NULL;
        if (!latest || p->serial > latest->serial) latest = p;
    }
    if (!latest || !try_lock()) return;
    const unsigned char *data = SDL_MapGPUTransferBuffer(gpu, latest->transfer, false);
    if (data && latest->serial > shared->frame.serial) {
        memcpy(shared->frame.rgba, data, TRANSFER_BYTES);
        if (latest->stereo) memcpy(shared->frame.right_rgba, data + TRANSFER_BYTES, TRANSFER_BYTES);
        shared->frame.has_right_eye = latest->stereo;
        shared->frame.serial = latest->serial;
    }
    if (data) SDL_UnmapGPUTransferBuffer(gpu, latest->transfer);
    ReleaseMutex(lock);
}

void book_vr_present(SDL_GPUDevice *gpu, SDL_GPUTexture *color, unsigned w, unsigned h) {
    if (capture_failed) return;
    publish_ready(gpu);
    Pending *slot = NULL;
    for (int i = 0; i < 3; ++i) {
        if (!pending[i].fence) { slot = &pending[i]; break; }
    }
    if (!slot) return;
    if (!slot->transfer) {
        const SDL_GPUTransferBufferCreateInfo ci = { SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, 2 * TRANSFER_BYTES };
        slot->transfer = SDL_CreateGPUTransferBuffer(gpu, &ci);
    }
    VrTexture *entry = find_texture(color);
    const int stereo = entry && entry->valid;
    SDL_GPUTexture *eyes[2] = { color, stereo ? entry->right : NULL };
    const int scale = w != BOOK_VR_WIDTH || h != BOOK_VR_HEIGHT;
    for (int eye = 0; scale && eye <= stereo; ++eye) {
        if (!scaled_color[eye]) scaled_color[eye] = make_scaled_texture(gpu);
    }
    if (!slot->transfer || (scale && (!scaled_color[0] || (stereo && !scaled_color[1])))) {
        fprintf(stderr, "Book VR: frame transfer unavailable (%s)\n", SDL_GetError());
        capture_failed = 1;
        return;
    }
    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(gpu);
    if (!cmd) return;
    for (int eye = 0; scale && eye <= stereo; ++eye) {
        const SDL_GPUBlitInfo bi = {
            .source = { .texture = eyes[eye], .w = w, .h = h },
            .destination = { .texture = scaled_color[eye], .w = BOOK_VR_WIDTH, .h = BOOK_VR_HEIGHT },
            .load_op = SDL_GPU_LOADOP_DONT_CARE, .filter = SDL_GPU_FILTER_LINEAR
        };
        SDL_BlitGPUTexture(cmd, &bi);
        eyes[eye] = scaled_color[eye];
    }
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
    for (int eye = 0; eye <= stereo; ++eye) {
        const SDL_GPUTextureRegion src = { .texture = eyes[eye], .w = BOOK_VR_WIDTH, .h = BOOK_VR_HEIGHT, .d = 1 };
        const SDL_GPUTextureTransferInfo dst = { .transfer_buffer = slot->transfer, .offset = eye * TRANSFER_BYTES,
            .pixels_per_row = BOOK_VR_WIDTH, .rows_per_layer = BOOK_VR_HEIGHT };
        SDL_DownloadFromGPUTexture(copy, &src, &dst);
    }
    SDL_EndGPUCopyPass(copy);
    slot->fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    slot->stereo = stereo;
    slot->serial = ++serial;
}

/* The window thread builds the touch markers and host menu after the game
 * submits its eyes. Transfer them independently so F10 can still update
 * while the guest renderer is paused. Each readback shares its window fence. */
typedef struct {
    SDL_GPUTransferBuffer *transfer;
    uint32_t serial, linear_color;
} UiPending;
static UiPending ui_pending[3];
static SDL_GPUTexture *ui_target, *ui_scaled;
static SDL_GPUTextureFormat ui_format;
static unsigned ui_width, ui_height;
static uint32_t ui_serial;
static int ui_has_overlay;

SDL_GPUTexture *book_vr_ui_target(SDL_GPUDevice *gpu, SDL_GPUTextureFormat format, unsigned w, unsigned h) {
    if (!book_vr_active() || !w || !h || format == SDL_GPU_TEXTUREFORMAT_INVALID) return NULL;
    if (ui_target && (w != ui_width || h != ui_height || format != ui_format)) {
        SDL_ReleaseGPUTexture(gpu, ui_target);
        ui_target = NULL;
    }
    if (!ui_target) {
        const SDL_GPUTextureCreateInfo info = {
            .type = SDL_GPU_TEXTURETYPE_2D, .format = format,
            .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER,
            .width = w, .height = h, .layer_count_or_depth = 1, .num_levels = 1,
            .sample_count = SDL_GPU_SAMPLECOUNT_1
        };
        ui_target = SDL_CreateGPUTexture(gpu, &info);
        ui_width = w;
        ui_height = h;
        ui_format = format;
    }
    return ui_target;
}

void book_vr_ui_capture(SDL_GPUDevice *gpu, SDL_GPUCommandBuffer *cmd, unsigned slot,
                        SDL_GPUTexture *overlay, SDL_Rect src, SDL_Rect dst) {
    UiPending *pending_ui = &ui_pending[slot];
    pending_ui->serial = 0;
    if (!book_vr_active()) return;
    if (!overlay || src.w <= 0 || src.h <= 0 || dst.w <= 0 || dst.h <= 0) {
        if (ui_has_overlay && try_lock()) {
            shared->overlay.visible = 0;
            shared->overlay.serial = ++ui_serial;
            ui_has_overlay = 0;
            ReleaseMutex(lock);
        }
        return;
    }
    if (!ui_scaled) ui_scaled = make_scaled_texture(gpu);
    if (!pending_ui->transfer) {
        const SDL_GPUTransferBufferCreateInfo info = { SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, TRANSFER_BYTES };
        pending_ui->transfer = SDL_CreateGPUTransferBuffer(gpu, &info);
    }
    if (!ui_scaled || !pending_ui->transfer) return;
    const SDL_GPUBlitInfo blit = {
        .source = { .texture = overlay, .x = src.x, .y = src.y, .w = src.w, .h = src.h },
        .destination = { .texture = ui_scaled, .x = dst.x, .y = dst.y, .w = dst.w, .h = dst.h },
        .load_op = SDL_GPU_LOADOP_CLEAR, .filter = SDL_GPU_FILTER_LINEAR
    };
    SDL_BlitGPUTexture(cmd, &blit);
    SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(cmd);
    const SDL_GPUTextureRegion region = { .texture = ui_scaled, .w = BOOK_VR_WIDTH, .h = BOOK_VR_HEIGHT, .d = 1 };
    const SDL_GPUTextureTransferInfo transfer = { .transfer_buffer = pending_ui->transfer,
        .pixels_per_row = BOOK_VR_WIDTH, .rows_per_layer = BOOK_VR_HEIGHT };
    SDL_DownloadFromGPUTexture(pass, &region, &transfer);
    SDL_EndGPUCopyPass(pass);
    pending_ui->linear_color = ui_format == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB ||
                               ui_format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB;
    pending_ui->serial = ++ui_serial;
    ui_has_overlay = 1;
}

void book_vr_ui_complete(SDL_GPUDevice *gpu, unsigned slot) {
    UiPending *pending_ui = &ui_pending[slot];
    const uint32_t completed = pending_ui->serial;
    pending_ui->serial = 0;
    if (!completed || !book_vr_active() || !try_lock()) return;
    if (completed > shared->overlay.serial) {
        const void *data = SDL_MapGPUTransferBuffer(gpu, pending_ui->transfer, false);
        if (data) {
            memcpy(shared->overlay.rgba, data, TRANSFER_BYTES);
            SDL_UnmapGPUTransferBuffer(gpu, pending_ui->transfer);
            shared->overlay.linear_color = pending_ui->linear_color;
            shared->overlay.visible = 1;
            shared->overlay.serial = completed;
        }
    }
    ReleaseMutex(lock);
}
#endif
