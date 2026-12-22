#ifdef __linux__
#define _GNU_SOURCE
#endif
#include "storage.h"
#include "notify.h"
#include "media.h"
#include "requests.h"
#include "state.h"

#ifdef __linux__
#include <sys/statvfs.h>
#endif

enum {
    STORAGE_INTERVAL_MS = 15 * 60 * 1000,
    STORAGE_SETTLE_MS = 5000,
    /* Files opened within the last hour survive automatic cleaning: they may be playing. */
    STORAGE_IMMUNITY_SECONDS = 3600,
    NO_LIMIT_SECONDS = 2000000000
};

static const int limit_steps[] = {256, 512, 1024, 2048, 5120, 10240, 20480, 0};
static const int age_steps[] = {0, 7, 30, 90};

static const char *kind_types[STORAGE_KINDS] = {
    "{\"@type\":\"fileTypePhoto\"},{\"@type\":\"fileTypePhotoStory\"}",
    "{\"@type\":\"fileTypeVideo\"},{\"@type\":\"fileTypeVideoNote\"},{\"@type\":\"fileTypeVideoStory\"}",
    "{\"@type\":\"fileTypeVoiceNote\"},{\"@type\":\"fileTypeAudio\"}",
    "{\"@type\":\"fileTypeSticker\"},{\"@type\":\"fileTypeAnimation\"}",
    "{\"@type\":\"fileTypeDocument\"}",
    "{\"@type\":\"fileTypeThumbnail\"},{\"@type\":\"fileTypeProfilePhoto\"},{\"@type\":\"fileTypeWallpaper\"},{\"@type\":\"fileTypeUnknown\"}"
};

static StorageKind kind_of(const char *type)
{
    char quoted[80];
    if (type == NULL) return STORAGE_OTHER;
    snprintf(quoted, sizeof(quoted), "\"%s\"", type);
    for (int kind = 0; kind < STORAGE_KINDS; ++kind)
        if (strstr(kind_types[kind], quoted) != NULL) return (StorageKind)kind;
    return STORAGE_OTHER;
}

int64_t storage_total(const App *app)
{
    int64_t total = 0;
    for (int kind = 0; kind < STORAGE_KINDS; ++kind) total += app->storage_bytes[kind];
    return total;
}

const char *storage_size_text(int64_t bytes, char *buffer, size_t capacity)
{
    const double megabytes = (double)bytes / (1024.0 * 1024.0);
    if (megabytes >= 1024.0) snprintf(buffer, capacity, "%.1f GB", megabytes / 1024.0);
    else if (megabytes >= 10.0 || bytes == 0) snprintf(buffer, capacity, "%.0f MB", megabytes);
    else snprintf(buffer, capacity, "%.1f MB", megabytes);
    return buffer;
}

int64_t storage_free_mb(void)
{
#ifdef __linux__
    struct statvfs disk;
    const char *home = getenv("HOME");
    if (home != NULL && statvfs(home, &disk) == 0) return (int64_t)((uint64_t)disk.f_bavail * disk.f_frsize / (1024U * 1024U));
#endif
    return -1;
}

void storage_refresh(App *app)
{
    if (app->storage_pending) return;
    app->storage_pending = true;
    send_request(app, "{\"@type\":\"getStorageStatistics\",\"@extra\":\"storage:stats\",\"chat_limit\":0}");
}

void storage_start(App *app)
{
    app->storage_checked_tick = SDL_GetTicks();
    storage_refresh(app);
}

/* Every limit is spelled out: TDLib reads -1 as "use my defaults", which delete after 30 days. */
static void optimize(App *app, int64_t size, int age_seconds, int count, int immunity, const char *types, const char *excluded, const char *extra)
{
    char request[1800];
    app->storage_pending = true;
    snprintf(request, sizeof(request),
             "{\"@type\":\"optimizeStorage\",\"@extra\":\"%s\",\"size\":%lld,\"ttl\":%d,\"count\":%d,\"immunity_delay\":%d,"
             "\"file_types\":[%s],\"chat_ids\":[],\"exclude_chat_ids\":[%s],\"return_deleted_file_statistics\":false,\"chat_limit\":0}",
             extra, (long long)size, age_seconds, count, immunity, types, excluded);
    send_request(app, request);
}

