#include "view_messages.h"
#include "forward.h"
#include "motion.h"
#include "media.h"
#include "layout.h"
#include "view_compose.h"
#include "view_playback.h"
#include "view_threads.h"
#include "playback.h"
#include "requests.h"
#include "state.h"
#include "text.h"
#include "ui.h"

static void draw_composer_text(App *app, float x, float y, float width, float height);
static void draw_play_button(App *app, float x, float y, float size, bool focused);
static void draw_bare_media(App *app, Message *message, const MessageGeometry *geometry, float x, float y, bool focused);
static void draw_row_media(App *app, Message *message, float x, float y, float width, SDL_Color ink, bool focused);
static void draw_message(App *app, Message *message, const ChatLayout *layout, const MessageGeometry *geometry,
                         float x, float y);
static void draw_divider_label(App *app, const Box *area, float y, const char *label);

static void draw_composer_text(App *app, float x, float y, float width, float height)
{
    const float line = font_line(app->font);
    const float text_y = y + (height - line) * 0.5f;
    const float sent = app->input[0] == '\0' ? motion_item(app, MOTION_SEND, 0, 0U) : 1.0f;
    if (sent < 1.0f && width > 4.0f) {
        /* What was sent is wiped away from the left. */
        const float edge = floorf(width * sent);
        const SDL_Rect rest = {(int)(x + edge), (int)y, (int)(width - edge), (int)height};
        SDL_SetRenderClipRect(app->renderer, &rest);
        draw_text(app, app->motion_sent, x, text_y, C_TEXT);
        SDL_SetRenderClipRect(app->renderer, NULL);
        fill(app, x + edge, y, px(app, 3.0f), height, C_ACCENT);
        return;
    }
    if (!app->composer_editing) {
        const bool editing_saved = app->editing_message_id != 0;
        draw_fitted(app, app->font, app->input[0] ? app->input : (editing_saved ? "Edit message" : "Message"),
                    x, text_y, width, app->input[0] ? C_TEXT : C_SOFT, false);
        return;
    }
    if (width <= 4.0f) return;
    const size_t cursor = SDL_min(strlen(app->input), app->input_cursor);
    const float caret_width = rich_width(app, app->font, app->input, cursor);
    const float offset = fmaxf(0.0f, caret_width - width + 6.0f);
    const SDL_Rect clip = {(int)x, (int)y, (int)width, (int)height};
    SDL_SetRenderClipRect(app->renderer, &clip);
    draw_text(app, app->input, x - offset, text_y, C_TEXT);
    fill(app, x + caret_width - offset, text_y + 1.0f, 2.0f, line - 2.0f, C_LINE);
    SDL_SetRenderClipRect(app->renderer, NULL);
}

static void draw_play_button(App *app, float x, float y, float size, bool focused)
{
    boxed(app, x, y, size, size, focused ? C_PANEL : C_ACCENT);
    const char *play = "\xE2\x96\xB6";
    draw_pixel(app, play, x + (size - pixel_width(app, play)) * 0.5f + 1.0f, y + (size - pixel_height(app)) * 0.5f, C_TEXT);
}

/* The length of a video, in the bottom left corner of its picture. */
static void draw_duration_chip(App *app, const Message *message, float x, float bottom)
{
    if (message->media_duration <= 0) return;
    char text[24];
    format_duration(message->media_duration, text, sizeof(text));
    const float h = pixel_height(app) + px(app, 6.0f);
    const float w = pixel_width(app, text) + px(app, 8.0f);
    fill(app, x + px(app, 4.0f), bottom - h - px(app, 4.0f), w, h, C_LINE);
    draw_pixel(app, text, x + px(app, 8.0f), bottom - h - px(app, 1.0f), C_WHITE);
}

static void draw_bare_media(App *app, Message *message, const MessageGeometry *geometry, float x, float y, bool focused)
{
    const float w = geometry->width;
    const float image_h = geometry->image_height;
    SDL_Texture *texture = message_animation(app, message, NULL, NULL);
    if (texture == NULL && message->sticker_format == STICKER_STATIC && message->full_file_id > 0)
        texture = media_texture(app, message->full_file_id, MEDIA_EDGE_STICKER, MEDIA_PRIORITY_CARD, NULL, NULL);
    const bool moving = texture != NULL;
    const bool gif = message->media_kind == MEDIA_ANIMATION;
    if (texture == NULL && gif) texture = media_card_texture(app, message, MEDIA_EDGE_CARD, NULL);
    if (texture == NULL && !gif && message->file_id > 0 && message->file_id != message->full_file_id)
        texture = media_texture(app, message->file_id, MEDIA_EDGE_STICKER, MEDIA_PRIORITY_CARD, NULL, NULL);
    float source_w = 0.0f;
    float source_h = 0.0f;
    if (texture != NULL) (void)SDL_GetTextureSize(texture, &source_w, &source_h);
    if (texture != NULL && source_w > 0.0f && source_h > 0.0f) {
        const float scale = fminf(w / source_w, image_h / source_h);
        const float draw_w = source_w * scale;
        const float draw_h = source_h * scale;
        const float draw_x = message->outgoing ? x + w - draw_w : x;
        (void)SDL_RenderTexture(app->renderer, texture, NULL, &(SDL_FRect){floorf(draw_x), floorf(y + image_h - draw_h), draw_w, draw_h});
    } else {
        frame(app, x, y, w, image_h, 1.0f, C_SOFT);
        const bool failed = media_state(app, message->full_file_id) == DOWNLOAD_FAILED;
        const char *label = gif ? (failed ? "GIF !" : "GIF\xE2\x80\xA6") : (failed ? "STICKER !" : "STICKER\xE2\x80\xA6");
        const float label_x = x + (w - pixel_width(app, label)) * 0.5f;
        const float label_y = y + (image_h - pixel_height(app)) * 0.5f;
        if (failed) draw_pixel(app, label, label_x, label_y, C_MUTED);
        else motion_loading(app, label, label_x, label_y, C_MUTED);
    }
    if (focused) focus_outline(app, x - px(app, 3.0f), y - px(app, 3.0f), w + px(app, 6.0f), image_h + px(app, 6.0f));
    if (gif && !moving) {
        const float size = px(app, 26.0f);
        draw_play_button(app, x + (w - size) * 0.5f, y + (image_h - size) * 0.5f, size, false);
    }
    add_hit(app, x, y, w, image_h, gif ? HIT_MEDIA : HIT_MESSAGE, message->id, 0U);
    if (geometry->captioned) return;
    char clock[160];
    char time_text[24];
    format_clock(message->date, time_text, sizeof(time_text));
    const Chat *chat = find_chat(app, app->active_chat_id);
    if (gif && !message->outgoing && chat != NULL && chat->is_group) {
        char sender[96];
        upper_copy(sender, sizeof(sender), message->sender);
        snprintf(clock, sizeof(clock), "%s \xC2\xB7 %s", sender, time_text);
    } else copy_text(clock, sizeof(clock), time_text);
    const float chip_w = pixel_width(app, clock) + px(app, 8.0f);
    const float chip_h = pixel_height(app) + px(app, 6.0f);
    const float chip_x = message->outgoing ? x + w - chip_w : x;
    boxed(app, chip_x, y + image_h + px(app, 3.0f), chip_w, chip_h, focused ? C_ACCENT : C_PANEL);
    draw_pixel(app, clock, chip_x + px(app, 4.0f), y + image_h + px(app, 6.0f), C_TEXT);
}

