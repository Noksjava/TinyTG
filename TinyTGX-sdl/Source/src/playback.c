#include "playback.h"
#include "frame_stats.h"
#include "notify.h"
#include "audio.h"
#include "clip.h"
#include "media.h"
#include "state.h"
#include "ui.h"
#include "viewer.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int playable_file(const Message *message);
static size_t animated_limit(const App *app);
static void start_audio(App *app, const Message *message, const char *path);
static Message *next_voice_after(App *app, int64_t message_id);
static double video_clock(App *app);

bool message_animates(const Message *message)
{
    return message->media_kind == MEDIA_ANIMATION ||
           (message->media_kind == MEDIA_STICKER && (message->sticker_format == STICKER_LOTTIE || message->sticker_format == STICKER_VIDEO));
}

static int playable_file(const Message *message)
{
    return message->full_file_id > 0 ? message->full_file_id : message->file_id;
}

/* Pictures count by their short side, so a tall phone video is judged like a wide one. */
int video_file_for(const Message *message, int quality)
{
    const int limit = performance_quality_height(quality);
    const int original = SDL_min(message->media_width, message->media_height);
    if (limit == 0 || message->copy_count == 0U || (original > 0 && original <= limit)) return playable_file(message);
    const VideoCopy *best = NULL;
    for (size_t i = 0U; i < message->copy_count; ++i) {
        const VideoCopy *copy = &message->copies[i];
        if (best == NULL) best = copy;
        else if (best->height > limit) best = copy->height < best->height ? copy : best;
        else if (copy->height <= limit && copy->height > best->height) best = copy;
    }
    return original > 0 && best->height >= original ? playable_file(message) : best->file_id;
}

static size_t animated_limit(const App *app)
{
    return app->performance.animated < MAX_INLINE_CLIPS ? (size_t)app->performance.animated : MAX_INLINE_CLIPS;
}

static SDL_Texture *inline_animation(App *app, int file, bool sticker, bool lottie, int64_t size, float *width, float *height)
{
    if (file <= 0) return NULL;
    const uint64_t now = SDL_GetTicks();
    InlineClip *slot = NULL;
    for (size_t i = 0U; i < MAX_INLINE_CLIPS; ++i)
        if (app->inline_clips[i].file_id == file && app->inline_clips[i].clip != NULL) slot = &app->inline_clips[i];
    if (slot == NULL) {
        if (!sticker && size > 12LL * 1024LL * 1024LL) return NULL;
        const char *path = media_path(app, file);
        if (path == NULL) {
            media_want(app, file, MEDIA_PRIORITY_CARD);
            return NULL;
        }
        for (size_t i = 0U; i < SDL_max(animated_limit(app), 1U); ++i) {
            InlineClip *candidate = &app->inline_clips[i];
            if (candidate->clip == NULL) { slot = candidate; break; }
            if (now - candidate->used_tick > 250U && (slot == NULL || candidate->used_tick < slot->used_tick)) slot = candidate;
        }
        if (slot == NULL) return NULL;
        clip_close(slot->clip);
        slot->clip = clip_open(path, lottie ? CLIP_LOTTIE : CLIP_VIDEO, sticker ? 192 : 320, true);
        slot->file_id = file;
        slot->start_tick = now;
    }
    slot->used_tick = now;
    if (clip_failed(slot->clip)) return NULL;
    const double clock = app->reduced_motion || app->performance.animated == 0 ? 0.0 : (double)(now - slot->start_tick) / 1000.0;
    if (clock > 0.0) frame_keep(app);
    return clip_texture(slot->clip, app->renderer, clock, width, height);
}

SDL_Texture *message_animation(App *app, const Message *message, float *width, float *height)
{
    /* The picker needs the players while it's open; the chat behind it shows still pictures. */
    if (!message_animates(message) || app->picker_open) return NULL;
    const bool sticker = message->media_kind == MEDIA_STICKER;
    return inline_animation(app, playable_file(message), sticker, sticker && message->sticker_format == STICKER_LOTTIE,
                            message->media_size, width, height);
}

