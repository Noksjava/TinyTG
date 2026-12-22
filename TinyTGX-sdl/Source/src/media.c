#include "media.h"
#include "notify.h"
#include "clip.h"
#include "playback.h"
#include "requests.h"
#include "state.h"

enum {
    MEDIA_MAX_ATTEMPTS = 3,
    MEDIA_ACTIVE_LIMIT = 4,
    MEDIA_DECODES_PER_FRAME = 3,
    MEDIA_CANCEL_FRAMES = 180,
    MEDIA_STALL_MS = 30000
};

static const Uint64 retry_delays[MEDIA_MAX_ATTEMPTS] = {2000U, 8000U, 30000U};

void media_init(App *app)
{
    if (app->performance.cache_mb == 0) performance_defaults(&app->performance);
    size_t megabytes = 0U;
    const char *configured = getenv("TINYTG_MEDIA_CACHE_MB");
    if (configured != NULL && configured[0] != '\0') {
        const long value = strtol(configured, NULL, 10);
        if (value > 0L) megabytes = (size_t)value;
    } else megabytes = (size_t)app->performance.cache_mb;
    if (megabytes < 8U) megabytes = 8U;
    if (megabytes > 512U) megabytes = 512U;
    app->media_budget = megabytes * 1024U * 1024U;
}

static void destroy_entry(App *app, size_t index)
{
    MediaEntry *entry = &app->media[index];
    if (entry->texture != NULL) SDL_DestroyTexture(entry->texture);
    app->media_bytes -= entry->bytes <= app->media_bytes ? entry->bytes : app->media_bytes;
    app->media[index] = app->media[app->media_count - 1U];
    --app->media_count;
}

void media_shutdown(App *app)
{
    if (app->frame_thread != NULL) SDL_WaitThread(app->frame_thread, NULL);
    app->frame_thread = NULL;
    while (app->media_count > 0U) destroy_entry(app, app->media_count - 1U);
    app->media_bytes = 0U;
    app->download_count = 0U;
}

static Download *find_download(App *app, int file_id, bool create)
{
    if (file_id <= 0) return NULL;
    for (size_t i = 0U; i < app->download_count; ++i)
        if (app->downloads[i].file_id == file_id) return &app->downloads[i];
    if (!create) return NULL;
    Download *slot = NULL;
    if (app->download_count < DOWNLOAD_SLOTS) slot = &app->downloads[app->download_count++];
    else {
        for (size_t i = 0U; i < app->download_count; ++i) {
            Download *candidate = &app->downloads[i];
            if (candidate->state == DOWNLOAD_ACTIVE || candidate->user) continue;
            if (slot == NULL || app->frame_counter - candidate->wanted_frame > app->frame_counter - slot->wanted_frame)
                slot = candidate;
        }
        if (slot == NULL) return NULL;
    }
    memset(slot, 0, sizeof(*slot));
    slot->file_id = file_id;
    slot->wanted_frame = app->frame_counter - MEDIA_CANCEL_FRAMES - 1U;
    return slot;
}

static void record_failure(App *app, Download *download, bool permanent)
{
    download->attempts = permanent ? MEDIA_MAX_ATTEMPTS : download->attempts + 1U;
    if (download->attempts >= MEDIA_MAX_ATTEMPTS) {
        download->state = DOWNLOAD_FAILED;
        /* Only for files someone opened: pictures that load by themselves say so in their card. */
        if (download->user) notify_error_retry(app, "The download failed.", RETRY_DOWNLOAD, 0, download->file_id);
        download->user = false;
        return;
    }
    download->state = DOWNLOAD_IDLE;
    download->retry_tick = SDL_GetTicks() + retry_delays[download->attempts - 1U];
}

static void cancel_download(App *app, Download *download)
{
    char request[160];
    snprintf(request, sizeof(request),
             "{\"@type\":\"cancelDownloadFile\",\"file_id\":%d,\"only_if_pending\":false}", download->file_id);
    send_request(app, request);
    download->state = DOWNLOAD_IDLE;
}