static void draw_row_media(App *app, Message *message, float x, float y, float width, SDL_Color ink, bool focused)
{
    const float height = px(app, 32.0f);
    const float button = px(app, 24.0f);
    const bool current = app->audio != NULL && app->audio_message_id == message->id;
    const bool loading = app->audio_pending_message_id == message->id;
    if (current && !audio_is_paused(app)) {
        boxed(app, x, y + (height - button) * 0.5f, button, button, focused ? C_PANEL : C_ACCENT);
        draw_pause_glyph(app, x, y + (height - button) * 0.5f, button, C_TEXT);
    } else if (loading) {
        boxed(app, x, y + (height - button) * 0.5f, button, button, focused ? C_PANEL : C_ACCENT);
        draw_pixel(app, "\xE2\x80\xA6", x + (button - pixel_width(app, "\xE2\x80\xA6")) * 0.5f, y + (height - pixel_height(app)) * 0.5f, C_TEXT);
    } else draw_play_button(app, x, y + (height - button) * 0.5f, button, focused);
    add_hit(app, x, y, width, height, HIT_MEDIA, message->id, 0U);
    float cursor = x + button + px(app, 8.0f);
    char right[32] = "";
    const int file = message->full_file_id > 0 ? message->full_file_id : message->file_id;
    const DownloadState state = media_state(app, file);
    const bool ready = media_path(app, file) != NULL;
    if (state == DOWNLOAD_ACTIVE)
        snprintf(right, sizeof(right), "%d%%", (int)(media_progress(app, file) * 100.0f));
    else if (state == DOWNLOAD_FAILED) copy_text(right, sizeof(right), "RETRY");
    else if (current) format_duration((int)audio_now(app), right, sizeof(right));
    else if (message->media_duration > 0) format_duration(message->media_duration, right, sizeof(right));
    else format_bytes(message->media_size, right, sizeof(right));
    const float right_width = pixel_width(app, right);
    const float limit = x + width - right_width - px(app, 8.0f);
    if (message->media_kind == MEDIA_VOICE) {
        const float u = (float)pixel_scale(app);
        const float mic_y = y + height * 0.5f;
        fill(app, cursor + 2.0f * u, mic_y - 6.0f * u, 4.0f * u, 7.0f * u, ink);
        fill(app, cursor, mic_y - 1.0f * u, 1.0f * u, 3.0f * u, ink);
        fill(app, cursor + 7.0f * u, mic_y - 1.0f * u, 1.0f * u, 3.0f * u, ink);
        fill(app, cursor + 1.0f * u, mic_y + 2.0f * u, 6.0f * u, 1.0f * u, ink);
        fill(app, cursor + 3.5f * u, mic_y + 3.0f * u, 1.0f * u, 3.0f * u, ink);
        cursor += 14.0f * u;
        const float bar = 2.0f * u;
        const float step = 3.0f * u;
        const size_t bars = (size_t)fmaxf(0.0f, (limit - cursor) / step);
        const double total = current ? audio_total(app) : 0.0;
        const float played = current && total > 0.0 ? (float)SDL_clamp(audio_now(app) / total, 0.0, 1.0) : (ready ? 1.0f : 0.55f);
        if (current) {
            add_hit(app, cursor, y, (float)bars * step, height, HIT_AUDIO_SEEK, message->id, 0U);
        }
        for (size_t i = 0; i < bars; ++i) {
            const size_t sample_index = message->waveform_count ? i * message->waveform_count / (bars ? bars : 1U) : 0U;
            const float level = message->waveform_count ? (float)message->waveform[sample_index] / 31.0f
                                                        : 0.25f + 0.5f * fabsf(sinf((float)i * 0.7f));
            const float bar_height = fmaxf(2.0f * u, level * 18.0f * u);
            const bool dark = (float)i < (float)bars * played;
            fill(app, cursor + (float)i * step, y + (height - bar_height) * 0.5f, bar, bar_height,
                 dark ? ink : (focused ? (SDL_Color){120, 120, 120, 255} : C_SOFT));
        }
    } else {
        const char *name = message->media_name[0] ? message->media_name : "Attachment";
        draw_fitted(app, app->font_bold, name, cursor, y + px(app, 1.0f), limit - cursor, ink, false);
        char detail[64];
        format_bytes(message->media_size, detail, sizeof(detail));
        if (state == DOWNLOAD_FAILED) copy_text(detail, sizeof(detail), "Download failed \xC2\xB7 open to retry");
        else if (detail[0] == '\0') copy_text(detail, sizeof(detail), ready ? "Ready" : "Open to download");
        if (current && audio_total(app) > 0.0) {
            const float fraction = (float)SDL_clamp(audio_now(app) / audio_total(app), 0.0, 1.0);
            const float bar_y = y + height * 0.5f + px(app, 6.0f);
            fill(app, cursor, bar_y, limit - cursor, px(app, 4.0f), focused ? (SDL_Color){90, 90, 90, 255} : C_ROW);
            fill(app, cursor, bar_y, (limit - cursor) * fraction, px(app, 4.0f), C_ACCENT);
            add_hit(app, cursor, bar_y - px(app, 6.0f), limit - cursor, px(app, 16.0f), HIT_AUDIO_SEEK, message->id, 0U);
        } else draw_fitted(app, app->font_small, detail, cursor, y + height * 0.5f + px(app, 1.0f), limit - cursor,
                           focused ? (SDL_Color){200, 200, 200, 255} : C_MUTED, true);
    }
    draw_pixel(app, right, x + width - right_width, y + (height - pixel_height(app)) * 0.5f, ink);
}