void picker_animation_budget(App *app)
{
    app->picker_animations_left = app->reduced_motion ? 0U : animated_limit(app);
}

SDL_Texture *picker_animation(App *app, const PickerItem *item, float *width, float *height)
{
    if (item->format == STICKER_STATIC || app->picker_animations_left == 0U) return NULL;
    --app->picker_animations_left;
    return inline_animation(app, item->file_id, item->format != 0, item->format == STICKER_LOTTIE, item->size, width, height);
}

bool audio_active(const App *app)
{
    return app->audio != NULL || app->audio_pending_message_id != 0;
}

bool audio_is_paused(App *app)
{
    return app->audio == NULL || audio_paused(app->audio);
}

double audio_now(App *app)
{
    return app->audio != NULL ? audio_position(app->audio) : 0.0;
}

double audio_total(App *app)
{
    const double length = app->audio != NULL ? audio_duration(app->audio) : 0.0;
    return length > 0.0 ? length : app->audio_length;
}

static void start_audio(App *app, const Message *message, const char *path)
{
    stop_audio(app);
    if (app->video_open) close_video_player(app);
    app->audio = audio_open(path, 0.0);
    if (app->audio == NULL) {
        notify_error(app, "Couldn't play this audio.");
        return;
    }
    app->audio_message_id = message->id;
    app->audio_chat_id = app->active_chat_id;
    app->audio_file_id = playable_file(message);
    app->audio_length = message->media_duration;
    if (message->media_kind == MEDIA_VOICE)
        snprintf(app->audio_title, sizeof(app->audio_title), "VOICE \xC2\xB7 %s", message->outgoing ? "YOU" : message->sender);
    else copy_text(app->audio_title, sizeof(app->audio_title), message->media_name[0] ? message->media_name : "AUDIO");
}

void toggle_message_audio(App *app, Message *message)
{
    if (message == NULL) return;
    if (app->audio != NULL && app->audio_message_id == message->id) {
        audio_toggle(app);
        return;
    }
    const int file = playable_file(message);
    const char *path = media_path(app, file);
    if (path != NULL) {
        app->audio_pending_message_id = 0;
        start_audio(app, message, path);
        return;
    }
    if (media_state(app, file) == DOWNLOAD_FAILED) media_retry(app, file);
    else media_request(app, file, MEDIA_PRIORITY_USER, true);
    app->audio_pending_message_id = message->id;
    app->audio_pending_file_id = file;
    copy_text(app->status, sizeof(app->status), "Downloading audio\xE2\x80\xA6");
}

void audio_toggle(App *app)
{
    if (app->audio == NULL) return;
    audio_set_paused(app->audio, !audio_paused(app->audio));
}

void audio_seek_by(App *app, double delta)
{
    if (app->audio == NULL) return;
    audio_seek(app->audio, fmax(0.0, audio_position(app->audio) + delta));
}

void audio_seek_fraction(App *app, double fraction)
{
    if (app->audio == NULL) return;
    audio_seek(app->audio, SDL_clamp(fraction, 0.0, 1.0) * audio_total(app));
}

void stop_audio(App *app)
{
    audio_close(app->audio);
    app->audio = NULL;
    app->audio_message_id = 0;
    app->audio_file_id = 0;
    app->audio_title[0] = '\0';
}

static Message *next_voice_after(App *app, int64_t message_id)
{
    if (app->audio_chat_id != app->active_chat_id) return NULL;
    bool seen = false;
    for (size_t i = 0U; i < app->message_count; ++i) {
        Message *message = &app->messages[i];
        if (seen && message->media_kind == MEDIA_VOICE) return message;
        if (message->id == message_id) seen = true;
    }
    return NULL;
}