static void start_download(App *app, Download *download)
{
    char request[224];
    snprintf(request, sizeof(request),
             "{\"@type\":\"downloadFile\",\"file_id\":%d,\"priority\":%d,\"offset\":0,\"limit\":0,"
             "\"synchronous\":false,\"@extra\":\"media:%d\"}",
             download->file_id, download->priority > 0 ? download->priority : 1, download->file_id);
    send_request(app, request);
    download->state = DOWNLOAD_ACTIVE;
    download->requested_tick = SDL_GetTicks();
    download->progress_tick = download->requested_tick;
}

void media_want(App *app, int file_id, int priority)
{
    Download *download = find_download(app, file_id, true);
    if (download == NULL) return;
    if (download->wanted_frame != app->frame_counter || priority > download->priority) download->priority = priority;
    download->wanted_frame = app->frame_counter;
}

void media_request(App *app, int file_id, int priority, bool user)
{
    Download *download = find_download(app, file_id, true);
    if (download == NULL) return;
    media_want(app, file_id, priority);
    if (!user) return;
    download->user = true;
    if (download->state == DOWNLOAD_FAILED) {
        download->state = DOWNLOAD_IDLE;
        download->attempts = 0U;
        download->retry_tick = 0U;
        download->decode_failed = false;
    }
    if (download->state == DOWNLOAD_IDLE && SDL_GetTicks() >= download->retry_tick) start_download(app, download);
}

void media_retry(App *app, int file_id)
{
    Download *download = find_download(app, file_id, true);
    if (download == NULL) return;
    if (download->state == DOWNLOAD_ACTIVE) return;
    download->state = DOWNLOAD_IDLE;
    download->attempts = 0U;
    download->retry_tick = 0U;
    download->decode_failed = false;
    download->path[0] = '\0';
    media_request(app, file_id, MEDIA_PRIORITY_USER, true);
}

void media_file_update(App *app, const JsonValue *file)
{
    const int file_id = (int)json_integer(json_get(file, "id"), 0);
    if (file_id <= 0) return;
    const JsonValue *local = json_get(file, "local");
    const char *path = json_string(json_get(local, "path"));
    const bool complete = json_true(json_get(local, "is_downloading_completed"));
    const bool active = json_true(json_get(local, "is_downloading_active"));
    const bool possible = json_get(local, "can_be_downloaded") == NULL || json_true(json_get(local, "can_be_downloaded"));
    Download *download = find_download(app, file_id, complete && path != NULL && path[0] != '\0');
    if (download == NULL) return;
    int64_t total = json_integer(json_get(file, "size"), 0);
    if (total <= 0) total = json_integer(json_get(file, "expected_size"), 0);
    const int64_t received = json_integer(json_get(local, "downloaded_prefix_size"), download->received);
    if (total > 0) download->total = total;
    if (received > download->received) download->progress_tick = SDL_GetTicks();
    download->received = received;
    if (complete && path != NULL && path[0] != '\0') {
        if (download->state != DOWNLOAD_DONE || strcmp(download->path, path) != 0) download->decode_failed = false;
        if (download->state == DOWNLOAD_ACTIVE) app->storage_downloaded += download->total;
        copy_text(download->path, sizeof(download->path), path);
        download->state = DOWNLOAD_DONE;
        download->received = download->total;
        return;
    }
    if (download->state == DOWNLOAD_DONE) {
        download->state = DOWNLOAD_IDLE;
        download->path[0] = '\0';
    }
    if (download->state == DOWNLOAD_ACTIVE && !active && SDL_GetTicks() - download->requested_tick > 1000U)
        record_failure(app, download, !possible);
    else if (!possible && download->state != DOWNLOAD_DONE) record_failure(app, download, true);
}

void media_download_error(App *app, int file_id)
{
    Download *download = find_download(app, file_id, false);
    if (download == NULL || download->state == DOWNLOAD_DONE) return;
    record_failure(app, download, false);
}

static size_t least_recent_entry(const App *app, bool include_current)
{
    size_t best = app->media_count;
    for (size_t i = 0U; i < app->media_count; ++i) {
        const MediaEntry *entry = &app->media[i];
        if (entry->permanent) continue;
        if (!include_current && entry->last_used == app->frame_counter) continue;
        if (best == app->media_count ||
            app->frame_counter - entry->last_used > app->frame_counter - app->media[best].last_used)
            best = i;
    }
    return best;
}