static void draw_message(App *app, Message *message, const ChatLayout *layout, const MessageGeometry *geometry,
                         float x, float y)
{
    const bool focused = (app->keyboard_focus == FOCUS_MESSAGES && app->keyboard_mode &&
                          message->id == app->focused_message_id) ||
                         (app->message_action_open && message->id == app->action_message_id) ||
                         message->id == app->details_message_id;
    const SDL_Color surface = focused ? C_LINE : (message->outgoing ? C_OUTGOING : C_BUBBLE);
    const SDL_Color ink = focused ? C_WHITE : C_TEXT;
    const SDL_Color muted = focused ? (SDL_Color){200, 200, 200, 255} : C_MUTED;
    const float w = geometry->width;
    const float h = geometry->height - (geometry->captioned ? geometry->media_height : 0.0f);
    const float pad_x = message_pad_x(app);
    const float pad_y = message_pad_y(app);
    if (message->service) {
        fill(app, x, y, w, h, focused ? C_LINE : (SDL_Color){214, 214, 214, 255});
        frame(app, x, y, w, h, 1.0f, focused ? C_ACCENT : C_LINE);
        add_hit(app, x, y, w, h, HIT_MESSAGE, message->id, 0U);
        (void)rich_layout(app, app->font, message->text, message->layout_key, x + px(app, 10.0f), y + px(app, 4.0f),
                          focused ? C_WHITE : C_TEXT, true, NULL);
        return;
    }
    if (geometry->bare) {
        const float image_x = message->outgoing ? x + w - geometry->image_width : x;
        draw_bare_media(app, message, geometry, geometry->captioned ? image_x : x, y, focused);
        if (!geometry->captioned) return;
        y += geometry->media_height; /* the rest goes into a bubble under the picture */
    }
    fill(app, x + px(app, 3.0f), y + px(app, 3.0f), w, h, C_LINE);
    fill(app, x, y, w, h, surface);
    frame(app, x, y, w, h, 2.0f, focused ? C_ACCENT : C_LINE);
    add_hit(app, x, y, w, h, HIT_MESSAGE, message->id, 0U);
    float cursor_y = y + pad_y;
    float content_x = x + pad_x;
    float content_w = geometry->inner_width;
    if (geometry->visual && !geometry->bare) {
        char album_title[64];
        if (geometry->album_count > 1U) snprintf(album_title, sizeof(album_title), "ALBUM \xC2\xB7 %zu", geometry->album_count);
        (void)draw_titlebar(app, x + 2.0f, y + 2.0f, w - 4.0f, geometry->album_count > 1U ? album_title : message->media_name, false, NULL);
        const float image_top = y + 2.0f + titlebar_height(app);
        fill(app, x + 2.0f, image_top, w - 4.0f, 2.0f, C_LINE);
        const float area_y = image_top + 2.0f;
        const float area_w = w - 4.0f;
        fill(app, x + 2.0f, area_y, area_w, geometry->image_height, (SDL_Color){188, 188, 188, 255});
        SDL_Texture *animated = geometry->album_count > 1U ? NULL : message_animation(app, message, NULL, NULL);
        SDL_Texture *thumb = geometry->album_count > 1U ? NULL :
                             (animated != NULL ? animated : media_card_texture(app, message, MEDIA_EDGE_CARD, NULL));
        if (geometry->album_count > 1U) {
            const size_t columns = geometry->album_count == 2U || geometry->album_count == 4U ? 2U : 3U;
            const float tile = floorf((area_w - (float)(columns - 1U) * 2.0f) / (float)columns);
            fill(app, x + 2.0f, area_y, area_w, geometry->image_height, C_LINE);
            for (size_t k = 0U; k < geometry->album_count; ++k) {
                const Message *member = &app->messages[geometry->album_first + k];
                const float tile_x = x + 2.0f + (float)(k % columns) * (tile + 2.0f);
                const float tile_y = area_y + (float)(k / columns) * (tile + 2.0f);
                fill(app, tile_x, tile_y, tile, tile, (SDL_Color){188, 188, 188, 255});
                SDL_Texture *piece = media_card_texture(app, member, MEDIA_EDGE_TILE, NULL);
                if (piece != NULL) {
                    float piece_w = 1.0f;
                    float piece_h = 1.0f;
                    (void)SDL_GetTextureSize(piece, &piece_w, &piece_h);
                    const float side = fminf(piece_w, piece_h);
                    const SDL_FRect source = {(piece_w - side) * 0.5f, (piece_h - side) * 0.5f, side, side};
                    (void)SDL_RenderTexture(app->renderer, piece, &source, &(SDL_FRect){tile_x, tile_y, tile, tile});
                } else {
                    const char *wait = media_state(app, member->file_id) == DOWNLOAD_FAILED ? "!" : "\xE2\x80\xA6";
                    draw_pixel(app, wait, tile_x + (tile - pixel_width(app, wait)) * 0.5f,
                               tile_y + (tile - pixel_height(app)) * 0.5f, C_TEXT);
                }
                if (member->media_kind == MEDIA_VIDEO) {
                    const char *play = "\xE2\x96\xB6";
                    boxed(app, tile_x + px(app, 4.0f), tile_y + px(app, 4.0f), px(app, 16.0f), px(app, 16.0f), C_PANEL);
                    draw_pixel(app, play, tile_x + px(app, 8.0f), tile_y + px(app, 8.0f), C_TEXT);
                    draw_duration_chip(app, member, tile_x, tile_y + tile);
                }
                add_hit(app, tile_x, tile_y, tile, tile, HIT_MEDIA, member->id, 0U);
            }
        } else if (thumb != NULL) {
            float source_w = 1.0f;
            float source_h = 1.0f;
            (void)SDL_GetTextureSize(thumb, &source_w, &source_h);
            const float scale = fminf(area_w / source_w, geometry->image_height / source_h);
            const float draw_w = source_w * scale;
            const float draw_h = source_h * scale;
            const SDL_FRect destination = {floorf(x + 2.0f + (area_w - draw_w) * 0.5f),
                                           floorf(area_y + (geometry->image_height - draw_h) * 0.5f), draw_w, draw_h};
            (void)SDL_RenderTexture(app->renderer, thumb, NULL, &destination);
        } else {
            const bool frameless = message->file_id <= 0; /* a video that came without any picture */
            const DownloadState thumb_state = media_state(app, message->file_id);
            const float middle = area_y + geometry->image_height * 0.5f;
            if (frameless) {
                /* The play mark says enough. */
            } else if (thumb_state == DOWNLOAD_FAILED) {
                const char *label = "LOAD FAILED";
                const char *hint = "OPEN TO RETRY";
                draw_pixel(app, label, x + (w - pixel_width(app, label)) * 0.5f, middle - pixel_height(app) - px(app, 3.0f), C_DANGER);
                draw_pixel(app, hint, x + (w - pixel_width(app, hint)) * 0.5f, middle + px(app, 3.0f), C_TEXT);
            } else {
                const float progress = media_progress(app, message->file_id);
                char label[32];
                if (thumb_state == DOWNLOAD_ACTIVE && progress > 0.0f)
                    snprintf(label, sizeof(label), "LOADING %d%%", (int)(progress * 100.0f));
                else copy_text(label, sizeof(label), "LOADING\xE2\x80\xA6");
                const float label_x = x + (w - pixel_width(app, label)) * 0.5f;
                if (progress > 0.0f) draw_pixel(app, label, label_x, middle - pixel_height(app) - px(app, 3.0f), C_TEXT);
                else motion_loading(app, label, label_x, middle - pixel_height(app) - px(app, 8.0f) + (motion_on(app) ? 0.0f : px(app, 5.0f)), C_TEXT);
                const float bar_w = fminf(area_w - px(app, 40.0f), px(app, 140.0f));
                const float bar_x = x + (w - bar_w) * 0.5f;
                frame(app, bar_x, middle + px(app, 3.0f), bar_w, px(app, 8.0f), (float)pixel_scale(app), C_LINE);
                fill(app, bar_x + 2.0f, middle + px(app, 3.0f) + 2.0f, (bar_w - 4.0f) * progress, px(app, 8.0f) - 4.0f, C_ACCENT);
            }
        }
        if (animated == NULL && (message->media_kind == MEDIA_VIDEO || message->media_kind == MEDIA_ANIMATION ||
            message->media_kind == MEDIA_VIDEO_NOTE)) {
            const float size = px(app, 26.0f);
            draw_play_button(app, x + (w - size) * 0.5f, area_y + (geometry->image_height - size) * 0.5f, size, false);
            draw_duration_chip(app, message, x + 2.0f, area_y + geometry->image_height);
        }
        if (geometry->album_count <= 1U) add_hit(app, x + 2.0f, area_y, area_w, geometry->image_height, HIT_MEDIA, message->id, 0U);
        const float info_y = area_y + geometry->image_height;
        fill(app, x + 2.0f, info_y, area_w, 2.0f, C_LINE);
        if (message->media_kind == MEDIA_DOCUMENT) {
            char size[32];
            format_bytes(message->media_size, size, sizeof(size));
            fill(app, x + 2.0f, info_y + 2.0f, area_w, geometry->info_height - 2.0f, focused ? C_LINE : C_PANEL);
            draw_fitted(app, app->font_small, size, x + px(app, 8.0f),
                        info_y + 2.0f + (geometry->info_height - 2.0f - font_line(app->font_small)) * 0.5f, w - px(app, 16.0f),
                        focused ? C_WHITE : C_TEXT, true);
        }
        if (message->full_file_id > 0 && message->full_file_id != message->file_id &&
            media_state(app, message->full_file_id) == DOWNLOAD_ACTIVE) {
            char loading[32];
            snprintf(loading, sizeof(loading), "LOADING %d%%", (int)(media_progress(app, message->full_file_id) * 100.0f));
            const float chip_w = pixel_width(app, loading) + px(app, 8.0f);
            const float chip_h = pixel_height(app) + px(app, 6.0f);
            fill(app, x + 2.0f + area_w - chip_w - px(app, 4.0f), info_y - chip_h - px(app, 4.0f), chip_w, chip_h, C_LINE);
            draw_pixel(app, loading, x + 2.0f + area_w - chip_w, info_y - chip_h - px(app, 1.0f), C_WHITE);
        }
        if (focused) fill(app, x + 2.0f, info_y, area_w, 2.0f, C_ACCENT);
        cursor_y = info_y + geometry->info_height + pad_y;
        content_x = x + pad_x;
        content_w = w - pad_x * 2.0f;
    }
    if (geometry->sender_height > 0.0f) {
        char sender[128];
        upper_copy(sender, sizeof(sender), message->sender);
        draw_pixel_fitted(app, sender, content_x, cursor_y, content_w, focused ? C_ACCENT : C_TEXT);
        cursor_y += geometry->sender_height;
    }
    if (geometry->forward_height > 0.0f) {
        char forward[160];
        snprintf(forward, sizeof(forward), "FWD \xC2\xB7 %s", message->forward_from);
        char upper[160];
        upper_copy(upper, sizeof(upper), forward);
        const bool original = message->forward_message_id != 0;
        draw_pixel_fitted(app, upper, content_x, cursor_y, content_w, original ? (focused ? C_ACCENT : C_LINK) : muted);
        if (original) add_hit(app, content_x, cursor_y - 2.0f, content_w, geometry->forward_height, HIT_FORWARD_ORIGIN, message->id, 0U);
        cursor_y += geometry->forward_height;
    }
    if (geometry->reply_height > 0.0f) {
        const float reply_h = geometry->reply_height - px(app, 4.0f);
        add_hit(app, content_x, cursor_y, content_w, reply_h, HIT_REPLY_QUOTE, message->id, 0U);
        const SDL_Color quote = focused ? (SDL_Color){58, 58, 58, 255}
                                        : (message->outgoing ? (SDL_Color){255, 206, 128, 255} : (SDL_Color){226, 226, 226, 255});
        fill(app, content_x, cursor_y, content_w, reply_h, quote);
        fill(app, content_x, cursor_y, px(app, 3.0f), reply_h, focused ? C_ACCENT : C_LINE);
        char reply_sender[128];
        upper_copy(reply_sender, sizeof(reply_sender), message->reply_sender);
        draw_pixel_fitted(app, reply_sender, content_x + px(app, 8.0f), cursor_y + px(app, 3.0f), content_w - px(app, 12.0f), ink);
        draw_fitted(app, app->font_small, message->reply_text[0] ? message->reply_text : "Message", content_x + px(app, 8.0f),
                    cursor_y + px(app, 4.0f) + pixel_height(app), content_w - px(app, 12.0f), muted, true);
        cursor_y += geometry->reply_height;
    }
    if (!geometry->visual && geometry->media_height > 0.0f) {
        draw_row_media(app, message, content_x, cursor_y, content_w, ink, focused);
        cursor_y += geometry->media_height + (message->text[0] ? px(app, 6.0f) : 0.0f);
    }
    const Message *caption = geometry->album_count > 1U ? &app->messages[geometry->caption_index] : message;
    if (caption->text[0]) {
        const float wrap = geometry->visual ? geometry->inner_width : caption->layout_key;
        const TextStyle style = {caption->spans, caption->span_count, caption->spoiler_revealed, caption->id};
        (void)styled_layout(app, app->font, caption->text, wrap, content_x, cursor_y, ink, true, NULL, &style);
        cursor_y += geometry->text_height;
    }
    if (geometry->reactions_height > 0.0f) {
        float chip_x = content_x;
        const float chips_y = cursor_y + px(app, 4.0f);
        const float chip_h = px(app, 20.0f);
        for (size_t i = 0; i < message->reaction_count; ++i) {
            char count[16];
            snprintf(count, sizeof(count), "%d", message->reaction_total[i]);
            const float emoji = emoji_pixels(app->font_small);
            const float chip_w = px(app, 4.0f) + emoji + px(app, 4.0f) + pixel_width(app, count) + px(app, 6.0f);
            const float chip_y = chips_y - motion_bounce(motion_item(app, MOTION_REACTION, message->id, i)) * px(app, 5.0f);
            if (chip_x + chip_w > content_x + content_w + 1.0f) break;
            boxed(app, chip_x, chip_y, chip_w, chip_h, message->reaction_chosen[i] ? C_ACCENT : C_PANEL);
            draw_rich_span(app, app->font_small, message->reaction_emoji[i], strlen(message->reaction_emoji[i]),
                           chip_x + px(app, 4.0f), chip_y + (chip_h - font_line(app->font_small)) * 0.5f, C_TEXT);
            draw_pixel(app, count, chip_x + px(app, 8.0f) + emoji, chip_y + (chip_h - pixel_height(app)) * 0.5f, C_TEXT);
            add_hit(app, chip_x, chips_y, chip_w, chip_h, HIT_REACTION, message->id, i);
            MotionItem *burst = motion_find(app, MOTION_BURST, message->id, i);
            if (burst != NULL) {
                burst->x = chip_x + chip_w * 0.5f;
                burst->y = chip_y;
            }
            chip_x += chip_w + px(app, 4.0f);
        }
        cursor_y += geometry->reactions_height;
    }
    if (geometry->comments_height > 0.0f) {
        const float line_y = cursor_y + px(app, 4.0f);
        dotted_line(app, content_x, content_x + content_w, line_y);
        char label[48];
        if (message->reply_count > 0)
            snprintf(label, sizeof(label), "%d COMMENT%s", message->reply_count, message->reply_count == 1 ? "" : "S");
        else copy_text(label, sizeof(label), "LEAVE A COMMENT");
        const float row = geometry->comments_height - px(app, 4.0f);
        const float text_y = line_y + (row - pixel_height(app)) * 0.5f + 1.0f;
        const SDL_Color link = focused ? C_ACCENT : C_LINK;
        draw_pixel(app, label, content_x, text_y, link);
        draw_pixel(app, ">", content_x + content_w - pixel_width(app, ">"), text_y, link);
        add_hit(app, content_x, line_y, content_w, row, HIT_COMMENTS, message->id, 0U);
        cursor_y += geometry->comments_height;
    }
    if (geometry->status_height > 0.0f) {
        const char *label = message->send_failed ? (message->retryable ? "FAILED \xC2\xB7 RETRY" : "FAILED") : "SENDING\xE2\x80\xA6";
        const float status_y = cursor_y + px(app, 4.0f);
        draw_pixel(app, label, content_x, status_y, message->send_failed ? (focused ? C_ACCENT : C_DANGER) : muted);
        if (message->send_failed && message->retryable)
            add_hit(app, content_x, status_y - 2.0f, pixel_width(app, label), pixel_height(app) + 4.0f, HIT_RETRY, message->id, 0U);
    }
    char meta[48];
    format_clock(message->date, meta, sizeof(meta));
    if (message->edit_date > 0) {
        const size_t used = strlen(meta);
        snprintf(meta + used, sizeof(meta) - used, " EDITED");
    }
    if (message->outgoing && !message->send_failed) {
        const size_t used = strlen(meta);
        const Chat *chat = find_chat(app, app->active_chat_id);
        const bool read = chat != NULL && message->id <= chat->last_read_outbox_message_id;
        snprintf(meta + used, sizeof(meta) - used, message->send_pending ? " \xE2\x80\xA6" :
                 (read ? " \xE2\x9C\x93\xE2\x9C\x93" : " \xE2\x9C\x93"));
    }
    const float meta_w = pixel_width(app, meta);
    const float meta_y = y + h - pixel_height(app) - px(app, 2.0f);
    const float meta_x = message->outgoing ? x - meta_w - px(app, 8.0f) : x + w + px(app, 9.0f);
    if (meta_x > layout->messages.x + 2.0f && meta_x + meta_w < layout->messages.x + layout->messages.w - 2.0f)
        draw_pixel(app, meta, meta_x, meta_y, (SDL_Color){30, 30, 30, 255});
    if (focused) {
        const char *marker = "\xE2\x96\xB6";
        const float marker_x = message->outgoing ? meta_x - pixel_width(app, marker) - px(app, 6.0f) : x - px(app, 12.0f);
        draw_pixel(app, marker, marker_x, y + (h - pixel_height(app)) * 0.5f, C_ACCENT);
    }
}

