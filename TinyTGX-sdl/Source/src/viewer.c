#include "viewer.h"
#include "frame_stats.h"
#include "notify.h"
#include "actions.h"
#include "media.h"
#include "playback.h"
#include "requests.h"
#include "state.h"

enum { CONTROLS_VISIBLE_MS = 3000 };

typedef struct SaveJob {
    char source[1024];
    char target[1200];
    SDL_AtomicInt state;
} SaveJob;

static SaveJob save_job;
static SDL_Thread *save_thread;
static char save_name[128]; /* for a save that waits for its download */

static const struct { SDL_Folder folder; const char *name; } folders[] = {
    {SDL_FOLDER_DOWNLOADS, "Downloads"}, {SDL_FOLDER_PICTURES, "Pictures"}, {SDL_FOLDER_VIDEOS, "Videos"},
    {SDL_FOLDER_DOCUMENTS, "Documents"}, {SDL_FOLDER_DESKTOP, "Desktop"}, {SDL_FOLDER_HOME, ""}
};

void viewer_touch(App *app)
{
    app->controls_tick = SDL_GetTicks();
}

bool viewer_controls_visible(const App *app, bool may_hide)
{
    const bool visible = !may_hide || app->video_dragging || SDL_GetTicks() - app->controls_tick < CONTROLS_VISIBLE_MS;
    if (may_hide && visible) frame_keep(app);
    return visible;
}

void viewer_toggle_fullscreen(App *app)
{
    app->viewer_fullscreen = !app->viewer_fullscreen;
    viewer_touch(app);
    if (app->window == NULL || app->demo_mode) return;
    if (app->viewer_fullscreen) {
        app->window_was_fullscreen = (SDL_GetWindowFlags(app->window) & SDL_WINDOW_FULLSCREEN) != 0U;
        if (!app->window_was_fullscreen) (void)SDL_SetWindowFullscreen(app->window, true);
    } else if (!app->window_was_fullscreen) (void)SDL_SetWindowFullscreen(app->window, false);
}

void viewer_leave_fullscreen(App *app)
{
    if (app->viewer_fullscreen) viewer_toggle_fullscreen(app);
}

const char *save_folder(const App *app, char *buffer, size_t capacity)
{
    const size_t index = (size_t)SDL_clamp(app->save_folder, 0, (int)SDL_arraysize(folders) - 1);
    const char *known = SDL_GetUserFolder(folders[index].folder);
    if (known != NULL) copy_text(buffer, capacity, known);
    else {
        /* Minimal systems don't define these folders, so use the usual names. */
        const char *home = SDL_GetUserFolder(SDL_FOLDER_HOME);
        snprintf(buffer, capacity, "%s%s/", home != NULL ? home : "/tmp/", folders[index].name);
    }
    return buffer;
}

void save_folder_step(App *app, int direction)
{
    const int count = (int)SDL_arraysize(folders);
    app->save_folder = (app->save_folder + (direction < 0 ? count - 1 : 1)) % count;
}

void safe_file_name(char *out, size_t capacity, const char *name, const char *source_path)
{
    const char *base = strrchr(source_path, '/');
    base = base != NULL ? base + 1 : source_path;
    if (name == NULL || name[0] == '\0') name = base;
    size_t used = 0U;
    for (const char *p = name; *p != '\0' && used + 1U < capacity; ++p) {
        const unsigned char c = (unsigned char)*p;
        if (used == 0U && (c == '.' || c == ' ')) continue;
        out[used++] = c < 32U || c == 127U || strchr("/\\:*?\"<>|", (char)c) != NULL ? '_' : (char)c;
    }
    out[used] = '\0';
    if (used == 0U) copy_text(out, capacity, "file");
    const char *extension = strrchr(base, '.');
    if (extension != NULL && strrchr(out, '.') == NULL) {
        used = strlen(out);
        snprintf(out + used, capacity - used, "%s", extension);
    }
}

static int save_worker(void *data)
{
    SaveJob *job = data;
    char partial[1210];
    snprintf(partial, sizeof(partial), "%s.part", job->target);
    bool saved = SDL_CopyFile(job->source, partial) && SDL_RenamePath(partial, job->target);
    if (!saved) (void)SDL_RemovePath(partial);
    (void)SDL_SetAtomicInt(&job->state, saved ? 1 : -1);
    return 0;
}

