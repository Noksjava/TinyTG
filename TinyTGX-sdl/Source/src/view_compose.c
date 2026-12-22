#include "view_compose.h"
#include "frame_stats.h"
#include "motion.h"
#include "compose.h"
#include "media.h"
#include "playback.h"
#include "state.h"
#include "text.h"
#include "ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static float draw_tabs(App *app, const Box *body);
static float draw_strip(App *app, const Box *body, float y);
static void draw_grid(App *app, const Box *grid);
static void draw_cell(App *app, const PickerItem *item, float x, float y, float size, bool selected);
static void draw_centered_emoji(App *app, TTF_Font *font, const char *emoji, float x, float y, float size);

void draw_picker_button(App *app, float x, float y, float size)
{
    const bool hover = pointer_in(app, x, y, size, size);
    const Box face = motion_button(app, x, y, size, size);
    boxed(app, face.x, face.y, size, size, app->picker_open || hover ? C_ACCENT : C_PANEL);
    draw_centered_emoji(app, app->font_small, "\xF0\x9F\x99\x82", face.x, face.y, size);
    add_hit(app, x, y, size, size, HIT_PICKER_OPEN, 0, 0U);
    draw_focus(app, FOCUS_COMPOSER, 4U, x, y, size, size);
}

static void draw_centered_emoji(App *app, TTF_Font *font, const char *emoji, float x, float y, float size)
{
    const float width = rich_width(app, font, emoji, strlen(emoji));
    const float height = fmaxf(font_line(font), emoji_pixels(font));
    draw_rich_span(app, font, emoji, strlen(emoji), x + (size - width) * 0.5f, y + (size - height) * 0.5f, C_TEXT);
}

static float draw_tabs(App *app, const Box *body)
{
    static const char *const labels[PICKER_TABS] = {"EMOJI", "STICKERS", "GIFS"};
    const float pad = px(app, 8.0f);
    const float height = px(app, 22.0f);
    const float width = (body->w - pad * 2.0f - px(app, 8.0f)) / (float)PICKER_TABS;
    for (int tab = 0; tab < PICKER_TABS; ++tab) {
        const float x = body->x + pad + (float)tab * (width + px(app, 4.0f));
        const bool selected = app->picker_tab == tab;
        boxed(app, x, body->y + pad, width, height, selected ? C_ACCENT : C_PANEL);
        const float label_x = x + (width - pixel_width(app, labels[tab])) * 0.5f;
        draw_pixel(app, labels[tab], label_x, body->y + pad + (height - pixel_height(app)) * 0.5f, C_TEXT);
        add_hit(app, x, body->y + pad, width, height, HIT_PICKER_TAB, 0, (size_t)tab);
        if (app->keyboard_mode && app->picker_row == 0 && selected) focus_outline(app, x, body->y + pad, width, height);
    }
    return body->y + pad + height;
}