void open_video_player(App *app, Message *message)
{
    if (message == NULL) return;
    close_video_player(app);
    if (app->audio != NULL && !audio_paused(app->audio)) audio_set_paused(app->audio, true);
    app->video_open = true;
    app->video_dragging = app->volume_dragging = false;
    viewer_touch(app);
    app->video_message_id = message->id;
    app->video_file_id = message->media_kind == MEDIA_VIDEO ? video_file_for(message, app->performance.video_quality) : playable_file(message);
    app->video_failed = false;
    app->video_paused = false;
    app->video_base = 0.0;
    app->video_length = message->media_duration;
    copy_text(app->video_title, sizeof(app->video_title),
              message->media_kind == MEDIA_VIDEO_NOTE ? "VIDEO MESSAGE" :
              (message->media_kind == MEDIA_ANIMATION ? "GIF" : (message->media_name[0] ? message->media_name : "VIDEO")));
    if (media_path(app, app->video_file_id) == NULL) {
        if (media_state(app, app->video_file_id) == DOWNLOAD_FAILED) media_retry(app, app->video_file_id);
        else media_request(app, app->video_file_id, MEDIA_PRIORITY_USER, true);
    }
}

void close_video_player(App *app)
{
    clip_close(app->video_clip);
    app->video_clip = NULL;
    audio_close(app->video_audio);
    app->video_audio = NULL;
    if (app->video_open && app->settings_path[0] != '\0') save_settings(app);
    app->video_open = false;
    app->video_message_id = 0;
    app->video_file_id = 0;
}

static double video_clock(App *app)
{
    if (app->video_audio != NULL) return audio_position(app->video_audio);
    if (app->video_paused) return app->video_base;
    return app->video_base + (double)(SDL_GetTicks() - app->video_tick) / 1000.0;
}

double video_now(App *app)
{
    const double length = video_total(app);
    const double clock = video_clock(app);
    if (app->video_clip == NULL) return 0.0;
    const Message *message = find_message(app, app->active_chat_id, app->video_message_id);
    if (message != NULL && message->media_kind == MEDIA_ANIMATION && length > 0.0) return fmod(clock, length);
    return length > 0.0 ? fmin(clock, length) : clock;
}

double video_total(App *app)
{
    const double length = app->video_clip != NULL ? clip_duration(app->video_clip) : 0.0;
    return length > 0.0 ? length : app->video_length;
}

void video_toggle(App *app)
{
    if (app->video_clip == NULL) return;
    if (app->video_audio != NULL) {
        audio_set_paused(app->video_audio, !audio_paused(app->video_audio));
        app->video_paused = audio_paused(app->video_audio);
        return;
    }
    if (app->video_paused) {
        app->video_tick = SDL_GetTicks();
        app->video_paused = false;
    } else {
        app->video_base = video_clock(app);
        app->video_paused = true;
    }
}

static void video_seek_to(App *app, double seconds)
{
    if (app->video_clip == NULL) return;
    const double length = video_total(app);
    if (length > 0.0) seconds = fmin(seconds, fmax(0.0, length - 0.1));
    seconds = fmax(0.0, seconds);
    clip_seek(app->video_clip, seconds);
    if (app->video_audio != NULL) audio_seek(app->video_audio, seconds);
    app->video_base = seconds;
    app->video_tick = SDL_GetTicks();
}

static void apply_volume(App *app)
{
    /* Loudness is perceived roughly as a power of the signal, so the slider is squared. */
    const float level = app->video_muted ? 0.0f : (float)app->video_volume / 100.0f;
    audio_set_volume(app->video_audio, level * level);
}

void video_set_volume(App *app, int volume)
{
    app->video_volume = SDL_clamp(volume, 0, 100);
    app->video_muted = false;
    apply_volume(app);
}

void video_toggle_mute(App *app)
{
    if (app->video_volume == 0) app->video_volume = 50;
    else app->video_muted = !app->video_muted;
    apply_volume(app);
}

void video_seek_by(App *app, double delta)
{
    video_seek_to(app, video_now(app) + delta);
}

void video_seek_fraction(App *app, double fraction)
{
    video_seek_to(app, SDL_clamp(fraction, 0.0, 1.0) * video_total(app));
}

SDL_Texture *video_frame(App *app, float *width, float *height)
{
    if (!app->video_open || app->video_clip == NULL) return NULL;
    return clip_texture(app->video_clip, app->renderer, video_clock(app), width, height);
}