static void draw_divider_label(App *app, const Box *area, float y, const char *label)
{
    const float width = pixel_width(app, label) + px(app, 12.0f);
    const float x = area->x + (area->w - width) * 0.5f;
    dotted_line(app, area->x + px(app, 14.0f), x - px(app, 6.0f), y + px(app, 7.0f));
    dotted_line(app, x + width + px(app, 6.0f), area->x + area->w - px(app, 14.0f), y + px(app, 7.0f));
    boxed(app, x, y, width, px(app, 16.0f), C_ACCENT);
    draw_pixel(app, label, x + px(app, 6.0f), y + (px(app, 16.0f) - pixel_height(app)) * 0.5f, C_TEXT);
}

static void draw_sender_avatar(App *app, const Message *message, float x, float y, float size)
{
    if (message->sender_user_id != 0) {
        const User *user = find_user(app, message->sender_user_id);
        draw_identity_avatar(app, message->sender_user_id, user != NULL ? user->name : message->sender,
                             user != NULL ? user->photo_file_id : 0, x, y, size);
        return;
    }
    const Chat *chat = message->sender_chat_id != 0 ? find_chat(app, message->sender_chat_id) : NULL;
    draw_identity_avatar(app, message->sender_chat_id, chat != NULL ? chat->title : message->sender,
                         chat != NULL ? chat->photo_file_id : 0, x, y, size);
}

