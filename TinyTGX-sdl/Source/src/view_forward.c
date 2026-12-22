#include "forward.h"
#include "frame_stats.h"
#include "motion.h"
#include "state.h"
#include "text.h"
#include "ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static void tick_box(App *app, float x, float y, float size, bool ticked)
{
    boxed(app, x, y, size, size, ticked ? C_ACCENT : C_SEARCH);
    if (ticked) fill(app, x + size * 0.3f, y + size * 0.3f, size * 0.4f, size * 0.4f, C_LINE);
}

static void text_field(App *app, const Box *box, const char *text, const char *hint, bool focused)
{
    boxed(app, box->x, box->y, box->w, box->h, C_SEARCH);
    char shown[600];
    if (focused) frame_keep(app);
    snprintf(shown, sizeof(shown), "%s%s", text, focused && (app->demo_mode || (SDL_GetTicks() / 500U) % 2U == 0U) ? "|" : "");
    /* The end of a long comment matters while typing it. */
    const char *start = shown;
    while (*start != '\0' && rich_width(app, app->font_small, start, strlen(start)) > box->w - px(app, 16.0f)) {
        ++start;
        while (((unsigned char)*start & 0xC0U) == 0x80U) ++start;
    }
    draw_fitted(app, app->font_small, text[0] != '\0' || focused ? start : hint, box->x + px(app, 8.0f),
                box->y + (box->h - font_line(app->font_small)) * 0.5f, box->w - px(app, 14.0f), text[0] != '\0' ? C_TEXT : C_SOFT, true);
}