static void enforce(App *app)
{
    if (app->storage_changed) return; /* still being chosen */
    const int64_t limit = (int64_t)app->storage_limit_mb * 1024 * 1024;
    const bool over = limit > 0 && storage_total(app) > limit;
    /* Old files are looked for once per run and then with every regular check. */
    if (!over && !(app->storage_max_age_days > 0 && app->storage_age_due)) return;
    app->storage_age_due = false;
    char excluded[80] = "";
    if (app->active_chat_id != 0 && app->audio != NULL && app->audio_chat_id != app->active_chat_id)
        snprintf(excluded, sizeof(excluded), "%lld,%lld", (long long)app->active_chat_id, (long long)app->audio_chat_id);
    else if (app->active_chat_id != 0) snprintf(excluded, sizeof(excluded), "%lld", (long long)app->active_chat_id);
    char types[900] = "";
    size_t used = 0U;
    for (int kind = 0; kind < STORAGE_OTHER; ++kind)
        used += (size_t)snprintf(types + used, sizeof(types) - used, "%s%s", kind > 0 ? "," : "", kind_types[kind]);
    /* The kinds listed share the limit with thumbnails and avatars, which are never cleaned by themselves. */
    int64_t target = limit > 0 ? limit / 10 * 9 - app->storage_bytes[STORAGE_OTHER] : INT64_C(1) << 50;
    if (!over && limit > 0) target = limit;
    optimize(app, SDL_max(target, 0), app->storage_max_age_days > 0 ? app->storage_max_age_days * 86400 : NO_LIMIT_SECONDS,
             NO_LIMIT_SECONDS, STORAGE_IMMUNITY_SECONDS, types, excluded, "storage:auto");
}

bool storage_response(App *app, const JsonValue *root, const char *extra)
{
    if (extra == NULL || strncmp(extra, "storage:", 8U) != 0) return false;
    const char *type = json_string(json_get(root, "@type"));
    app->storage_pending = false;
    if (type == NULL || strcmp(type, "storageStatistics") != 0) {
        if (strcmp(extra, "storage:clear") == 0) notify_error(app, "Couldn't clear the cache.");
        return true;
    }
    if (strcmp(extra, "storage:stats") != 0) {
        /* The answer to a cleaning describes only the files it looked at. */
        storage_refresh(app);
        app->storage_cleaned = true;
        return true;
    }
    memset(app->storage_bytes, 0, sizeof(app->storage_bytes));
    const JsonValue *chats = json_get(root, "by_chat");
    const JsonValue *chat;
    for (size_t i = 0U; (chat = json_at(chats, i)) != NULL; ++i) {
        const JsonValue *types = json_get(chat, "by_file_type");
        const JsonValue *entry;
        for (size_t j = 0U; (entry = json_at(types, j)) != NULL; ++j)
            app->storage_bytes[kind_of(json_string(json_get(json_get(entry, "file_type"), "@type")))] += json_integer(json_get(entry, "size"), 0);
    }
    app->storage_known = true;
    app->storage_free = storage_free_mb();
    /* Once per check: files in use can keep the total above the limit. */
    if (!app->storage_cleaned) enforce(app);
    app->storage_cleaned = false;
    return true;
}

void storage_frame(App *app)
{
    if (!app->authenticated || app->demo_mode) return;
    const uint64_t now = SDL_GetTicks();
    if (app->storage_changed) {
        if (app->settings_open && app->settings_page == 6) return;
        app->storage_changed = false;
        app->storage_checked_tick = 0U;
    }
    if (app->storage_checked_tick == 0U) {
        app->storage_age_due = true;
        storage_start(app);
        return;
    }
    const bool downloaded = app->storage_downloaded > INT64_C(20) * 1024 * 1024 && now - app->storage_checked_tick > STORAGE_SETTLE_MS;
    if (!downloaded && now - app->storage_checked_tick < STORAGE_INTERVAL_MS) return;
    if (!downloaded) app->storage_age_due = true;
    app->storage_downloaded = 0;
    storage_start(app);
}