static MediaEntry *insert_entry(App *app, int file_id, int edge, SDL_Texture *texture, float width, float height,
                                size_t bytes, bool permanent)
{
    if (app->media_count == MEDIA_SLOTS) {
        const size_t victim = least_recent_entry(app, true);
        if (victim == app->media_count) {
            SDL_DestroyTexture(texture);
            return NULL;
        }
        destroy_entry(app, victim);
    }
    MediaEntry *entry = &app->media[app->media_count++];
    entry->file_id = file_id;
    entry->edge = edge;
    entry->texture = texture;
    entry->width = width;
    entry->height = height;
    entry->bytes = bytes;
    entry->last_used = app->frame_counter;
    entry->permanent = permanent;
    app->media_bytes += bytes;
    return entry;
}

static SDL_Texture *decode_texture(App *app, const char *path, int edge, float *width, float *height, size_t *bytes)
{
    SDL_Surface *surface = IMG_Load(path);
    if (surface == NULL) return NULL;
    *width = (float)surface->w;
    *height = (float)surface->h;
    const int renderer_limit = (int)SDL_GetNumberProperty(SDL_GetRendererProperties(app->renderer),
                                                          SDL_PROP_RENDERER_MAX_TEXTURE_SIZE_NUMBER, 4096);
    int limit = edge;
    if (renderer_limit > 0 && renderer_limit < limit) limit = renderer_limit;
    const int longest = surface->w > surface->h ? surface->w : surface->h;
    if (longest > limit && longest > 0) {
        const float scale = (float)limit / (float)longest;
        int scaled_w = (int)((float)surface->w * scale);
        int scaled_h = (int)((float)surface->h * scale);
        if (scaled_w < 1) scaled_w = 1;
        if (scaled_h < 1) scaled_h = 1;
        SDL_Surface *scaled = SDL_ScaleSurface(surface, scaled_w, scaled_h, SDL_SCALEMODE_LINEAR);
        if (scaled != NULL) {
            SDL_DestroySurface(surface);
            surface = scaled;
        }
    }
    ++app->frames.current_uploads;
    SDL_Texture *texture = SDL_CreateTextureFromSurface(app->renderer, surface);
    *bytes = (size_t)surface->w * (size_t)surface->h * 4U;
    SDL_DestroySurface(surface);
    if (texture == NULL) return NULL;
    (void)SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    (void)SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
    return texture;
}

SDL_Texture *media_texture(App *app, int file_id, int edge, int priority, float *width, float *height)
{
    if (file_id <= 0) return NULL;
    for (size_t i = 0U; i < app->media_count; ++i) {
        MediaEntry *entry = &app->media[i];
        if (entry->file_id != file_id || (entry->edge != edge && !entry->permanent)) continue;
        entry->last_used = app->frame_counter;
        if (width != NULL) *width = entry->width;
        if (height != NULL) *height = entry->height;
        return entry->texture;
    }
    Download *download = find_download(app, file_id, true);
    if (download == NULL) return NULL;
    if (download->state != DOWNLOAD_DONE) {
        media_want(app, file_id, priority);
        return NULL;
    }
    download->wanted_frame = app->frame_counter;
    if (download->decode_failed || app->media_decodes >= MEDIA_DECODES_PER_FRAME) return NULL;
    ++app->media_decodes;
    float source_w = 0.0f;
    float source_h = 0.0f;
    size_t bytes = 0U;
    SDL_Texture *texture = decode_texture(app, download->path, edge, &source_w, &source_h, &bytes);
    if (texture == NULL) {
        download->decode_failed = true;
        download->state = DOWNLOAD_IDLE;
        download->path[0] = '\0';
        record_failure(app, download, false);
        return NULL;
    }
    MediaEntry *entry = insert_entry(app, file_id, edge, texture, source_w, source_h, bytes, false);
    if (entry == NULL) return NULL;
    if (width != NULL) *width = entry->width;
    if (height != NULL) *height = entry->height;
    return entry->texture;
}