/* Deleted messages fold up in the place they had. Returns how much room they still take. */
static float draw_ghosts(App *app, const Box *area, int64_t below_id, float bottom)
{
    if (!motion_on(app)) return 0.0f;
    float used = 0.0f;
    for (size_t i = 0U; i < MAX_MOTION_GHOSTS; ++i) {
        const MotionGhost *ghost = &app->motion_ghosts[i];
        if (ghost->height <= 0.0f || ghost->below_id != below_id) continue;
        const float left = 1.0f - motion_progress(app, ghost->tick, 160U);
        if (left <= 0.0f) continue;
        const float width = ghost->width * left;
        const float height = ghost->height * left;
        const float x = ghost->outgoing ? area->x + area->w - px(app, 18.0f) - width : area->x + px(app, 18.0f);
        boxed(app, x, bottom - used - height, width, height, ghost->outgoing ? C_OUTGOING : C_BUBBLE);
        used += floorf((ghost->height + message_gap(app)) * left);
    }
    return used;
}

static void draw_bursts(App *app)
{
    static const float ways[6][2] = {{-1.0f, -0.4f}, {-0.6f, -0.9f}, {-0.1f, -1.2f}, {0.4f, -1.0f}, {0.9f, -0.7f}, {1.1f, -0.2f}};
    for (size_t i = 0U; i < MAX_MOTION_ITEMS; ++i) {
        const MotionItem *item = &app->motion_items[i];
        if (!item->active || item->kind != MOTION_BURST || item->y <= 0.0f) continue;
        const float progress = motion_item(app, MOTION_BURST, item->key, item->index);
        const Message *message = progress < 1.0f ? find_message(app, app->active_chat_id, item->key) : NULL;
        if (message == NULL || item->index >= message->reaction_count) continue;
        const char *emoji = message->reaction_emoji[item->index];
        const float reach = px(app, 10.0f) + px(app, 34.0f) * progress;
        for (size_t k = 0U; k < SDL_arraysize(ways); ++k)
            draw_rich_span(app, app->font_small, emoji, strlen(emoji), item->x + ways[k][0] * reach - emoji_pixels(app->font_small) * 0.5f,
                           item->y + ways[k][1] * reach, C_TEXT);
    }
}