static float draw_strip(App *app, const Box *body, float y)
{
    const float pad = px(app, 8.0f);
    const float height = px(app, 20.0f);
    y += px(app, 6.0f);
    const float left = body->x + pad;
    const float right = body->x + body->w - pad;
    const size_t count = picker_strip_count(app);
    char label[96];
    if (app->picker_tab == PICKER_GIFS) {
        const float saved_w = pixel_width(app, "SAVED") + px(app, 16.0f);
        boxed(app, left, y, saved_w, height, app->picker_strip == 0U ? C_ACCENT : C_PANEL);
        draw_pixel(app, "SAVED", left + px(app, 8.0f), y + (height - pixel_height(app)) * 0.5f, C_TEXT);
        add_hit(app, left, y, saved_w, height, HIT_PICKER_STRIP, 0, 0U);
        if (app->keyboard_mode && app->picker_row == 1 && app->picker_strip == 0U) focus_outline(app, left, y, saved_w, height);
        const float field_x = left + saved_w + px(app, 6.0f);
        const float field_w = right - field_x;
        boxed(app, field_x, y, field_w, height, app->gif_query_editing ? C_SEARCH : (app->picker_strip == 1U ? C_ACCENT : C_PANEL));
        draw_magnifier(app, field_x + px(app, 6.0f), y + (height - px(app, 10.0f)) * 0.5f);
        const char *query = app->gif_query[0] != '\0' ? app->gif_query : "search gifs";
        char shown[96];
        if (app->gif_query_editing) frame_keep(app);
        snprintf(shown, sizeof(shown), "%s%s", query, app->gif_query_editing && ((SDL_GetTicks() / 500U) % 2U == 0U) ? "|" : "");
        draw_fitted(app, app->font_small, shown, field_x + px(app, 22.0f), y + (height - font_line(app->font_small)) * 0.5f,
                    field_w - px(app, 28.0f), app->gif_query[0] != '\0' ? C_TEXT : C_SOFT, true);
        add_hit(app, field_x, y, field_w, height, HIT_PICKER_STRIP, 0, 1U);
        if (app->keyboard_mode && app->picker_row == 1 && app->picker_strip == 1U) focus_outline(app, field_x, y, field_w, height);
        return y + height;
    }
    float widths[MAX_STICKER_PACKS + 16];
    const size_t shown = SDL_min(count, sizeof(widths) / sizeof(widths[0]));
    for (size_t i = 0U; i < shown; ++i) {
        picker_strip_label(app, i, label, sizeof(label));
        widths[i] = fminf(pixel_width(app, label), px(app, 120.0f)) + px(app, 16.0f);
    }
    float start = 0.0f;
    float before = 0.0f;
    for (size_t i = 0U; i < app->picker_strip && i < shown; ++i) before += widths[i] + px(app, 4.0f);
    const float selected_w = app->picker_strip < shown ? widths[app->picker_strip] : 0.0f;
    if (before + selected_w > right - left) start = before + selected_w - (right - left);
    const SDL_Rect clip = {(int)left, (int)y - 2, (int)(right - left), (int)height + 4};
    SDL_SetRenderClipRect(app->renderer, &clip);
    float x = left - start;
    for (size_t i = 0U; i < shown; ++i) {
        const float w = widths[i];
        if (x + w >= left && x <= right) {
            picker_strip_label(app, i, label, sizeof(label));
            const bool selected = app->picker_strip == i;
            const bool linked = app->picker_tab == PICKER_STICKERS && i > 0U && !app->sticker_packs[i - 1U].installed;
            boxed(app, x, y, w, height, selected ? C_ACCENT : (linked ? C_ARCHIVE : C_PANEL));
            draw_pixel_fitted(app, label, x + px(app, 8.0f), y + (height - pixel_height(app)) * 0.5f, w - px(app, 16.0f), C_TEXT);
            const float hit_x = fmaxf(x, left);
            add_hit(app, hit_x, y, fminf(x + w, right) - hit_x, height, HIT_PICKER_STRIP, 0, i);
            if (app->keyboard_mode && app->picker_row == 1 && selected) focus_outline(app, x, y, w, height);
        }
        x += w + px(app, 4.0f);
    }
    SDL_SetRenderClipRect(app->renderer, NULL);
    return y + height;
}

/* Sizes are the texture's own, so cropping works for stills and moving pictures alike. */
static SDL_Texture *item_texture(App *app, const PickerItem *item, float *width, float *height)
{
    SDL_Texture *texture = picker_animation(app, item, NULL, NULL);
    if (texture == NULL && item->preview_file_id != 0)
        texture = media_texture(app, item->preview_file_id, MEDIA_EDGE_STICKER, MEDIA_PRIORITY_CARD, NULL, NULL);
    if (texture != NULL) (void)SDL_GetTextureSize(texture, width, height);
    return texture;
}

