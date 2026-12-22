#include "view_playback.h"
#include "media.h"
#include "playback.h"
#include "state.h"
#include "text.h"
#include "ui.h"
#include "view_chats.h"
#include "viewer.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static void draw_progress(App *app, float x, float y, float w, float h, double position, double length, HitKind kind);
static void time_pair(double position, double length, char *out, size_t capacity);

void draw_pause_glyph(App *app, float x, float y, float size, SDL_Color color)
{
    const float bar = fmaxf(2.0f, size * 0.18f);
    const float height = size * 0.5f;
    const float top = y + (size - height) * 0.5f;
    fill(app, x + size * 0.5f - bar * 1.5f, top, bar, height, color);
    fill(app, x + size * 0.5f + bar * 0.5f, top, bar, height, color);
}

static void time_pair(double position, double length, char *out, size_t capacity)
{
    char now[24];
    char total[24];
    format_duration((int)position, now, sizeof(now));
    if (length > 0.0) {
        format_duration((int)ceil(length), total, sizeof(total));
        snprintf(out, capacity, "%s / %s", now, total);
    } else copy_text(out, capacity, now);
}

static void draw_progress(App *app, float x, float y, float w, float h, double position, double length, HitKind kind)
{
    fill(app, x, y, w, h, C_LINE);
    fill(app, x + 1.0f, y + 1.0f, w - 2.0f, h - 2.0f, C_SEARCH);
    const float fraction = length > 0.0 ? (float)SDL_clamp(position / length, 0.0, 1.0) : 0.0f;
    fill(app, x + 1.0f, y + 1.0f, (w - 2.0f) * fraction, h - 2.0f, C_ACCENT);
    fill(app, x + 1.0f + (w - 2.0f) * fraction - 1.0f, y - 2.0f, 3.0f, h + 4.0f, C_LINE);
    add_hit(app, x, y - px(app, 6.0f), w, h + px(app, 12.0f), kind, 0, 0U);
}

float now_playing_height(App *app)
{
    return audio_active(app) ? px(app, 30.0f) : 0.0f;
}

void draw_now_playing(App *app, const Box *area)
{
    if (!audio_active(app)) return;
    const float h = now_playing_height(app);
    const float x = area->x;
    const float y = area->y;
    const float w = area->w;
    fill(app, x, y, w, h, C_PANEL);
    fill(app, x, y + h - 2.0f, w, 2.0f, C_LINE);
    add_hit(app, x, y, w, h, HIT_BLOCK, 0, 0U);
    const float button = h - px(app, 8.0f);
    const float button_x = x + px(app, 8.0f);
    const float button_y = y + px(app, 3.0f);
    boxed(app, button_x, button_y, button, button, C_ACCENT);
    if (app->audio != NULL && !audio_is_paused(app)) draw_pause_glyph(app, button_x, button_y, button, C_TEXT);
    else draw_pixel(app, "\xE2\x96\xB6", button_x + (button - pixel_width(app, "\xE2\x96\xB6")) * 0.5f + 1.0f,
                    button_y + (button - pixel_height(app)) * 0.5f, C_TEXT);
    add_hit(app, button_x, button_y, button, button, HIT_AUDIO_TOGGLE, 0, 0U);
    const float close_w = pixel_width(app, "\xC3\x97") + px(app, 12.0f);
    const float close_x = x + w - px(app, 8.0f) - close_w;
    boxed(app, close_x, button_y, close_w, button, C_PANEL);
    draw_pixel(app, "\xC3\x97", close_x + px(app, 6.0f), button_y + (button - pixel_height(app)) * 0.5f, C_TEXT);
    add_hit(app, close_x, button_y, close_w, button, HIT_AUDIO_CLOSE, 0, 0U);
    char times[64];
    if (app->audio == NULL) copy_text(times, sizeof(times), "LOADING\xE2\x80\xA6");
    else time_pair(audio_now(app), audio_total(app), times, sizeof(times));
    const float times_w = pixel_width(app, times);
    const float times_x = close_x - px(app, 10.0f) - times_w;
    draw_pixel(app, times, times_x, y + (h - pixel_height(app)) * 0.5f - 1.0f, C_TEXT);
    const float title_x = button_x + button + px(app, 10.0f);
    const float title_w = fminf(px(app, 200.0f), (times_x - title_x) * 0.45f);
    char title[160];
    upper_copy(title, sizeof(title), app->audio_pending_message_id != 0 && app->audio == NULL ? "AUDIO" : app->audio_title);
    draw_pixel_fitted(app, title, title_x, y + (h - pixel_height(app)) * 0.5f - 1.0f, title_w, C_TEXT);
    const float bar_x = title_x + title_w + px(app, 10.0f);
    const float bar_w = times_x - px(app, 10.0f) - bar_x;
    if (bar_w > px(app, 30.0f) && app->audio != NULL)
        draw_progress(app, bar_x, y + h * 0.5f - px(app, 4.0f), bar_w, px(app, 7.0f), audio_now(app), audio_total(app), HIT_AUDIO_SEEK);
}