void draw_messages(App *app, const ChatLayout *layout, Chat *active)
{
    const Box area = layout->messages;
    fill(app, area.x, area.y, area.w, area.h, C_CANVAS);
    if (app->topics_open) {
        draw_topics(app, area);
        return;
    }
    if (app->keyboard_mode && app->keyboard_focus == FOCUS_MESSAGES) reveal_focused_message(app);
    animate_message_scroll(app);
    if (app->message_count == 0U) {
        const char *empty = app->history_loading ? "LOADING MESSAGES\xE2\x80\xA6" :
                            (app->history_failed ? "COULDN'T LOAD MESSAGES \xC2\xB7 \xE2\x8F\x8E RETRY" : "NO MESSAGES YET");
        const float empty_x = area.x + (area.w - pixel_width(app, empty)) * 0.5f;
        if (app->history_loading) motion_loading(app, empty, empty_x, area.y + area.h * 0.45f, C_TEXT);
        else draw_pixel(app, empty, empty_x, area.y + area.h * 0.45f, app->history_failed ? C_DANGER : C_TEXT);
        if (app->history_failed)
            add_hit(app, empty_x, area.y + area.h * 0.45f - 4.0f, pixel_width(app, empty), pixel_height(app) + 8.0f, HIT_HISTORY_RETRY, 0, 0U);
        return;
    }
    if (app->message_scroll >= app->message_count) set_message_scroll(app, app->message_count - 1U);
    const size_t end = app->message_count - app->message_scroll;
    const SDL_Rect clip = {(int)area.x, (int)area.y, (int)area.w, (int)area.h};
    SDL_SetRenderClipRect(app->renderer, &clip);
    const size_t hit_start = app->hit_count;
    float bottom = roundf(area.y + area.h - px(app, 12.0f) + app->message_offset);
    if (app->message_scroll == 0U) bottom -= draw_ghosts(app, &area, 0, bottom);
    const float pad = px(app, 18.0f);
    const bool group = active->is_group || active->is_channel;
    const float avatar = px(app, 28.0f);
    const float avatar_column = group && !active->is_channel ? avatar + px(app, 8.0f) : 0.0f;
    size_t index = end;
    bool reached_top = false;
    while (index > 0U) {
        --index;
        if (album_hidden(app, index)) continue;
        Message *message = &app->messages[index];
        MessageGeometry geometry;
        message_geometry(app, message, layout, &geometry);
        const float arrived = motion_item(app, MOTION_ARRIVE, message->id, 0U);
        bottom += floorf((geometry.height + message_gap(app)) * (1.0f - arrived));
        const float top = bottom - geometry.height;
        const float x = message->service ? area.x + (area.w - geometry.width) * 0.5f :
                        (message->outgoing ? area.x + area.w - pad - geometry.width : area.x + pad + avatar_column);
        if (top < area.y + area.h && bottom > area.y) {
            const bool popping = arrived < 1.0f && message->outgoing && motion_full(app);
            if (popping) motion_scale(app, x + geometry.width, top + geometry.height, 0.5f + 0.5f * arrived, &clip);
            draw_message(app, message, layout, &geometry, x, top);
            if (popping) motion_unscale(app, &clip);
            if (selecting(app) && !message->service) {
                const float box = px(app, 12.0f);
                const float box_x = area.x + px(app, 3.0f);
                const float box_y = top + (geometry.height - box) * 0.5f;
                const bool ticked = selection_has(app, message->id);
                fill(app, box_x - 1.0f, box_y - 1.0f, box + 2.0f, box + 2.0f, C_CANVAS);
                boxed(app, box_x, box_y, box, box, ticked ? C_ACCENT : C_SEARCH);
                if (ticked) fill(app, box_x + box * 0.3f, box_y + box * 0.3f, box * 0.4f, box * 0.4f, C_LINE);
            }
            const Message *next = index + 1U < end ? &app->messages[index + 1U] : NULL;
            const bool run_end = next == NULL || next->outgoing || next->sender_user_id != message->sender_user_id ||
                                 next->sender_chat_id != message->sender_chat_id;
            if (avatar_column > 0.0f && !message->outgoing && !message->service && run_end)
                draw_sender_avatar(app, message, area.x + pad, bottom - avatar, avatar);
        }
        bottom = top - message_gap(app);
        bottom -= draw_ghosts(app, &area, message->id, bottom);
        if (unread_divider_height(app, index) > 0.0f) {
            draw_divider_label(app, &area, bottom - px(app, 16.0f), "NEW MESSAGES");
            bottom -= px(app, 16.0f) + message_gap(app);
        }
        if (bottom < area.y) break;
        if (index == 0U) reached_top = true;
    }
    if (reached_top && !app->history_exhausted) fill_history(app);
    if (reached_top && app->history_exhausted)
        draw_divider_label(app, &area, fmaxf(area.y + px(app, 6.0f), bottom - px(app, 16.0f)), "BEGINNING");
    else if (app->history_failed && app->history_older && bottom > area.y) {
        const char *failed = "COULDN'T LOAD OLDER \xC2\xB7 \xE2\x86\x91 RETRY";
        const float failed_x = area.x + (area.w - pixel_width(app, failed)) * 0.5f;
        draw_pixel(app, failed, failed_x, area.y + px(app, 8.0f), C_DANGER);
        add_hit(app, failed_x, area.y + px(app, 4.0f), pixel_width(app, failed), pixel_height(app) + 8.0f, HIT_HISTORY_RETRY, 0, 0U);
    } else if (app->history_loading && bottom > area.y)
        motion_loading(app, "LOADING OLDER\xE2\x80\xA6", area.x + (area.w - pixel_width(app, "LOADING OLDER\xE2\x80\xA6")) * 0.5f,
                   area.y + px(app, 8.0f), C_TEXT);
    draw_bursts(app);
    SDL_SetRenderClipRect(app->renderer, NULL);
    for (size_t i = hit_start; i < app->hit_count; ++i) {
        Hit *hit = &app->hits[i];
        const float top = fmaxf(hit->rect.y, area.y);
        const float bottom_edge = fminf(hit->rect.y + hit->rect.h, area.y + area.h);
        hit->rect.y = top;
        hit->rect.h = fmaxf(0.0f, bottom_edge - top);
    }
    draw_now_playing(app, &area);
    if (!messages_at_bottom(app) || !app->history_at_newest) {
        const char *label = active->unread_count > 0 ? "\xE2\x96\xBC NEW" : "\xE2\x96\xBC LATEST";
        const float bw = pixel_width(app, label) + px(app, 16.0f);
        const float bh = px(app, 22.0f);
        const float bx = area.x + area.w - bw - px(app, 12.0f);
        const float by = area.y + area.h - bh - px(app, 10.0f) - motion_bounce(motion_item(app, MOTION_NUDGE, 0, 0U)) * px(app, 8.0f);
        fill(app, bx + px(app, 3.0f), by + px(app, 3.0f), bw, bh, C_LINE);
        draw_button(app, bx, by, bw, bh, label, C_ACCENT);
        add_hit(app, bx, by, bw, bh, HIT_JUMP, 0, 0U);
        draw_focus(app, FOCUS_JUMP_LATEST, 0U, bx, by, bw, bh);
    }
}