static void draw_cell(App *app, const PickerItem *item, float x, float y, float size, bool selected)
{
    if (selected) {
        fill(app, x, y, size, size, C_ACCENT);
        frame(app, x, y, size, size, 2.0f, C_LINE);
    }
    if (app->picker_tab == PICKER_EMOJI) {
        draw_centered_emoji(app, app->font_title, item->emoji, x, y, size);
        return;
    }
    const float inset = px(app, 4.0f);
    float width = 0.0f;
    float height = 0.0f;
    SDL_Texture *texture = item_texture(app, item, &width, &height);
    if (texture != NULL && width > 0.0f && height > 0.0f) {
        const bool gif = app->picker_tab == PICKER_GIFS;
        const float room = size - (gif ? 4.0f : inset * 2.0f);
        const float scale = gif ? fmaxf(room / width, room / height) : fminf(room / width, room / height);
        const float w = fminf(room, width * scale);
        const float h = fminf(room, height * scale);
        const SDL_FRect source = {(width - w / scale) * 0.5f, (height - h / scale) * 0.5f, w / scale, h / scale};
        const SDL_FRect dest = {x + (size - w) * 0.5f, y + (size - h) * 0.5f, w, h};
        SDL_RenderTexture(app->renderer, texture, &source, &dest);
        if (app->picker_tab == PICKER_GIFS) {
            const float tag_w = pixel_width(app, "GIF") + px(app, 6.0f);
            fill(app, dest.x + 2.0f, dest.y + dest.h - pixel_height(app) - px(app, 6.0f), tag_w, pixel_height(app) + px(app, 4.0f), C_LINE);
            draw_pixel(app, "GIF", dest.x + 2.0f + px(app, 3.0f), dest.y + dest.h - pixel_height(app) - px(app, 4.0f), C_WHITE);
        }
        return;
    }
    if (app->picker_tab == PICKER_STICKERS && item->emoji[0] != '\0') {
        draw_centered_emoji(app, app->font_title, item->emoji, x, y, size);
        return;
    }
    frame(app, x + inset, y + inset, size - inset * 2.0f, size - inset * 2.0f, 1.0f, C_SOFT);
    const char *label = app->picker_tab == PICKER_GIFS ? "GIF" : "\xE2\x80\xA6";
    draw_pixel(app, label, x + (size - pixel_width(app, label)) * 0.5f, y + (size - pixel_height(app)) * 0.5f, C_MUTED);
}

static void draw_grid(App *app, const Box *grid)
{
    /* Small windows get fewer, bigger cells; the row always fills the width. */
    const bool small = grid->w < px(app, 420.0f);
    const float wanted = px(app, app->picker_tab == PICKER_EMOJI ? 40.0f : (small ? 92.0f : 80.0f));
    const float room = grid->w - px(app, 6.0f);
    const size_t columns = SDL_max(1U, (size_t)floorf(room / wanted));
    const float cell = floorf(fminf(room / (float)columns, fmaxf(grid->h / 2.0f, px(app, 48.0f)))); /* at least two rows */
    const size_t rows = SDL_max(1U, (size_t)floorf(grid->h / cell));
    app->picker_columns = columns;
    app->picker_rows = rows;
    const float used_w = (float)columns * cell;
    const float origin_x = grid->x + (grid->w - used_w) * 0.5f;
    if (app->picker_item_count == 0U) {
        const char *message = app->picker_loading ? "LOADING\xE2\x80\xA6" :
            app->picker_tab == PICKER_EMOJI ? "NO RECENT EMOJI YET" :
            app->picker_tab == PICKER_STICKERS ? (app->picker_strip == 0U ? "NO RECENT STICKERS" : "THIS PACK IS EMPTY") :
            (app->picker_strip == 0U ? "NO SAVED GIFS" : (app->gif_query[0] != '\0' ? "NO GIFS FOUND" : "TYPE TO SEARCH GIFS"));
        const float message_x = grid->x + (grid->w - pixel_width(app, message)) * 0.5f;
        if (app->picker_loading) motion_loading(app, message, message_x, grid->y + grid->h * 0.4f, C_MUTED);
        else draw_pixel(app, message, message_x, grid->y + grid->h * 0.4f, C_MUTED);
        return;
    }
    const size_t first = app->picker_scroll * columns;
    const size_t last = SDL_min(app->picker_item_count, first + rows * columns);
    picker_animation_budget(app);
    const bool chosen = app->picker_index >= first && app->picker_index < last;
    for (size_t step = first; step < last; ++step) {
        /* The chosen item goes first, so it's always among those that move. */
        const size_t i = !chosen ? step : (step == first ? app->picker_index : (step <= app->picker_index ? step - 1U : step));
        const size_t slot = i - first;
        const float x = origin_x + (float)(slot % columns) * cell;
        const float y = grid->y + (float)(slot / columns) * cell;
        const bool selected = i == app->picker_index && (app->picker_row == 2 || !app->keyboard_mode);
        draw_cell(app, &app->picker_items[i], x, y, cell, selected && app->keyboard_mode);
        if (!app->keyboard_mode && pointer_in(app, x, y, cell, cell)) frame(app, x, y, cell, cell, 2.0f, C_LINE);
        add_hit(app, x, y, cell, cell, HIT_PICKER_CELL, 0, i);
    }
    const size_t total_rows = (app->picker_item_count + columns - 1U) / columns;
    if (total_rows > rows) {
        const float track_x = grid->x + grid->w - px(app, 4.0f);
        fill(app, track_x, grid->y, px(app, 3.0f), grid->h, C_ROW);
        const float thumb_h = fmaxf(px(app, 16.0f), grid->h * (float)rows / (float)total_rows);
        const float thumb_y = grid->y + (grid->h - thumb_h) * (float)app->picker_scroll / (float)(total_rows - rows);
        fill(app, track_x, thumb_y, px(app, 3.0f), thumb_h, C_LINE);
    }
}