static float tool(App *app, float right, float y, float h, const char *label, HitKind kind)
{
    const float w = pixel_width(app, label) + px(app, 14.0f);
    draw_button(app, right - w, y, w, h, label, C_PANEL);
    add_hit(app, right - w, y, w, h, kind, 0, 0U);
    return right - w - px(app, 6.0f);
}

/* The close button in the top right corner of the picture. */
void draw_corner_close(App *app, const Box *area, HitKind kind)
{
    const float size = px(app, 24.0f);
    const float x = area->x + area->w - size - px(app, 8.0f);
    const float y = area->y + px(app, 8.0f);
    draw_button(app, x, y, size, size, "\xC3\x97", C_PANEL);
    add_hit(app, x, y, size, size, kind, 0, 0U);
}

static void draw_video_controls(App *app, const Box *area)
{
    const float bar_h = px(app, 62.0f);
    const float pad = px(app, 8.0f);
    const float x0 = area->x + pad;
    const float y0 = area->y + area->h - bar_h - pad;
    const float w0 = area->w - pad * 2.0f;
    boxed(app, x0, y0, w0, bar_h, C_CANVAS);
    add_hit(app, x0, y0, w0, bar_h, HIT_BLOCK, 0, 0U);
    char times[64];
    const double total = video_total(app);
    const double position = app->video_dragging ? app->video_drag_fraction * total : video_now(app);
    time_pair(position, total, times, sizeof(times));
    const float times_w = pixel_width(app, times);
    draw_pixel(app, times, x0 + w0 - pad - times_w, y0 + px(app, 9.0f), C_TEXT);
    const float seek_w = w0 - pad * 3.0f - times_w;
    const float seek_y = y0 + px(app, 9.0f);
    app->video_seek_box = (Box){x0 + pad, seek_y - px(app, 6.0f), seek_w, px(app, 20.0f)};
    draw_progress(app, x0 + pad, seek_y, seek_w, px(app, 8.0f), position, total, HIT_VIDEO_SEEK);

    const float button = px(app, 24.0f);
    const float row_y = y0 + bar_h - button - px(app, 7.0f);
    float x = x0 + pad;
    boxed(app, x, row_y, button, button, C_ACCENT);
    if (app->video_clip != NULL && !app->video_paused) draw_pause_glyph(app, x, row_y, button, C_TEXT);
    else draw_pixel(app, "\xE2\x96\xB6", x + (button - pixel_width(app, "\xE2\x96\xB6")) * 0.5f + 1.0f, row_y + (button - pixel_height(app)) * 0.5f, C_TEXT);
    add_hit(app, x, row_y, button, button, HIT_VIDEO_TOGGLE, 0, 0U);
    x += button + pad;
    const char *mute = app->video_muted || app->video_volume == 0 ? "MUTED" : "SOUND";
    const float mute_w = pixel_width(app, "MUTED") + px(app, 14.0f);
    draw_button(app, x, row_y, mute_w, button, mute, C_PANEL);
    add_hit(app, x, row_y, mute_w, button, HIT_VIDEO_MUTE, 0, 0U);
    x += mute_w + pad;
    const float volume_w = px(app, 64.0f);
    const float volume_y = row_y + button * 0.5f - px(app, 4.0f);
    app->video_volume_box = (Box){x, volume_y - px(app, 6.0f), volume_w, px(app, 20.0f)};
    draw_progress(app, x, volume_y, volume_w, px(app, 8.0f), app->video_muted ? 0.0 : (double)app->video_volume, 100.0, HIT_VIDEO_VOLUME);
    float right = x0 + w0 - pad;
    right = tool(app, right, row_y, button, app->viewer_fullscreen ? "WINDOW" : "FULL", HIT_VIEWER_FULLSCREEN);
    if (right - x - volume_w > px(app, 110.0f)) right = tool(app, right, row_y, button, "SAVE", HIT_VIEWER_SAVE);
    if (right - x - volume_w > px(app, 90.0f)) (void)tool(app, right, row_y, button, "OPEN WITH", HIT_VIEWER_OPEN_WITH);
}