void media_adopt(App *app, int file_id, SDL_Texture *texture)
{
    if (texture == NULL) return;
    float width = 0.0f;
    float height = 0.0f;
    (void)SDL_GetTextureSize(texture, &width, &height);
    (void)insert_entry(app, file_id, 0, texture, width, height, (size_t)(width * height * 4.0f), true);
    Download *download = find_download(app, file_id, true);
    if (download != NULL) download->state = DOWNLOAD_DONE;
}

static bool recently_wanted(const App *app, const Download *download)
{
    return app->frame_counter - download->wanted_frame <= 1U;
}

void media_frame_end(App *app)
{
    const Uint64 now = SDL_GetTicks();
    size_t active = 0U;
    for (size_t i = 0U; i < app->download_count; ++i) {
        Download *download = &app->downloads[i];
        if (download->state != DOWNLOAD_ACTIVE) continue;
        if (now - download->progress_tick > MEDIA_STALL_MS) {
            cancel_download(app, download);
            record_failure(app, download, false);
            continue;
        }
        if (!download->user && app->frame_counter - download->wanted_frame > MEDIA_CANCEL_FRAMES) {
            cancel_download(app, download);
            continue;
        }
        if (!download->user) ++active;
    }
    for (;;) {
        Download *best = NULL;
        for (size_t i = 0U; i < app->download_count; ++i) {
            Download *download = &app->downloads[i];
            if (download->state != DOWNLOAD_IDLE || now < download->retry_tick) continue;
            if (!download->user && (!recently_wanted(app, download) || active >= MEDIA_ACTIVE_LIMIT)) continue;
            if (best == NULL || download->user > best->user ||
                (download->user == best->user && download->priority > best->priority))
                best = download;
        }
        if (best == NULL) break;
        start_download(app, best);
        if (!best->user) ++active;
    }
    while (app->media_bytes > app->media_budget) {
        const size_t victim = least_recent_entry(app, false);
        if (victim == app->media_count) break;
        destroy_entry(app, victim);
    }
    app->media_decodes = 0U;
}

DownloadState media_state(App *app, int file_id)
{
    const Download *download = find_download(app, file_id, false);
    return download != NULL ? download->state : DOWNLOAD_IDLE;
}

float media_progress(App *app, int file_id)
{
    const Download *download = find_download(app, file_id, false);
    if (download == NULL) return 0.0f;
    if (download->state == DOWNLOAD_DONE) return 1.0f;
    if (download->total <= 0) return 0.0f;
    const float value = (float)download->received / (float)download->total;
    return value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value);
}

const char *media_path(App *app, int file_id)
{
    const Download *download = find_download(app, file_id, false);
    if (download == NULL || download->state != DOWNLOAD_DONE || download->path[0] == '\0') return NULL;
    return download->path;
}

size_t media_cache_bytes(const App *app)
{
    return app->media_bytes;
}

enum { EDGE_MINI = 1, EDGE_FRAME = 2 };

/* Pictures without a TDLib file are kept under the negated id of the file they show. */
static MediaEntry *extra_entry(App *app, int file_id, int edge)
{
    for (size_t i = 0U; i < app->media_count; ++i) {
        MediaEntry *entry = &app->media[i];
        if (entry->file_id != -file_id || entry->edge != edge) continue;
        entry->last_used = app->frame_counter;
        return entry;
    }
    return NULL;
}

static SDL_Texture *mini_texture(App *app, const Message *message, int file_id)
{
    if (message->mini_size == 0U) return NULL;
    MediaEntry *entry = extra_entry(app, file_id, EDGE_MINI);
    if (entry != NULL) return entry->texture;
    SDL_Surface *surface = IMG_Load_IO(SDL_IOFromConstMem(message->mini, message->mini_size), true);
    if (surface == NULL) return NULL;
    ++app->frames.current_uploads;
    SDL_Texture *texture = SDL_CreateTextureFromSurface(app->renderer, surface);
    const float w = (float)surface->w;
    const float h = (float)surface->h;
    SDL_DestroySurface(surface);
    if (texture == NULL) return NULL;
    (void)SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
    entry = insert_entry(app, -file_id, EDGE_MINI, texture, w, h, (size_t)(w * h * 4.0f), false);
    return entry != NULL ? entry->texture : NULL;
}