float header_buttons_draw(App *app, const ChatLayout *layout, Chat *active)
{
    const char *labels[5] = {active->archive_member ? "UNARCHIVE" : "ARCHIVE", active->main_pinned ? "UNPIN" : "PIN",
                             "READ", "FIND", "\xE2\x80\xA6"};
    const bool choosing = selecting(app);
    if (choosing) {
        labels[0] = "FORWARD\xE2\x80\xA6";
        labels[1] = "CANCEL";
    }
    const float bar = titlebar_height(app);
    const float y = layout->right.y + 2.0f;
    float x = layout->right.x + layout->right.w - px(app, 6.0f);
    float positions[5];
    float widths[5];
    for (int i = 4; i >= 0; --i) {
        if (choosing ? i > 1 : i == 1 && active->archive_member) { widths[i] = 0.0f; positions[i] = x; continue; }
        widths[i] = pixel_width(app, labels[i]) + px(app, 10.0f);
        x -= widths[i];
        positions[i] = x;
        x -= px(app, 4.0f);
    }
    fill(app, x - px(app, 2.0f), y + 1.0f, layout->right.x + layout->right.w - x - px(app, 2.0f), bar - 2.0f, C_PANEL);
    for (int i = 0; i < 5; ++i) {
        if (widths[i] <= 0.0f) continue;
        const bool hovered = pointer_in(app, positions[i], y, widths[i], bar);
        const bool focused = app->keyboard_mode && app->keyboard_focus == FOCUS_HEADER && app->focus_index == (size_t)i;
        const Box face = motion_button(app, positions[i], y + 1.0f, widths[i], bar - 2.0f);
        fill(app, face.x, face.y, face.w, face.h, hovered || focused ? C_ACCENT : C_PANEL);
        frame(app, face.x, face.y, face.w, face.h, 1.0f, C_LINE);
        draw_pixel(app, labels[i], face.x + px(app, 5.0f), face.y - 1.0f + (bar - pixel_height(app)) * 0.5f, C_TEXT);
        add_hit(app, positions[i], y, widths[i], bar, HIT_HEADER, 0, (size_t)i);
    }
    return x;
}