void draw_forward(App *app, float width, float height)
{
    if (!app->forward_open) return;
    const ChatLayout *layout = &app->layout;
    const float w = fminf(px(app, 480.0f), width - px(app, 32.0f));
    const float top = layout->status.h + px(app, 10.0f);
    const float h = fminf(px(app, 540.0f), height - layout->footer.h - px(app, 16.0f) - top);
    const float x = (width - w) * 0.5f;
    const float y = top + (height - layout->footer.h - px(app, 6.0f) - top - h) * 0.5f;
    add_hit(app, 0.0f, 0.0f, width, height, HIT_FORWARD_CLOSE, 0, 0U);
    add_hit(app, x, y, w, h, HIT_BLOCK, 0, 0U);
    char title[64];
    if (app->forward_count == 1U) copy_text(title, sizeof(title), "FORWARD MESSAGE");
    else snprintf(title, sizeof(title), "FORWARD %zu MESSAGES", app->forward_count);
    const Box body = draw_window(app, x, y, w, h, title, true, px(app, 6.0f));
    add_hit(app, x + 2.0f, y + 2.0f, px(app, 24.0f), titlebar_height(app), HIT_FORWARD_CLOSE, 0, 0U);
    fill(app, body.x, body.y, body.w, body.h, C_CANVAS);
    const float pad = px(app, 10.0f);
    const float field_h = px(app, 24.0f);
    const float left = body.x + pad;
    const float inner = body.w - pad * 2.0f;
    const Box search = {left, body.y + pad, inner, field_h};
    text_field(app, &search, app->forward_query, "type to search chats", app->forward_focus == FORWARD_LIST);
    add_hit(app, search.x, search.y, search.w, search.h, HIT_FORWARD_OPTION, 0, FORWARD_LIST);

    const float button_y = body.y + body.h - pad - field_h;
    const float comment_y = button_y - pad - field_h;
    const float option_y = comment_y - pad - px(app, 18.0f);
    const Box list = {left, search.y + field_h + px(app, 6.0f), inner, option_y - px(app, 8.0f) - search.y - field_h - px(app, 6.0f)};
    fill(app, list.x, list.y, list.w, list.h, C_PANEL);
    frame(app, list.x, list.y, list.w, list.h, 2.0f, C_LINE);
    int64_t ids[MAX_CHATS + 1];
    const size_t count = forward_chats(app, ids, SDL_arraysize(ids));
    const float row_h = px(app, 32.0f);
    const size_t rows = (size_t)fmaxf(1.0f, floorf((list.h - 4.0f) / row_h));
    app->forward_rows = rows;
    if (app->forward_selected >= count) app->forward_selected = count > 0U ? count - 1U : 0U;
    if (app->forward_selected < app->forward_scroll) app->forward_scroll = app->forward_selected;
    if (app->forward_selected >= app->forward_scroll + rows) app->forward_scroll = app->forward_selected + 1U - rows;
    if (count == 0U) draw_pixel(app, "NO CHATS FOUND", list.x + (list.w - pixel_width(app, "NO CHATS FOUND")) * 0.5f, list.y + list.h * 0.4f, C_MUTED);
    if (count > 0U) {
        const float at = motion_slide(app, SLIDE_FORWARD, 0, (float)app->forward_selected) - (float)app->forward_scroll;
        fill(app, list.x + 2.0f, list.y + 2.0f + SDL_clamp(at, 0.0f, (float)(rows - 1U)) * row_h, list.w - 4.0f, row_h, C_ACCENT);
    }
    for (size_t i = app->forward_scroll; i < count && i < app->forward_scroll + rows; ++i) {
        const float row_y = list.y + 2.0f + (float)(i - app->forward_scroll) * row_h;
        if (pointer_in(app, list.x, row_y, list.w, row_h)) fill(app, list.x + 2.0f, row_y, list.w - 4.0f, row_h, C_ACCENT);
        const float box = px(app, 14.0f);
        tick_box(app, list.x + px(app, 8.0f), row_y + (row_h - box) * 0.5f, box, forward_ticked(app, ids[i]));
        const float avatar = px(app, 24.0f);
        const float avatar_x = list.x + px(app, 30.0f);
        Chat *chat = find_chat(app, ids[i]);
        if (ids[i] == app->my_user_id) draw_bookmark_icon(app, avatar_x, row_y + (row_h - avatar) * 0.5f, avatar);
        else if (chat != NULL) draw_avatar(app, chat, avatar_x, row_y + (row_h - avatar) * 0.5f, avatar);
        const float name_x = avatar_x + avatar + px(app, 10.0f);
        draw_fitted(app, app->font_bold, forward_chat_name(app, ids[i]), name_x, row_y + (row_h - font_line(app->font_bold)) * 0.5f,
                    list.x + list.w - px(app, 8.0f) - name_x, C_TEXT, true);
        add_hit(app, list.x, row_y, list.w, row_h, HIT_FORWARD_CHAT, ids[i], i);
    }
    if (app->keyboard_mode && app->forward_focus == FORWARD_LIST) focus_outline(app, list.x, list.y, list.w, list.h);

    static const char *const labels[] = {"HIDE SENDER NAME", "HIDE CAPTIONS"};
    const bool on[] = {app->forward_hide_sender, app->forward_hide_captions};
    for (int i = 0; i < 2; ++i) {
        const float option_x = left + (float)i * inner * 0.5f;
        const float size = px(app, 16.0f);
        const float option_w = size + px(app, 8.0f) + pixel_width(app, labels[i]);
        tick_box(app, option_x, option_y, size, on[i]);
        draw_pixel(app, labels[i], option_x + size + px(app, 8.0f), option_y + (size - pixel_height(app)) * 0.5f, C_TEXT);
        add_hit(app, option_x, option_y, option_w, size, HIT_FORWARD_OPTION, 0, (size_t)(FORWARD_SENDER + i));
        if (app->forward_focus == FORWARD_SENDER + i)
            focus_outline(app, option_x - 3.0f, option_y - 3.0f, option_w + 6.0f, size + 6.0f);
    }
    const Box comment = {left, comment_y, inner, field_h};
    text_field(app, &comment, app->forward_comment, "add a comment", app->forward_focus == FORWARD_COMMENT);
    add_hit(app, comment.x, comment.y, comment.w, comment.h, HIT_FORWARD_OPTION, 0, FORWARD_COMMENT);
    if (app->forward_focus == FORWARD_COMMENT) focus_outline(app, comment.x, comment.y, comment.w, comment.h);
    const float button_w = (inner - pad) * 0.5f;
    draw_button(app, left, button_y, button_w, field_h, "ESC CANCEL", C_PANEL);
    add_hit(app, left, button_y, button_w, field_h, HIT_FORWARD_CLOSE, 0, 0U);
    char send[48];
    if (app->forward_queued) copy_text(send, sizeof(send), "CHECKING\xE2\x80\xA6");
    else if (app->forward_ticked_count > 1U) snprintf(send, sizeof(send), "\xE2\x8F\x8E FORWARD TO %zu CHATS", app->forward_ticked_count);
    else copy_text(send, sizeof(send), "\xE2\x8F\x8E FORWARD");
    draw_button(app, left + button_w + pad, button_y, button_w, field_h, send, C_ACCENT);
    add_hit(app, left + button_w + pad, button_y, button_w, field_h, HIT_FORWARD_OPTION, 0, FORWARD_SEND);
    if (app->forward_focus == FORWARD_SEND) focus_outline(app, left + button_w + pad, button_y, button_w, field_h);
}