static int frame_worker(void *data)
{
    App *app = data;
    const bool saved = clip_save_frame(app->frame_source, app->frame_target, 320);
    (void)SDL_SetAtomicInt(&app->frame_state, saved ? 1 : -1);
    return 0;
}

static SDL_Texture *frame_texture(App *app, const Message *message)
{
    if (message->media_kind != MEDIA_VIDEO && message->media_kind != MEDIA_ANIMATION && message->media_kind != MEDIA_VIDEO_NOTE) return NULL;
    const int file_id = message->full_file_id;
    MediaEntry *entry = extra_entry(app, file_id, EDGE_FRAME);
    if (entry != NULL) return entry->texture;
    if (app->frame_thread != NULL) {
        const int state = SDL_GetAtomicInt(&app->frame_state);
        if (state == 0) return NULL;
        SDL_WaitThread(app->frame_thread, NULL);
        app->frame_thread = NULL;
        if (state < 0) app->frame_failed[app->frame_failed_count++ % SDL_arraysize(app->frame_failed)] = app->frame_file_id;
    }
    for (size_t i = 0U; i < SDL_arraysize(app->frame_failed); ++i)
        if (app->frame_failed[i] == file_id) return NULL;
    /* Any downloaded copy will do. */
    const char *path = media_path(app, file_id);
    for (size_t i = 0U; path == NULL && i < message->copy_count; ++i) path = media_path(app, message->copies[i].file_id);
    if (path == NULL || app->frames_path[0] == '\0' || app->media_decodes >= MEDIA_DECODES_PER_FRAME) return NULL;
    char target[1024];
    const Uint32 hash = SDL_crc32(0U, path, strlen(path));
    if (snprintf(target, sizeof(target), "%s%08x-%zu.png", app->frames_path, (unsigned)hash, strlen(path)) >= (int)sizeof(target)) return NULL;
    if (SDL_GetPathInfo(target, NULL)) {
        ++app->media_decodes;
        float w = 0.0f;
        float h = 0.0f;
        size_t bytes = 0U;
        SDL_Texture *texture = decode_texture(app, target, MEDIA_EDGE_CARD, &w, &h, &bytes);
        entry = texture != NULL ? insert_entry(app, -file_id, EDGE_FRAME, texture, w, h, bytes, false) : NULL;
        if (texture == NULL) app->frame_failed[app->frame_failed_count++ % SDL_arraysize(app->frame_failed)] = file_id;
        return entry != NULL ? entry->texture : NULL;
    }
    (void)SDL_CreateDirectory(app->frames_path);
    copy_text(app->frame_source, sizeof(app->frame_source), path);
    copy_text(app->frame_target, sizeof(app->frame_target), target);
    app->frame_file_id = file_id;
    (void)SDL_SetAtomicInt(&app->frame_state, 0);
    app->frame_thread = SDL_CreateThread(frame_worker, "tinytg-frame", app);
    return NULL;
}

SDL_Texture *media_card_texture(App *app, const Message *message, int edge, bool *sharp)
{
    SDL_Texture *texture = media_texture(app, message->file_id, edge, MEDIA_PRIORITY_CARD, NULL, NULL);
    if (texture == NULL && (message->file_id <= 0 || media_state(app, message->file_id) == DOWNLOAD_FAILED)) texture = frame_texture(app, message);
    if (sharp != NULL) *sharp = texture != NULL;
    return texture != NULL ? texture : mini_texture(app, message, message->full_file_id > 0 ? message->full_file_id : message->file_id);
}

static SDL_EnumerationResult SDLCALL remove_frame(void *data, const char *directory, const char *name)
{
    (void)data;
    char path[1200];
    const size_t length = strlen(name);
    if (length > 4U && strcmp(name + length - 4U, ".png") == 0 &&
        snprintf(path, sizeof(path), "%s%s", directory, name) < (int)sizeof(path)) (void)SDL_RemovePath(path);
    return SDL_ENUM_CONTINUE;
}

void media_clear_frames(App *app)
{
    if (app->frames_path[0] != '\0') (void)SDL_EnumerateDirectory(app->frames_path, remove_frame, NULL);
}