void storage_clear(App *app, int kind)
{
    char types[900] = "";
    if (kind < STORAGE_KINDS) copy_text(types, sizeof(types), kind_types[kind]);
    else {
        size_t used = 0U;
        for (int i = 0; i < STORAGE_KINDS; ++i)
            used += (size_t)snprintf(types + used, sizeof(types) - used, "%s%s", i > 0 ? "," : "", kind_types[i]);
    }
    if (kind == STORAGE_OTHER || kind == STORAGE_KINDS) media_clear_frames(app);
    optimize(app, 0, 0, 0, 0, types, "", "storage:clear");
}

static int free_limit(const App *app)
{
    /* What is already in use counts as room, since the cache may keep it. */
    if (app->storage_free < 0) return 1 << 30;
    return (int)SDL_clamp(app->storage_free + storage_total(app) / (1024 * 1024), 256, 1 << 30);
}

void storage_step_limit(App *app, int direction)
{
    const int count = (int)SDL_arraysize(limit_steps);
    int index = 0;
    while (index < count - 1 && limit_steps[index] < app->storage_limit_mb) ++index;
    if (app->storage_limit_mb == 0) index = count - 1;
    const bool exact = limit_steps[index] == app->storage_limit_mb;
    if (exact || direction < 0) index = (index + (direction < 0 ? count - 1 : 1)) % count;
    app->storage_limit_mb = limit_steps[index];
    app->storage_typed = 0;
    app->storage_changed = true;
}

void storage_step_age(App *app, int direction)
{
    const int count = (int)SDL_arraysize(age_steps);
    int index = 0;
    while (index < count - 1 && age_steps[index] != app->storage_max_age_days) ++index;
    app->storage_max_age_days = age_steps[(index + (direction < 0 ? count - 1 : 1)) % count];
    app->storage_changed = true;
}

/* Typing a number on the limit row sets it in megabytes. */
bool storage_digit(App *app, SDL_Keycode key)
{
    if (key == SDLK_BACKSPACE && app->storage_typed > 0) app->storage_typed /= 10;
    else if (key >= SDLK_0 && key <= SDLK_9 && app->storage_typed < 10000000) app->storage_typed = app->storage_typed * 10 + (int)(key - SDLK_0);
    else return false;
    return true;
}

bool storage_finish_typing(App *app)
{
    if (app->storage_typed <= 0) return false;
    app->storage_limit_mb = SDL_clamp(app->storage_typed, 64, free_limit(app));
    app->storage_typed = 0;
    app->storage_changed = true;
    return true;
}

const char *storage_limit_text(const App *app, char *buffer, size_t capacity)
{
    if (app->storage_typed > 0) snprintf(buffer, capacity, "%d_ MB \xC2\xB7 Enter to set", app->storage_typed);
    else if (app->storage_limit_mb == 0) copy_text(buffer, capacity, "No limit");
    else if (app->storage_limit_mb % 1024 == 0) snprintf(buffer, capacity, "%d GB", app->storage_limit_mb / 1024);
    else snprintf(buffer, capacity, "%d MB", app->storage_limit_mb);
    const int64_t excess = storage_total(app) - (int64_t)app->storage_limit_mb * 1024 * 1024;
    if (app->storage_changed && app->storage_typed == 0 && app->storage_limit_mb > 0 && excess > 0) {
        char freed[32];
        const size_t used = strlen(buffer);
        snprintf(buffer + used, capacity - used, " \xC2\xB7 deletes %s when you leave", storage_size_text(excess, freed, sizeof(freed)));
    }
    return buffer;
}

const char *storage_age_text(const App *app)
{
    if (app->storage_max_age_days == 7) return "1 week";
    if (app->storage_max_age_days == 30) return "1 month";
    return app->storage_max_age_days == 90 ? "3 months" : "Never";
}