void video_key(App *app, SDL_Keycode key)
{
    viewer_touch(app);
    if (key == SDLK_ESCAPE && app->viewer_fullscreen) viewer_leave_fullscreen(app);
    else if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE) close_video_player(app);
    else if (key == SDLK_F) viewer_toggle_fullscreen(app);
    else if (key == SDLK_M) video_toggle_mute(app);
    else if (key == SDLK_UP) video_set_volume(app, app->video_volume + 10);
    else if (key == SDLK_DOWN) video_set_volume(app, app->video_volume - 10);
    else if (key == SDLK_S) viewer_save(app);
    else if (key == SDLK_O) viewer_open_with(app);
    else if (key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE || key == SDLK_K) video_toggle(app);
    else if (key == SDLK_LEFT || key == SDLK_J) video_seek_by(app, -5.0);
    else if (key == SDLK_RIGHT || key == SDLK_L) video_seek_by(app, 5.0);
    else if (key == SDLK_HOME) video_seek_to(app, 0.0);
}

void playback_frame(App *app)
{
    if (app->audio_pending_message_id != 0) {
        const char *path = media_path(app, app->audio_pending_file_id);
        const Message *message = find_message(app, app->active_chat_id, app->audio_pending_message_id);
        if (message == NULL) app->audio_pending_message_id = 0;
        else if (path != NULL) {
            app->audio_pending_message_id = 0;
            start_audio(app, message, path);
        } else if (media_state(app, app->audio_pending_file_id) == DOWNLOAD_FAILED) {
            app->audio_pending_message_id = 0;
            notify_error(app, "Couldn't download the audio.");
        }
    }
    if (app->audio != NULL && audio_finished(app->audio)) {
        const int64_t finished = app->audio_message_id;
        const bool voice = strncmp(app->audio_title, "VOICE", 5U) == 0;
        stop_audio(app);
        Message *next = voice ? next_voice_after(app, finished) : NULL;
        if (next != NULL) toggle_message_audio(app, next);
    }
    if (app->video_open && app->video_clip == NULL && !app->video_failed) {
        const char *path = media_path(app, app->video_file_id);
        if (path != NULL) {
            const Message *message = find_message(app, app->active_chat_id, app->video_message_id);
            const bool loop = message != NULL && message->media_kind == MEDIA_ANIMATION;
            app->video_clip = clip_open(path, CLIP_VIDEO, app->performance.video_quality == QUALITY_ORIGINAL ? 1920 : 1280, loop);
            if (clip_failed(app->video_clip)) app->video_failed = true;
            else {
                if (!loop && clip_has_audio(app->video_clip)) app->video_audio = audio_open(path, 0.0);
                apply_volume(app);
                app->video_base = 0.0;
                app->video_tick = SDL_GetTicks();
            }
        } else if (media_state(app, app->video_file_id) == DOWNLOAD_FAILED) app->video_failed = true;
        else media_want(app, app->video_file_id, MEDIA_PRIORITY_USER);
    }
    viewer_frame(app);
    if (!app->photo_viewer_open && !app->video_open && !app->demo_mode && app->window != NULL && !SDL_CursorVisible()) (void)SDL_ShowCursor();
    if (app->video_open && app->video_clip != NULL && app->video_audio == NULL && !app->video_paused &&
        clip_ended(app->video_clip) && video_total(app) > 0.0 && video_clock(app) > video_total(app)) {
        app->video_base = video_total(app);
        app->video_paused = true;
    }
    const uint64_t now = SDL_GetTicks();
    for (size_t i = 0U; i < MAX_INLINE_CLIPS; ++i) {
        InlineClip *slot = &app->inline_clips[i];
        if (slot->clip != NULL && now - slot->used_tick > 2000U) {
            clip_close(slot->clip);
            memset(slot, 0, sizeof(*slot));
        }
    }
}

void playback_shutdown(App *app)
{
    close_video_player(app);
    stop_audio(app);
    for (size_t i = 0U; i < MAX_INLINE_CLIPS; ++i) {
        clip_close(app->inline_clips[i].clip);
        memset(&app->inline_clips[i], 0, sizeof(app->inline_clips[i]));
    }
}