void draw_video_player(App *app, float width, float height)
{
    const ChatLayout layout = app->layout;
    Box area = {0.0f, 0.0f, width, height};
    if (app->viewer_fullscreen) add_hit(app, 0.0f, 0.0f, width, height, HIT_BLOCK, 0, 0U);
    else {
        fill(app, 0.0f, layout.status.h, width, height - layout.status.h - layout.footer.h, C_BG);
        const float margin = px(app, 10.0f);
        const float panel_y = layout.status.h + margin;
        const float panel_h = height - layout.footer.h - margin - panel_y;
        char title[160];
        upper_copy(title, sizeof(title), app->video_title);
        const Box body = draw_window(app, margin, panel_y, width - margin * 2.0f, panel_h, title, true, px(app, 6.0f));
        add_hit(app, margin + 2.0f, panel_y + 2.0f, px(app, 24.0f), titlebar_height(app), HIT_VIDEO_CLOSE, 0, 0U);
        area = body;
    }
    fill(app, area.x, area.y, area.w, area.h, (SDL_Color){20, 20, 20, 255});
    add_hit(app, area.x, area.y, area.w, area.h, HIT_VIDEO_TOGGLE, 0, 0U);
    float frame_w = 0.0f;
    float frame_h = 0.0f;
    SDL_Texture *texture = video_frame(app, &frame_w, &frame_h);
    if (texture == NULL) {
        const Message *message = find_message(app, app->active_chat_id, app->video_message_id);
        if (message != NULL) texture = media_card_texture(app, message, MEDIA_EDGE_CARD, NULL);
        if (texture != NULL) (void)SDL_GetTextureSize(texture, &frame_w, &frame_h);
    }
    if (texture != NULL && frame_w > 0.0f && frame_h > 0.0f) {
        const float scale = fminf(area.w / frame_w, area.h / frame_h);
        const SDL_FRect destination = {floorf(area.x + (area.w - frame_w * scale) * 0.5f), floorf(area.y + (area.h - frame_h * scale) * 0.5f),
                                       frame_w * scale, frame_h * scale};
        (void)SDL_RenderTexture(app->renderer, texture, NULL, &destination);
    }
    char status[96] = "";
    const DownloadState state = media_state(app, app->video_file_id);
    if (app->video_failed) copy_text(status, sizeof(status), state == DOWNLOAD_FAILED ? "DOWNLOAD FAILED \xC2\xB7 R RETRY" : "CAN'T PLAY THIS VIDEO");
    else if (media_path(app, app->video_file_id) == NULL)
        snprintf(status, sizeof(status), "DOWNLOADING %d%%", (int)(media_progress(app, app->video_file_id) * 100.0f));
    if (status[0] != '\0') {
        const float label_w = pixel_width(app, status) + px(app, 16.0f);
        const float label_h = pixel_height(app) + px(app, 10.0f);
        const float label_x = area.x + (area.w - label_w) * 0.5f;
        const float label_y = area.y + (area.h - label_h) * 0.5f;
        boxed(app, label_x, label_y, label_w, label_h, app->video_failed ? C_ACCENT : C_PANEL);
        draw_pixel(app, status, label_x + px(app, 8.0f), label_y + px(app, 5.0f), C_TEXT);
    }
    const bool playing = app->video_clip != NULL && !app->video_paused;
    app->video_seek_box = app->video_volume_box = (Box){0.0f, 0.0f, 0.0f, 0.0f};
    if (viewer_controls_visible(app, playing)) {
        draw_video_controls(app, &area);
        draw_corner_close(app, &area, HIT_VIDEO_CLOSE);
        if (app->window != NULL && !app->demo_mode) (void)SDL_ShowCursor();
    } else if (app->viewer_fullscreen && !app->demo_mode) (void)SDL_HideCursor();
    if (!app->viewer_fullscreen)
        draw_footer(app, &layout, width < px(app, 900.0f)
            ? "\xE2\x8F\x8E PLAY   \xE2\x86\x90\xE2\x86\x92 SEEK   \xE2\x86\x91\xE2\x86\x93 VOLUME   M MUTE   F FULL   S SAVE   ESC CLOSE"
            : "\xE2\x8F\x8E PLAY / PAUSE   \xE2\x86\x90\xE2\x86\x92 5 SECONDS   \xE2\x86\x91\xE2\x86\x93 VOLUME   M MUTE   F FULLSCREEN   S SAVE   O OPEN WITH   ESC CLOSE");
}