void draw_composer(App *app, const ChatLayout *layout)
{
    const Box box = layout->composer;
    fill(app, box.x, box.y - 2.0f, box.w, 2.0f, C_LINE);
    fill(app, box.x, box.y, box.w, box.h, C_CANVAS);
    const float pad = px(app, 8.0f);
    const float control = box.h - pad * 2.0f;
    const float y = box.y + pad;
    float x = box.x + pad;
    const bool clip_hover = pointer_in(app, x, y, control, control);
    const Box attach = motion_button(app, x, y, control, control);
    boxed(app, attach.x, attach.y, control, control, clip_hover ? C_ACCENT : C_PANEL);
    draw_paperclip(app, attach.x + control * 0.5f, attach.y + control * 0.5f);
    add_hit(app, x, y, control, control, HIT_ATTACH_FILE, 0, 0U);
    draw_focus(app, FOCUS_COMPOSER, 1U, x, y, control, control);
    const char *send_label = app->editing_message_id != 0 ? "SAVE" : "SEND";
    const float send_w = pixel_width(app, send_label) + px(app, 30.0f);
    const float send_x = box.x + box.w - pad - send_w;
    const float photo_w = pixel_width(app, "IMG") + px(app, 18.0f);
    const float photo_x = send_x - px(app, 6.0f) - photo_w;
    const float picker_x = photo_x - px(app, 6.0f) - control;
    x += control + px(app, 6.0f);
    const float field_w = picker_x - px(app, 6.0f) - x;
    boxed(app, x, y, field_w, control, C_SEARCH);
    draw_composer_text(app, x + px(app, 10.0f), y + 2.0f, field_w - px(app, 20.0f), control - 4.0f);
    add_hit(app, x, y, field_w, control, HIT_COMPOSER, 0, 0U);
    draw_focus(app, FOCUS_COMPOSER, 2U, x, y, field_w, control);
    draw_picker_button(app, picker_x, y, control);
    draw_button(app, photo_x, y, photo_w, control, "IMG", C_PANEL);
    add_hit(app, photo_x, y, photo_w, control, HIT_ATTACH_PHOTO, 0, 0U);
    draw_focus(app, FOCUS_COMPOSER, 0U, photo_x, y, photo_w, control);
    const bool send_hover = pointer_in(app, send_x, y, send_w, control);
    const Box send = motion_button(app, send_x, y, send_w, control);
    const bool flash = motion_item(app, MOTION_SEND, 0, 0U) < 1.0f;
    boxed(app, send.x, send.y, send_w, control, flash ? C_WHITE : (send_hover ? C_PANEL : C_ACCENT));
    const float label_x = send.x + (send_w - pixel_width(app, send_label)) * 0.5f;
    const float label_y = send.y + (control - pixel_height(app)) * 0.5f;
    draw_pixel(app, send_label, label_x, label_y, C_TEXT);
    draw_pixel(app, send_label, label_x + 1.0f, label_y, C_TEXT);
    add_hit(app, send_x, y, send_w, control, HIT_SEND, 0, 0U);
    draw_focus(app, FOCUS_COMPOSER, 3U, send_x, y, send_w, control);
    if (layout->reply.h > 0.0f) {
        const Box reply = layout->reply;
        fill(app, reply.x, reply.y, reply.w, reply.h, C_PANEL);
        fill(app, reply.x, reply.y, reply.w, 2.0f, C_LINE);
        fill(app, reply.x + pad, reply.y + px(app, 6.0f), px(app, 3.0f), reply.h - px(app, 10.0f), C_ACCENT);
        char label[160];
        if (app->editing_message_id != 0) copy_text(label, sizeof(label), "EDITING MESSAGE");
        else {
            char sender[128];
            upper_copy(sender, sizeof(sender), app->reply_sender);
            snprintf(label, sizeof(label), "REPLY TO %s", sender);
        }
        const float cancel_w = pixel_width(app, "ESC CANCEL") + px(app, 14.0f);
        const float cancel_x = reply.x + reply.w - pad - cancel_w;
        const float text_x = reply.x + pad + px(app, 10.0f);
        const float label_w = fminf(pixel_width(app, label), (cancel_x - text_x) * 0.45f);
        draw_pixel_fitted(app, label, text_x, reply.y + (reply.h - pixel_height(app)) * 0.5f + 1.0f, label_w, C_TEXT);
        if (app->editing_message_id == 0)
            draw_fitted(app, app->font_small, app->reply_text, text_x + label_w + px(app, 10.0f),
                        reply.y + (reply.h - font_line(app->font_small)) * 0.5f + 1.0f,
                        cancel_x - text_x - label_w - px(app, 20.0f), C_MUTED, true);
        draw_button(app, cancel_x, reply.y + px(app, 5.0f), cancel_w, reply.h - px(app, 8.0f), "ESC CANCEL", C_PANEL);
        add_hit(app, cancel_x, reply.y + px(app, 5.0f), cancel_w, reply.h - px(app, 8.0f), HIT_REPLY_CANCEL, 0, 0U);
        draw_focus(app, FOCUS_REPLY_CANCEL, 0U, cancel_x, reply.y + px(app, 5.0f), cancel_w, reply.h - px(app, 8.0f));
    }
}
