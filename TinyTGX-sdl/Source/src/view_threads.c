#include "view_threads.h"
#include "motion.h"

#include "state.h"
#include "text.h"
#include "threads.h"
#include "ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static void draw_topic_icon(App *app, const Topic *topic, float x, float y, float size)
{
    const SDL_Color color = {(Uint8)((topic->color >> 16) & 0xFFU), (Uint8)((topic->color >> 8) & 0xFFU),
                             (Uint8)(topic->color & 0xFFU), 255};
    boxed(app, x, y, size, size, topic->general ? C_PANEL : color);
    char letter[8] = "#";
    if (!topic->general && topic->name[0] != '\0') {
        size_t length = 1U;
        const unsigned char first = (unsigned char)topic->name[0];
        if (first >= 0xF0U) length = 4U;
        else if (first >= 0xE0U) length = 3U;
        else if (first >= 0xC0U) length = 2U;
        char raw[8] = "";
        memcpy(raw, topic->name, length);
        upper_copy(letter, sizeof(letter), raw);
    }
    draw_pixel(app, letter, x + (size - pixel_width(app, letter)) * 0.5f, y + (size - pixel_height(app)) * 0.5f, C_TEXT);
}

void draw_topics(App *app, Box area)
{
    const float row_h = px(app, 54.0f);
    const float pad = px(app, 18.0f);
    const float list_y = area.y + px(app, 10.0f);
    const float list_h = area.h - px(app, 20.0f);
    const float content = (float)app->topic_count * row_h;
    const float max_scroll = fmaxf(0.0f, content - list_h);
    if (app->topics_reveal && app->topic_count > 0U) {
        const float top = (float)app->topic_selected * row_h;
        if (top < app->topic_scroll) app->topic_scroll = top;
        else if (top + row_h > app->topic_scroll + list_h) app->topic_scroll = top + row_h - list_h;
        app->topics_reveal = false;
    }
    app->topic_scroll = SDL_clamp(app->topic_scroll, 0.0f, max_scroll);
    if (app->topic_count == 0U) {
        const char *empty = app->topics_loading ? "LOADING TOPICS\xE2\x80\xA6" : "NO TOPICS \xC2\xB7 \xE2\x8F\x8E RELOAD";
        const float empty_x = area.x + (area.w - pixel_width(app, empty)) * 0.5f;
        if (app->topics_loading) motion_loading(app, empty, empty_x, area.y + area.h * 0.45f, C_TEXT);
        else draw_pixel(app, empty, empty_x, area.y + area.h * 0.45f, C_TEXT);
        return;
    }
    if (!app->topics_loading && !app->topics_exhausted && app->topic_scroll + list_h + row_h * 4.0f >= content)
        request_topics(app, true);
    const SDL_Rect clip = {(int)area.x, (int)list_y, (int)area.w, (int)list_h};
    SDL_SetRenderClipRect(app->renderer, &clip);
    const float x = area.x + pad;
    const float w = area.w - pad * 2.0f;
    const bool keyboard = app->keyboard_focus == FOCUS_MESSAGES;
    const size_t first = (size_t)(app->topic_scroll / row_h);
    for (size_t i = first; i < app->topic_count; ++i) {
        const float y = list_y + (float)i * row_h - app->topic_scroll;
        if (y > list_y + list_h) break;
        const Topic *topic = &app->topics[i];
        const bool selected = keyboard && i == app->topic_selected;
        const bool hovered = pointer_in(app, x, fmaxf(y, list_y), w, row_h - px(app, 6.0f));
        shadowed_panel(app, x, y, w, row_h - px(app, 8.0f), selected ? C_ACCENT : (hovered ? C_SEARCH : C_BUBBLE), px(app, 3.0f));
        add_hit(app, x, fmaxf(y, list_y), w, fminf(row_h - px(app, 6.0f), list_y + list_h - fmaxf(y, list_y)), HIT_TOPIC_ROW, topic->id, i);
        const float icon = row_h - px(app, 24.0f);
        const float icon_x = x + px(app, 10.0f);
        const float inner_h = row_h - px(app, 8.0f);
        draw_topic_icon(app, topic, icon_x, y + (inner_h - icon) * 0.5f, icon);
        const float text_x = icon_x + icon + px(app, 12.0f);
        float right = x + w - px(app, 12.0f);
        const float badge_y = y + px(app, 8.0f);
        if (topic->unread > 0) {
            char unread[16];
            if (topic->unread > 999) copy_text(unread, sizeof(unread), "999+");
            else snprintf(unread, sizeof(unread), "%d", topic->unread);
            draw_badge(app, unread, right, badge_y, selected);
            right -= pixel_width(app, unread) + px(app, 14.0f);
        } else if (topic->last_date > 0) {
            char clock[16];
            format_clock(topic->last_date, clock, sizeof(clock));
            draw_pixel(app, clock, right - pixel_width(app, clock), badge_y + px(app, 3.0f), C_MUTED);
            right -= pixel_width(app, clock) + px(app, 8.0f);
        }
        if (topic->closed) {
            draw_pixel(app, "CLOSED", right - pixel_width(app, "CLOSED"), badge_y + px(app, 3.0f), C_DANGER);
            right -= pixel_width(app, "CLOSED") + px(app, 8.0f);
        }
        if (topic->pinned) {
            const char *pin = "\xF0\x9F\x93\x8C";
            draw_pixel(app, pin, right - pixel_width(app, pin), badge_y + px(app, 3.0f), C_TEXT);
            right -= pixel_width(app, pin) + px(app, 6.0f);
        }
        draw_fitted(app, app->font_bold, topic->name[0] ? topic->name : "Topic", text_x,
                    y + inner_h * 0.5f - font_line(app->font_bold) - 1.0f, right - text_x, C_TEXT, false);
        draw_fitted(app, app->font_small, topic->preview[0] ? topic->preview : "No messages yet", text_x,
                    y + inner_h * 0.5f + 1.0f, x + w - px(app, 12.0f) - text_x, selected ? C_TEXT : C_MUTED, true);
        if (selected) focus_outline(app, x + 2.0f, y + 2.0f, w - 4.0f, row_h - px(app, 12.0f));
    }
    if (app->topics_loading) {
        const float end_y = list_y + content - app->topic_scroll;
        if (end_y + px(app, 20.0f) <= list_y + list_h)
            motion_loading(app, "LOADING TOPICS\xE2\x80\xA6", x, end_y + px(app, 6.0f), C_TEXT);
    }
    SDL_SetRenderClipRect(app->renderer, NULL);
}