static const char *viewer_path(App *app, const char **name)
{
    const bool video = app->video_open;
    const Message *message = find_message(app, app->active_chat_id, video ? app->video_message_id : app->viewer_message_id);
    /* "PHOTO.JPG" and the like are only labels for files that have no name. */
    const char *path = media_path(app, video ? app->video_file_id : app->viewer_file_id);
    *name = NULL;
    if (message != NULL && message->media_named) *name = message->media_name;
    return path;
}

static void start_save(App *app, const char *path, const char *name)
{
    if (save_thread != NULL) return;
    char folder[1024];
    char file[256];
    save_folder(app, folder, sizeof(folder));
    (void)SDL_CreateDirectory(folder);
    safe_file_name(file, sizeof(file), name, path);
    char *extension = strrchr(file, '.');
    char suffix[64] = "";
    if (extension != NULL && extension != file) {
        copy_text(suffix, sizeof(suffix), extension);
        *extension = '\0';
    }
    snprintf(save_job.target, sizeof(save_job.target), "%.900s%.200s%s", folder, file, suffix);
    for (int copy = 2; copy < 1000 && SDL_GetPathInfo(save_job.target, NULL); ++copy)
        snprintf(save_job.target, sizeof(save_job.target), "%.900s%.200s (%d)%s", folder, file, copy, suffix);
    copy_text(save_job.source, sizeof(save_job.source), path);
    (void)SDL_SetAtomicInt(&save_job.state, 0);
    save_thread = SDL_CreateThread(save_worker, "tinytg-save", &save_job);
    if (save_thread == NULL) notify_error(app, "Couldn't save the file.");
}

/* Saves the original, also when a smaller copy is playing. */
void viewer_save(App *app)
{
    const bool video = app->video_open;
    const Message *message = find_message(app, app->active_chat_id, video ? app->video_message_id : app->viewer_message_id);
    const int file = message != NULL && message->full_file_id > 0 ? message->full_file_id : (video ? app->video_file_id : app->viewer_file_id);
    const char *path = media_path(app, file);
    if (path != NULL) {
        start_save(app, path, message != NULL && message->media_named ? message->media_name : NULL);
        return;
    }
    app->save_wait_file = file;
    copy_text(save_name, sizeof(save_name), message != NULL && message->media_named ? message->media_name : "");
    media_request(app, file, MEDIA_PRIORITY_USER, true);
    notify_info(app, "Downloading the original", "It's saved as soon as it's here.");
}

void viewer_open_with(App *app)
{
    const char *name = NULL;
    const char *path = viewer_path(app, &name);
    if (path == NULL) { notify_info(app, "Not ready yet", "Still downloading. Try again in a moment."); return; }
    viewer_leave_fullscreen(app);
    if (app->video_open && !app->video_paused) video_toggle(app);
    if (!app->demo_mode) open_media_path(path);
}

void viewer_rotate(App *app)
{
    app->viewer_rotation = (app->viewer_rotation + 1) % 4;
    app->viewer_pan_x = app->viewer_pan_y = 0.0f;
}

void viewer_actual_size(App *app)
{
    if (app->viewer_fit > 0.0f) app->viewer_zoom = SDL_clamp(1.0f / app->viewer_fit, 1.0f, 8.0f);
    app->viewer_pan_x = app->viewer_pan_y = 0.0f;
}

void viewer_frame(App *app)
{
    if (!app->photo_viewer_open && !app->video_open) viewer_leave_fullscreen(app);
    if (app->save_wait_file != 0 && save_thread == NULL) {
        const char *path = media_path(app, app->save_wait_file);
        if (path != NULL) start_save(app, path, save_name);
        else if (media_state(app, app->save_wait_file) == DOWNLOAD_FAILED) notify_error(app, "Couldn't download the original, so it wasn't saved.");
        if (path != NULL || media_state(app, app->save_wait_file) == DOWNLOAD_FAILED) app->save_wait_file = 0;
    }
    const int state = save_thread != NULL ? SDL_GetAtomicInt(&save_job.state) : 0;
    if (state == 0) return;
    SDL_WaitThread(save_thread, NULL);
    save_thread = NULL;
    if (state < 0) notify_error(app, "Couldn't save the file. Is there enough space?");
    else notify_info(app, "Saved", save_job.target);
}

void viewer_shutdown(void)
{
    if (save_thread != NULL) SDL_WaitThread(save_thread, NULL);
    save_thread = NULL;
}