static void draw_picker_preview(App *app, const ChatLayout *layout)
{
    if (app->picker_index >= app->picker_item_count) { app->picker_preview = false; return; }
    const PickerItem *item = &app->picker_items[app->picker_index];
    const Box pane = layout->right_body;
    const float margin = px(app, 12.0f);
    const float room_w = pane.w - margin * 2.0f;
    const float room_h = layout->composer.y - pane.y - margin * 2.0f;
    const float w = fminf(px(app, 460.0f), room_w);
    const float h = fminf(px(app, 420.0f), room_h);
    const float x = pane.x + (pane.w - w) * 0.5f;
    const float y = pane.y + margin + (room_h - h) * 0.5f;
    app->picker_area = (Box){x, y, w, h};
    add_hit(app, x, y, w, h, HIT_BLOCK, 0, 0U);
    const Box body = draw_window(app, x, y, w, h, app->picker_tab == PICKER_GIFS ? "SEND THIS GIF?" : "SEND THIS STICKER?", true, px(app, 6.0f));
    fill(app, body.x, body.y, body.w, body.h, C_CANVAS);
    const float pad = px(app, 12.0f);
    const float button_h = px(app, 26.0f);
    const Box area = {body.x + pad, body.y + pad, body.w - pad * 2.0f, body.h - button_h - pad * 3.0f};
    picker_animation_budget(app);
    float width = 0.0f;
    float height = 0.0f;
    SDL_Texture *texture = item_texture(app, item, &width, &height);
    if (texture != NULL && width > 0.0f && height > 0.0f) {
        const float scale = fminf(area.w / width, area.h / height);
        const SDL_FRect dest = {floorf(area.x + (area.w - width * scale) * 0.5f), floorf(area.y + (area.h - height * scale) * 0.5f),
                                width * scale, height * scale};
        SDL_RenderTexture(app->renderer, texture, NULL, &dest);
    } else if (item->emoji[0] != '\0') draw_centered_emoji(app, app->font_title, item->emoji, area.x + (area.w - area.h) * 0.5f, area.y, area.h);
    else draw_pixel(app, "GIF", area.x + (area.w - pixel_width(app, "GIF")) * 0.5f, area.y + area.h * 0.5f, C_TEXT);
    const float button_w = (body.w - pad * 3.0f) * 0.5f;
    const float button_y = body.y + body.h - button_h - pad;
    draw_button(app, body.x + pad, button_y, button_w, button_h, "ESC CANCEL", C_PANEL);
    add_hit(app, body.x + pad, button_y, button_w, button_h, HIT_PICKER_BACK, 0, 0U);
    draw_button(app, body.x + pad * 2.0f + button_w, button_y, button_w, button_h, "\xE2\x8F\x8E SEND", C_ACCENT);
    add_hit(app, body.x + pad * 2.0f + button_w, button_y, button_w, button_h, HIT_PICKER_SEND, 0, 0U);
}

void draw_picker(App *app, const ChatLayout *layout)
{
    if (!app->picker_open) return;
    const Box composer = layout->composer;
    const Box pane = layout->right_body;
    const float margin = px(app, 8.0f);
    if (app->picker_preview) { draw_picker_preview(app, layout); return; }
    const float room_w = pane.w - margin * 2.0f;
    const float room_h = composer.y - pane.y - margin * 2.0f;
    const float w = fminf(fmaxf(px(app, 440.0f), fminf(room_w * 0.62f, px(app, 760.0f))), room_w);
    const float h = fminf(fmaxf(px(app, 330.0f), fminf(room_h * 0.62f, px(app, 560.0f))), room_h);
    const float x = pane.x + pane.w - margin - w;
    const float y = composer.y - margin - h;
    app->picker_area = (Box){x, y, w, h};
    add_hit(app, x, y, w, h, HIT_BLOCK, 0, 0U);
    const Box body = draw_window(app, x, y, w, h, "EMOJI \xC2\xB7 STICKERS \xC2\xB7 GIFS", true, px(app, 4.0f));
    fill(app, body.x, body.y, body.w, body.h, C_PANEL);
    float top = draw_tabs(app, &body);
    top = draw_strip(app, &body, top);
    const float hint_h = pixel_height(app) + px(app, 10.0f);
    const Box grid = {body.x + px(app, 6.0f), top + px(app, 6.0f), body.w - px(app, 12.0f),
                      body.y + body.h - hint_h - top - px(app, 8.0f)};
    fill(app, grid.x, grid.y, grid.w, grid.h, C_SEARCH);
    frame(app, grid.x, grid.y, grid.w, grid.h, 1.0f, C_LINE);
    const SDL_Rect clip = {(int)grid.x, (int)grid.y, (int)grid.w, (int)grid.h};
    SDL_SetRenderClipRect(app->renderer, &clip);
    draw_grid(app, &grid);
    SDL_SetRenderClipRect(app->renderer, NULL);
    const PickerItem *item = app->picker_index < app->picker_item_count ? &app->picker_items[app->picker_index] : NULL;
    const char *hint = app->gif_query_editing ? "TYPE \xC2\xB7 \xE2\x8F\x8E SEARCH \xC2\xB7 ESC DONE" :
        app->picker_row < 2 ? "\xE2\x86\x90\xE2\x86\x92 CHOOSE \xC2\xB7 \xE2\x86\x93 ITEMS \xC2\xB7 TAB NEXT \xC2\xB7 ESC CLOSE" :
        app->picker_tab == PICKER_EMOJI ? "\xE2\x8F\x8E INSERT \xC2\xB7 ESC CLOSE" :
        app->preview_before_send ? "\xE2\x8F\x8E PREVIEW \xC2\xB7 ESC CLOSE" : "\xE2\x8F\x8E SEND \xC2\xB7 ESC CLOSE";
    float hint_x = body.x + px(app, 8.0f);
    const float hint_y = body.y + body.h - hint_h + px(app, 4.0f);
    if (app->picker_row == 2 && app->picker_tab == PICKER_STICKERS && item != NULL && item->emoji[0] != '\0') {
        draw_rich_span(app, app->font_small, item->emoji, strlen(item->emoji), hint_x, hint_y - px(app, 3.0f), C_TEXT);
        hint_x += rich_width(app, app->font_small, item->emoji, strlen(item->emoji)) + px(app, 8.0f);
    }
    draw_pixel(app, hint, hint_x, hint_y, C_MUTED);
}
