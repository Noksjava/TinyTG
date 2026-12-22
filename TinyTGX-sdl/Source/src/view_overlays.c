#include "view_overlays.h"
#include "media.h"
#include "actions.h"
#include "chat_actions.h"
#include "view_profile.h"
#include "view_compose.h"
#include "layout.h"
#include "state.h"
#include "viewer.h"
#include "forward.h"
#include "motion.h"
#include "view_playback.h"
#include "text.h"
#include "ui.h"
#include "view_chats.h"
#include "view_messages.h"
#include "threads.h"

#include <math.h>

static MenuGeometry context_menu_geometry(App *app, const Message *message, float width, float height);
static void draw_context_menu(App *app, float width, float height);
static void draw_details(App *app, const ChatLayout *layout);
static void draw_misc_menu(App *app);
static Box search_panel_box(App *app);
static float search_row_height(const App *app);
static void draw_message_search_panel(App *app);
static Box delete_modal_box(App *app, float width, float height);
static void draw_delete_modal(App *app, float width, float height);
static void draw_chat_menu(App *app, float width, float height);
static void draw_leave_modal(App *app, float width, float height);

static MenuGeometry context_menu_geometry(App *app, const Message *message, float width, float height)
{
    MenuGeometry menu;
    menu.rows = message_action_count(app, message);
    menu.row = px(app, 22.0f);
    menu.w = px(app, 190.0f);
    menu.separator = message->can_delete;
    const float menu_h = (float)menu.rows * menu.row + px(app, 8.0f) + (menu.separator ? px(app, 6.0f) : 0.0f);
    menu.x = fminf(app->action_menu_x, width - menu.w - px(app, 14.0f));
    menu.y = fminf(app->action_menu_y, height - menu_h - px(app, 30.0f));
    if (menu.y < px(app, 26.0f)) menu.y = px(app, 26.0f);
    return menu;
}

static void draw_context_menu(App *app, float width, float height)
{
    if (!app->message_action_open) return;
    Message *target = find_message(app, app->active_chat_id, app->action_message_id);
    if (target == NULL) { app->message_action_open = false; return; }
    const MenuGeometry menu = context_menu_geometry(app, target, width, height);
    const float menu_h = (float)menu.rows * menu.row + px(app, 8.0f) + (menu.separator ? px(app, 6.0f) : 0.0f);
    shadowed_panel(app, menu.x, menu.y, menu.w, menu_h, C_PANEL, px(app, 6.0f));
    add_hit(app, menu.x, menu.y, menu.w + px(app, 6.0f), menu_h + px(app, 6.0f), HIT_BLOCK, 0, 0U);
    float y = menu.y + px(app, 4.0f);
    const char *chosen = "";
    const bool below_line = menu.separator && message_action_at(app, target, app->menu_selection, &chosen) == ACTION_DELETE;
    const float highlight = px(app, 4.0f) + (float)app->menu_selection * menu.row + (below_line ? px(app, 6.0f) : 0.0f);
    fill(app, menu.x + 2.0f, menu.y + motion_slide(app, SLIDE_MESSAGE_MENU, 0, highlight), menu.w - 4.0f, menu.row, C_ACCENT);
    for (size_t row = 0U; row < menu.rows; ++row) {
        const char *label = "";
        const int action = message_action_at(app, target, row, &label);
        if (action == ACTION_DELETE && menu.separator) {
            dotted_line(app, menu.x + px(app, 8.0f), menu.x + menu.w - px(app, 8.0f), y + px(app, 2.0f));
            y += px(app, 6.0f);
        }
        if (pointer_in(app, menu.x, y, menu.w, menu.row)) app->menu_selection = row;
        draw_pixel(app, label, menu.x + px(app, 12.0f), y + (menu.row - pixel_height(app)) * 0.5f,
                   action == ACTION_DELETE && row != app->menu_selection ? C_DANGER : C_TEXT);
        char number[24];
        if (row < 9U) snprintf(number, sizeof(number), "%u%s", (unsigned)(row + 1U),
                               action == ACTION_REACT || action == ACTION_DETAILS ? " \xC2\xBB" : "");
        else number[0] = '\0';
        draw_pixel(app, number, menu.x + menu.w - pixel_width(app, number) - px(app, 12.0f),
                   y + (menu.row - pixel_height(app)) * 0.5f, C_TEXT);
        add_hit(app, menu.x, y, menu.w, menu.row, HIT_MENU_ITEM, target->id, row);
        y += menu.row;
    }
}

static void draw_details(App *app, const ChatLayout *layout)
{
    if (app->details_message_id == 0) return;
    Message *message = find_message(app, app->active_chat_id, app->details_message_id);
    if (message == NULL) { app->details_message_id = 0; return; }
    const float w = fminf(px(app, 320.0f), layout->messages.w - px(app, 40.0f));
    static const char *const kinds[] = {"", "photo", "video", "GIF", "sticker", "voice message", "audio", "file", "video message"};
    const bool file = message->media_kind > MEDIA_NONE && message->media_kind <= MEDIA_VIDEO_NOTE;
    char name[160] = "";
    char bytes[32] = "";
    char pixels[32] = "";
    char length[24] = "";
    if (file) {
        copy_text(name, sizeof(name), message->media_named ? message->media_name : "no name");
        if (message->media_size > 0) format_bytes(message->media_size, bytes, sizeof(bytes));
        if (message->media_width > 0 && message->media_height > 0)
            snprintf(pixels, sizeof(pixels), "%d \xC3\x97 %d", message->media_width, message->media_height);
        if (message->media_duration > 0) format_duration(message->media_duration, length, sizeof(length));
    }
    size_t rows = 6U + (app->details_receipt[0] ? 1U : 0U) + (file ? 2U : 0U);
    rows += (bytes[0] ? 1U : 0U) + (pixels[0] ? 1U : 0U) + (length[0] ? 1U : 0U);
    const float chrome = titlebar_height(app) + 6.0f + px(app, 52.0f);
    const float row = fminf(px(app, 22.0f), (layout->messages.h - px(app, 24.0f) - chrome) / (float)rows);
    const float h = chrome + row * (float)rows;
    const float x = layout->messages.x + layout->messages.w - w - px(app, 20.0f);
    const float y = layout->messages.y + px(app, 16.0f);
    const Box body = draw_window(app, x, y, w, h, "DETAILS", false, px(app, 6.0f));
    fill(app, body.x, body.y, body.w, body.h, C_CANVAS);
    add_hit(app, x, y, w + px(app, 6.0f), h + px(app, 6.0f), HIT_BLOCK, 0, 0U);
    char sent[64] = "";
    if (message->date > 0) {
        const time_t value = (time_t)message->date;
        const struct tm *local = localtime(&value);
        if (local) (void)strftime(sent, sizeof(sent), "%a %d %b, %H:%M", local);
    }
    char edited[64] = "never";
    if (message->edit_date > 0) {
        const time_t value = (time_t)message->edit_date;
        const struct tm *local = localtime(&value);
        if (local) (void)strftime(edited, sizeof(edited), "%a %d %b, %H:%M", local);
    }
    char reactions[96] = "none";
    if (message->reaction_count > 0U) {
        size_t used = 0U;
        reactions[0] = '\0';
        for (size_t i = 0; i < message->reaction_count && used + 24U < sizeof(reactions); ++i)
            used += (size_t)snprintf(reactions + used, sizeof(reactions) - used, "%s%s \xC3\x97%d", i ? "  " : "",
                                     message->reaction_emoji[i], message->reaction_total[i]);
    }
    char id[32];
    snprintf(id, sizeof(id), "#%lld", (long long)message->id);
    const char *status = message->send_failed ? "failed" : (message->send_pending ? "sending" :
                         (message->outgoing ? "sent \xE2\x9C\x93" : "received"));
    const char *labels[] = {"from", "sent", "status", "edited", "reacts", "id", "seen", "type", "file", "size", "pixels", "length"};
    const char *values[] = {message->outgoing ? "you" : message->sender, sent, status, edited, reactions, id, app->details_receipt,
                            file ? kinds[message->media_kind] : "", name, bytes, pixels, length};
    size_t line = 0U;
    for (size_t i = 0; i < SDL_arraysize(labels); ++i) {
        if (i >= 6U && values[i][0] == '\0') continue;
        const float ry = body.y + px(app, 8.0f) + (float)line++ * row;
        draw_font_text(app, app->font_small, labels[i], body.x + px(app, 12.0f), ry, C_MUTED);
        draw_fitted(app, app->font_small, values[i], body.x + px(app, 96.0f), ry, body.w - px(app, 108.0f), C_TEXT, true);
    }
    const float button_y = body.y + body.h - px(app, 34.0f);
    const float button_w = (body.w - px(app, 36.0f)) * 0.5f;
    draw_button(app, body.x + px(app, 12.0f), button_y, button_w, px(app, 24.0f), "COPY TEXT", C_ACCENT);
    add_hit(app, body.x + px(app, 12.0f), button_y, button_w, px(app, 24.0f), HIT_DETAILS_COPY, message->id, 0U);
    draw_button(app, body.x + px(app, 24.0f) + button_w, button_y, button_w, px(app, 24.0f), "CLOSE", C_PANEL);
    add_hit(app, body.x + px(app, 24.0f) + button_w, button_y, button_w, px(app, 24.0f), HIT_DETAILS_CLOSE, 0, 0U);
}

static void draw_misc_menu(App *app)
{
    if (!app->misc_open) return;
    const ChatLayout *layout = &app->layout;
    const char *labels[] = {"SETTINGS", "MY PROFILE", "QUIT TINYTG"};
    const float row = px(app, 22.0f);
    const float w = px(app, 170.0f);
    const float h = row * 3.0f + px(app, 8.0f);
    const float x = fminf(layout->misc.x, layout->left.x + layout->left.w - w);
    const float y = layout->misc.y + layout->misc.h + px(app, 4.0f);
    shadowed_panel(app, x, y, w, h, C_PANEL, px(app, 6.0f));
    add_hit(app, x, y, w + px(app, 6.0f), h + px(app, 6.0f), HIT_BLOCK, 0, 0U);
    fill(app, x + 2.0f, y + px(app, 4.0f) + motion_slide(app, SLIDE_MISC_MENU, 0, (float)app->misc_selected) * row, w - 4.0f, row, C_ACCENT);
    for (size_t i = 0; i < 3U; ++i) {
        const float ry = y + px(app, 4.0f) + (float)i * row;
        if (pointer_in(app, x, ry, w, row)) app->misc_selected = i;
        draw_pixel(app, labels[i], x + px(app, 12.0f), ry + (row - pixel_height(app)) * 0.5f, C_TEXT);
        char number[4] = {(char)('1' + (int)i), '\0', '\0', '\0'};
        draw_pixel(app, number, x + w - px(app, 18.0f), ry + (row - pixel_height(app)) * 0.5f, C_TEXT);
        add_hit(app, x, ry, w, row, HIT_MISC_ITEM, 0, i);
    }
}

static Box search_panel_box(App *app)
{
    const ChatLayout layout = current_layout(app);
    const float w = fminf(layout.messages.w - px(app, 24.0f), px(app, 520.0f));
    const float h = fminf(layout.messages.h - px(app, 20.0f), px(app, 440.0f));
    return (Box){layout.messages.x + (layout.messages.w - w) * 0.5f, layout.messages.y + px(app, 10.0f), w, h};
}

static float search_row_height(const App *app) { return px(app, 40.0f); }

size_t search_visible_rows(App *app)
{
    const Box panel = search_panel_box(app);
    const float list_h = panel.h - titlebar_height(app) - px(app, 6.0f) - px(app, 118.0f);
    return list_h > search_row_height(app) ? (size_t)(list_h / search_row_height(app)) : 1U;
}

static void draw_message_search_panel(App *app)
{
    if (!app->message_search_open) return;
    const Box panel = search_panel_box(app);
    const Box body = draw_window(app, panel.x, panel.y, panel.w, panel.h, "FIND IN CHAT", true, px(app, 6.0f));
    fill(app, body.x, body.y, body.w, body.h, C_CANVAS);
    add_hit(app, panel.x, panel.y, panel.w + px(app, 6.0f), panel.h + px(app, 6.0f), HIT_BLOCK, 0, 0U);
    const float pad = px(app, 10.0f);
    const float field_h = px(app, 28.0f);
    const float submit_w = pixel_width(app, "SEARCH") + px(app, 24.0f);
    const float field_w = body.w - pad * 3.0f - submit_w;
    const float field_y = body.y + pad;
    boxed(app, body.x + pad, field_y, field_w, field_h, C_SEARCH);
    draw_magnifier(app, body.x + pad + px(app, 8.0f), field_y + (field_h - px(app, 10.0f)) * 0.5f);
    const float text_x = body.x + pad + px(app, 26.0f);
    const float text_y = field_y + (field_h - font_line(app->font)) * 0.5f;
    if (app->message_query[0]) draw_fitted(app, app->font, app->message_query, text_x, text_y, field_w - px(app, 34.0f), C_TEXT, false);
    else draw_text(app, "words or phrase", text_x, text_y, C_SOFT);
    if (app->message_search_focused) {
        const float caret = text_x + fminf(field_w - px(app, 34.0f), text_width(app, app->font, app->message_query)) + 1.0f;
        fill(app, caret, field_y + px(app, 6.0f), 2.0f, field_h - px(app, 12.0f), C_LINE);
    }
    add_hit(app, body.x + pad, field_y, field_w, field_h, HIT_SEARCH_QUERY, 0, 0U);
    draw_focus(app, FOCUS_SEARCH_QUERY, 0U, body.x + pad, field_y, field_w, field_h);
    const float submit_x = body.x + body.w - pad - submit_w;
    draw_button(app, submit_x, field_y, submit_w, field_h, "SEARCH", C_ACCENT);
    add_hit(app, submit_x, field_y, submit_w, field_h, HIT_SEARCH_SUBMIT, 0, 0U);
    draw_focus(app, FOCUS_SEARCH_SUBMIT, 0U, submit_x, field_y, submit_w, field_h);
    char summary[96];
    if (app->message_search_loading) copy_text(summary, sizeof(summary), "SEARCHING\xE2\x80\xA6");
    else if (app->search_total_count >= 0) snprintf(summary, sizeof(summary), "%d MATCHES", app->search_total_count);
    else copy_text(summary, sizeof(summary), "TYPE A PHRASE AND PRESS ENTER");
    draw_pixel(app, summary, body.x + pad, field_y + field_h + px(app, 10.0f), C_TEXT);
    const float list_y = field_y + field_h + px(app, 26.0f);
    const size_t visible = search_visible_rows(app);
    size_t end = app->search_result_offset + visible;
    if (end > app->search_result_count) end = app->search_result_count;
    const float row = search_row_height(app);
    for (size_t i = app->search_result_offset; i < end; ++i) {
        const SearchResult *result = &app->search_results[i];
        const float ry = list_y + (float)(i - app->search_result_offset) * row;
        const bool selected = app->keyboard_focus == FOCUS_SEARCH_RESULTS && i == app->search_selected;
        const bool hovered = pointer_in(app, body.x + pad, ry, body.w - pad * 2.0f, row - px(app, 4.0f));
        boxed(app, body.x + pad, ry, body.w - pad * 2.0f, row - px(app, 4.0f), selected || hovered ? C_ACCENT : C_PANEL);
        char sender[128];
        upper_copy(sender, sizeof(sender), result->sender);
        draw_pixel_fitted(app, sender, body.x + pad + px(app, 8.0f), ry + px(app, 5.0f), body.w - pad * 2.0f - px(app, 16.0f), C_TEXT);
        draw_fitted(app, app->font_small, result->text, body.x + pad + px(app, 8.0f), ry + px(app, 5.0f) + pixel_height(app) + px(app, 3.0f),
                    body.w - pad * 2.0f - px(app, 16.0f), C_TEXT, true);
        add_hit(app, body.x + pad, ry, body.w - pad * 2.0f, row - px(app, 4.0f), HIT_SEARCH_RESULT, result->message_id, i);
    }
    if (app->search_result_count == 0U && !app->message_search_loading && app->search_total_count == 0)
        draw_pixel(app, "NO MATCHES FOUND", body.x + pad, list_y + px(app, 6.0f), C_TEXT);
    const float nav_y = body.y + body.h - pad - px(app, 24.0f);
    if (app->search_result_offset > 0U) {
        draw_button(app, body.x + pad, nav_y, px(app, 90.0f), px(app, 24.0f), "\xE2\x97\x80 PREV", C_PANEL);
        add_hit(app, body.x + pad, nav_y, px(app, 90.0f), px(app, 24.0f), HIT_SEARCH_PREVIOUS, 0, 0U);
        draw_focus(app, FOCUS_SEARCH_PREVIOUS, 0U, body.x + pad, nav_y, px(app, 90.0f), px(app, 24.0f));
    }
    if (end < app->search_result_count || (app->search_next_from_id != 0 && !app->message_search_loading)) {
        const float more_x = body.x + body.w - pad - px(app, 90.0f);
        draw_button(app, more_x, nav_y, px(app, 90.0f), px(app, 24.0f), "MORE \xE2\x96\xB6", C_PANEL);
        add_hit(app, more_x, nav_y, px(app, 90.0f), px(app, 24.0f), HIT_SEARCH_MORE, 0, 0U);
        draw_focus(app, FOCUS_SEARCH_MORE, 0U, more_x, nav_y, px(app, 90.0f), px(app, 24.0f));
    }
}

static Box delete_modal_box(App *app, float width, float height)
{
    const float w = fminf(px(app, 340.0f), width - px(app, 40.0f));
    const float h = px(app, 120.0f);
    return (Box){(width - w) * 0.5f, (height - h) * 0.45f, w, h};
}

static void draw_delete_modal(App *app, float width, float height)
{
    if (!app->delete_confirmation) return;
    const Box modal = delete_modal_box(app, width, height);
    const Box body = draw_window(app, modal.x, modal.y, modal.w, modal.h, "DELETE MESSAGE", true, px(app, 6.0f));
    fill(app, body.x, body.y, body.w, body.h, C_PANEL);
    add_hit(app, modal.x, modal.y, modal.w + px(app, 6.0f), modal.h + px(app, 6.0f), HIT_BLOCK, 0, 0U);
    Message *message = find_message(app, app->active_chat_id, app->action_message_id);
    draw_text(app, message && message->can_delete_all ? "Delete for everyone in this chat?" : "Delete this message for you?",
              body.x + px(app, 14.0f), body.y + px(app, 14.0f), C_TEXT);
    const float button_w = (body.w - px(app, 42.0f)) * 0.5f;
    const float button_y = body.y + body.h - px(app, 40.0f);
    draw_button(app, body.x + px(app, 14.0f), button_y, button_w, px(app, 28.0f), "CANCEL", C_PANEL);
    add_hit(app, body.x + px(app, 14.0f), button_y, button_w, px(app, 28.0f), HIT_DELETE_CANCEL, 0, 0U);
    draw_button(app, body.x + px(app, 28.0f) + button_w, button_y, button_w, px(app, 28.0f), "DELETE", C_ACCENT);
    add_hit(app, body.x + px(app, 28.0f) + button_w, button_y, button_w, px(app, 28.0f), HIT_DELETE_CONFIRM, 0, 0U);
    if (app->delete_confirm_selected) focus_outline(app, body.x + px(app, 28.0f) + button_w, button_y, button_w, px(app, 28.0f));
    else focus_outline(app, body.x + px(app, 14.0f), button_y, button_w, px(app, 28.0f));
}

static void draw_chat_menu(App *app, float width, float height)
{
    if (!app->chat_menu_open) return;
    Chat *chat = find_chat(app, app->chat_menu_chat_id);
    if (chat == NULL) { app->chat_menu_open = false; return; }
    const size_t rows = chat_menu_count(app, chat);
    const float row = px(app, 22.0f);
    float w = px(app, 190.0f);
    for (size_t i = 0U; i < rows; ++i) {
        const char *item = "";
        (void)chat_menu_action_at(app, chat, i, &item);
        w = fmaxf(w, pixel_width(app, item) + px(app, 44.0f));
    }
    const float title_h = row;
    const int split_action = app->chat_menu_mode != 0 ? MOD_REMOVE : CHAT_ACTION_LEAVE;
    bool separator = false;
    for (size_t i = 0U; i < rows; ++i) {
        const char *item = "";
        if (chat_menu_action_at(app, chat, i, &item) == split_action && i > 0U) separator = true;
    }
    const char *menu_title = app->chat_menu_mode != 0 ? app->moderation_name : (chat->title[0] ? chat->title : "Telegram chat");
    const float h = title_h + (float)rows * row + px(app, 8.0f) + (separator ? px(app, 6.0f) : 0.0f);
    const float x = SDL_clamp(app->chat_menu_x, px(app, 8.0f), width - w - px(app, 14.0f));
    const float y = SDL_clamp(app->chat_menu_y, px(app, 26.0f), fmaxf(px(app, 26.0f), height - h - px(app, 30.0f)));
    shadowed_panel(app, x, y, w, h, C_PANEL, px(app, 6.0f));
    add_hit(app, x, y, w + px(app, 6.0f), h + px(app, 6.0f), HIT_BLOCK, 0, 0U);
    fill(app, x + 2.0f, y + 2.0f, w - 4.0f, title_h - 2.0f, C_LINE);
    draw_fitted(app, app->font_small, menu_title, x + px(app, 10.0f),
                y + (title_h - font_line(app->font_small)) * 0.5f, w - px(app, 20.0f), C_WHITE, true);
    float ry = y + title_h + px(app, 4.0f);
    const char *chosen = "";
    const bool below_line = separator && chat_menu_action_at(app, chat, app->chat_menu_selection, &chosen) == split_action;
    const float highlight = (float)app->chat_menu_selection * row + (below_line ? px(app, 6.0f) : 0.0f);
    fill(app, x + 2.0f, ry + motion_slide(app, SLIDE_CHAT_MENU, app->chat_menu_mode, highlight), w - 4.0f, row, C_ACCENT);
    for (size_t i = 0U; i < rows; ++i) {
        const char *label = "";
        const int action = chat_menu_action_at(app, chat, i, &label);
        const bool danger = action == CHAT_ACTION_LEAVE || action == MOD_REMOVE || action == MOD_BAN || action == MOD_DELETE_ALL;
        if (action == split_action && i > 0U) {
            dotted_line(app, x + px(app, 8.0f), x + w - px(app, 8.0f), ry + px(app, 2.0f));
            ry += px(app, 6.0f);
        }
        if (pointer_in(app, x, ry, w, row)) app->chat_menu_selection = i;
        draw_pixel(app, label, x + px(app, 12.0f), ry + (row - pixel_height(app)) * 0.5f,
                   danger && i != app->chat_menu_selection ? C_DANGER : C_TEXT);
        char number[8] = "";
        if (i < 9U) snprintf(number, sizeof(number), "%u", (unsigned)(i + 1U));
        draw_pixel(app, number, x + w - pixel_width(app, number) - px(app, 12.0f), ry + (row - pixel_height(app)) * 0.5f, C_TEXT);
        add_hit(app, x, ry, w, row, HIT_CHAT_MENU_ITEM, chat->id, i);
        ry += row;
    }
}

static void draw_leave_modal(App *app, float width, float height)
{
    if (!app->leave_confirmation) return;
    Chat *chat = find_chat(app, app->leave_chat_id);
    if (chat == NULL && !app->confirm_sign_out) { app->leave_confirmation = false; return; }
    const Box modal = delete_modal_box(app, width, height);
    const bool moderation = app->confirm_moderation != 0 && !app->confirm_sign_out;
    const char *label = app->confirm_sign_out ? "SIGN OUT" : (moderation ? "MODERATE" : leave_chat_label(app, chat));
    const Box body = draw_window(app, modal.x, modal.y, modal.w, modal.h, label, true, px(app, 6.0f));
    fill(app, body.x, body.y, body.w, body.h, C_PANEL);
    add_hit(app, modal.x, modal.y, modal.w + px(app, 6.0f), modal.h + px(app, 6.0f), HIT_BLOCK, 0, 0U);
    draw_text(app, app->confirm_sign_out ? "Sign out of Telegram here?" : (moderation ? moderation_question(app) : leave_chat_question(app, chat)),
              body.x + px(app, 14.0f), body.y + px(app, 10.0f), C_TEXT);
    draw_fitted(app, app->font_small, app->confirm_sign_out ? "Drafts and read positions here are cleared." :
                (moderation ? app->moderation_name : chat->title),
                body.x + px(app, 14.0f), body.y + px(app, 32.0f), body.w - px(app, 28.0f), C_MUTED, true);
    const float button_w = (body.w - px(app, 42.0f)) * 0.5f;
    const float button_y = body.y + body.h - px(app, 40.0f);
    const char *confirm = app->confirm_sign_out ? "SIGN OUT" :
                          (moderation ? moderation_confirm_label(app) : (chat->private_user_id != 0 ? "DELETE" : "LEAVE"));
    draw_button(app, body.x + px(app, 14.0f), button_y, button_w, px(app, 28.0f), "CANCEL", C_PANEL);
    add_hit(app, body.x + px(app, 14.0f), button_y, button_w, px(app, 28.0f), HIT_LEAVE_CANCEL, 0, 0U);
    draw_button(app, body.x + px(app, 28.0f) + button_w, button_y, button_w, px(app, 28.0f), confirm, C_ACCENT);
    add_hit(app, body.x + px(app, 28.0f) + button_w, button_y, button_w, px(app, 28.0f), HIT_LEAVE_CONFIRM, 0, 0U);
    if (app->leave_confirm_selected) focus_outline(app, body.x + px(app, 28.0f) + button_w, button_y, button_w, px(app, 28.0f));
    else focus_outline(app, body.x + px(app, 14.0f), button_y, button_w, px(app, 28.0f));
}

void draw_chat_ui(App *app, float width, float height)
{
    const ChatLayout layout = app->layout;
    fill(app, 0.0f, 0.0f, width, height, C_BG);
    draw_status_bar(app, &layout);
    draw_sidebar(app, &layout);
    Chat *active = find_chat(app, app->active_chat_id);
    const Box pane = layout.right;
    if (active == NULL) {
        (void)draw_window(app, pane.x, pane.y, pane.w, pane.h, "NO CHAT OPEN", false, 0.0f);
        const Box body = layout.right_body;
        fill(app, body.x, body.y, body.w, body.h, C_CANVAS);
        const char *line_one = "SELECT A CONVERSATION";
        const char *line_two = "\xE2\x86\x91\xE2\x86\x93 TO MOVE \xC2\xB7 \xE2\x8F\x8E TO OPEN";
        const float card_w = fmaxf(pixel_width(app, line_one), pixel_width(app, line_two)) + px(app, 40.0f);
        const float card_h = px(app, 54.0f);
        const float card_x = body.x + (body.w - card_w) * 0.5f;
        const float card_y = body.y + (body.h - card_h) * 0.45f;
        shadowed_panel(app, card_x, card_y, card_w, card_h, C_PANEL, px(app, 4.0f));
        draw_pixel(app, line_one, card_x + (card_w - pixel_width(app, line_one)) * 0.5f, card_y + px(app, 14.0f), C_TEXT);
        draw_pixel(app, line_two, card_x + (card_w - pixel_width(app, line_two)) * 0.5f, card_y + px(app, 32.0f), C_TEXT);
        motion_window_begin(app, WINDOW_PROFILE);
        draw_profile(app, width, height);
        motion_window_end(app);
        motion_window_begin(app, WINDOW_CHAT_MENU);
        draw_chat_menu(app, width, height);
        motion_window_end(app);
        motion_window_begin(app, WINDOW_LEAVE);
        draw_leave_modal(app, width, height);
        motion_window_end(app);
        draw_footer(app, &layout, footer_hints(app));
        motion_window_begin(app, WINDOW_MISC);
        draw_misc_menu(app);
        motion_window_end(app);
        return;
    }
    char title[320];
    char upper[200];
    char name[200];
    if (app->thread_kind == THREAD_COMMENTS) snprintf(name, sizeof(name), "COMMENTS \xC2\xB7 %s", app->thread_title);
    else if (app->thread_kind == THREAD_TOPIC) snprintf(name, sizeof(name), "%.90s \xC2\xB7 %.100s", app->thread_title, active->title);
    else copy_text(name, sizeof(name), active->title);
    upper_copy(upper, sizeof(upper), name);
    const size_t focus_index = app->message_count ? focused_message_index(app) + 1U : 0U;
    if (selecting(app)) snprintf(title, sizeof(title), "%zu SELECTED", app->selection_count);
    else if (app->topics_open) snprintf(title, sizeof(title), "%s \xC2\xB7 %zu TOPICS", upper, app->topic_count);
    else if (app->message_count) snprintf(title, sizeof(title), "%s \xC2\xB7 MSG %zu/%zu", upper, focus_index, app->message_count);
    else copy_text(title, sizeof(title), upper);
    fill(app, pane.x, pane.y, pane.w, pane.h, C_LINE);
    const float header_left = header_buttons_draw(app, &layout, active);
    const float title_end = draw_titlebar(app, pane.x + 2.0f, pane.y + 2.0f, header_left - pane.x - px(app, 4.0f), title, !focus_in_left(app),
                  media_texture(app, active->photo_file_id, MEDIA_EDGE_AVATAR, MEDIA_PRIORITY_AVATAR, NULL, NULL));
    if (typing_in(app, active->id))
        draw_typing(app, fminf(title_end, header_left - px(app, 30.0f)), pane.y + 2.0f, titlebar_height(app));
    draw_messages(app, &layout, active);
    draw_composer(app, &layout);
    motion_window_begin(app, WINDOW_PICKER);
    draw_picker(app, &layout);
    motion_window_end(app);
    motion_window_begin(app, WINDOW_SEARCH);
    draw_message_search_panel(app);
    motion_window_end(app);
    motion_window_begin(app, WINDOW_DETAILS);
    draw_details(app, &layout);
    motion_window_end(app);
    motion_window_begin(app, WINDOW_MESSAGE_MENU);
    draw_context_menu(app, width, height);
    motion_window_end(app);
    motion_window_begin(app, WINDOW_DELETE);
    draw_delete_modal(app, width, height);
    motion_window_end(app);
    motion_window_begin(app, WINDOW_FORWARD);
    draw_forward(app, width, height);
    motion_window_end(app);
    motion_window_begin(app, WINDOW_PROFILE);
    draw_profile(app, width, height);
    motion_window_end(app);
    motion_window_begin(app, WINDOW_CHAT_MENU);
    draw_chat_menu(app, width, height);
    motion_window_end(app);
    motion_window_begin(app, WINDOW_LEAVE);
    draw_leave_modal(app, width, height);
    motion_window_end(app);
    draw_footer(app, &layout, footer_hints(app));
    motion_window_begin(app, WINDOW_MISC);
    draw_misc_menu(app);
    motion_window_end(app);
}

static void viewer_tool(App *app, float *right, float y, float height, const char *label, HitKind kind, int64_t value)
{
    const float width = pixel_width(app, label) + px(app, 14.0f);
    *right -= width;
    draw_button(app, *right, y, width, height, label, C_PANEL);
    add_hit(app, *right, y, width, height, kind, value, 0U);
    *right -= px(app, 6.0f);
}

static void side_arrow(App *app, const Box *area, int direction)
{
    const float w = px(app, 28.0f);
    const float h = px(app, 48.0f);
    const float x = direction < 0 ? area->x + px(app, 8.0f) : area->x + area->w - w - px(app, 8.0f);
    const float y = area->y + (area->h - h) * 0.5f;
    draw_button(app, x, y, w, h, direction < 0 ? "\xE2\x97\x80" : "\xE2\x96\xB6", C_PANEL);
    add_hit(app, x, y, w, h, HIT_VIEWER_STEP, direction, 0U);
}

void draw_photo_viewer(App *app, float width, float height)
{
    const ChatLayout layout = app->layout;
    const bool fullscreen = app->viewer_fullscreen;
    Box area = {0.0f, 0.0f, width, height};
    if (fullscreen) add_hit(app, 0.0f, 0.0f, width, height, HIT_BLOCK, 0, 0U);
    else {
        fill(app, 0.0f, layout.status.h, width, height - layout.status.h - layout.footer.h, C_BG);
        const float margin = px(app, 10.0f);
        const float panel_y = layout.status.h + margin;
        const float panel_h = height - layout.footer.h - margin - panel_y;
        char title[160];
        upper_copy(title, sizeof(title), app->viewer_title[0] ? app->viewer_title : "photo");
        area = draw_window(app, margin, panel_y, width - margin * 2.0f, panel_h, title, true, px(app, 6.0f));
        add_hit(app, margin + 2.0f, panel_y + 2.0f, px(app, 24.0f), titlebar_height(app), HIT_VIEWER_CLOSE, 0, 0U);
    }
    app->viewer_area = area;
    fill(app, area.x, area.y, area.w, area.h, (SDL_Color){58, 58, 58, 255});
    add_hit(app, area.x, area.y, area.w, area.h, HIT_VIEWER_IMAGE, 0, 0U);
    float original_w = 0.0f;
    float original_h = 0.0f;
    SDL_Texture *texture = media_texture(app, app->viewer_file_id, MEDIA_EDGE_VIEWER, MEDIA_PRIORITY_USER,
                                         &original_w, &original_h);
    const bool full = texture != NULL;
    if (texture == NULL)
        texture = media_texture(app, app->viewer_preview_id, MEDIA_EDGE_CARD, MEDIA_PRIORITY_USER, &original_w, &original_h);
    char status[96] = "";
    char info[96] = "";
    const DownloadState state = media_state(app, app->viewer_file_id);
    if (!full && state == DOWNLOAD_FAILED) copy_text(status, sizeof(status), "FULL SIZE FAILED \xC2\xB7 R RETRY");
    else if (!full) snprintf(status, sizeof(status), "LOADING FULL SIZE %d%%",
                             (int)(media_progress(app, app->viewer_file_id) * 100.0f));
    if (texture != NULL && original_w > 0.0f && original_h > 0.0f) {
        const bool sideways = app->viewer_rotation % 2 != 0;
        const float turned_w = sideways ? original_h : original_w;
        const float turned_h = sideways ? original_w : original_h;
        const float fit = fminf(1.0f, fminf(area.w / turned_w, area.h / turned_h));
        app->viewer_fit = fit;
        const float scale = fit * app->viewer_zoom;
        const float limit_x = fmaxf(0.0f, (turned_w * scale - area.w) * 0.5f);
        const float limit_y = fmaxf(0.0f, (turned_h * scale - area.h) * 0.5f);
        app->viewer_pan_x = SDL_clamp(app->viewer_pan_x, -limit_x, limit_x);
        app->viewer_pan_y = SDL_clamp(app->viewer_pan_y, -limit_y, limit_y);
        const float draw_w = original_w * scale;
        const float draw_h = original_h * scale;
        const SDL_FRect destination = {floorf(area.x + (area.w - draw_w) * 0.5f + app->viewer_pan_x),
                                       floorf(area.y + (area.h - draw_h) * 0.5f + app->viewer_pan_y), draw_w, draw_h};
        const SDL_Rect clip = {(int)area.x, (int)area.y, (int)area.w, (int)area.h};
        SDL_SetRenderClipRect(app->renderer, &clip);
        if (app->viewer_rotation == 0) (void)SDL_RenderTexture(app->renderer, texture, NULL, &destination);
        else (void)SDL_RenderTextureRotated(app->renderer, texture, NULL, &destination, app->viewer_rotation * 90.0, NULL, SDL_FLIP_NONE);
        SDL_SetRenderClipRect(app->renderer, NULL);
        snprintf(info, sizeof(info), "%d%% \xC2\xB7 %d\xC3\x97%d", (int)(scale * 100.0f + 0.5f), (int)original_w, (int)original_h);
    } else if (status[0] == '\0') copy_text(status, sizeof(status), "LOADING\xE2\x80\xA6");
    size_t album_position = 0U;
    size_t album_count = 0U;
    const bool album = viewer_album_position(app, &album_position, &album_count);
    /* Outside fullscreen there is nothing worth uncovering, so the controls stay. */
    const bool controls = viewer_controls_visible(app, fullscreen);
    const float pad = px(app, 8.0f);
    const float tool_h = px(app, 24.0f);
    const float bar_h = tool_h + pad * 2.0f - 2.0f;
    if (controls) {
        const Box bar = {area.x + pad, area.y + area.h - bar_h - pad, area.w - pad * 2.0f, bar_h};
        boxed(app, bar.x, bar.y, bar.w, bar.h, C_CANVAS);
        add_hit(app, bar.x, bar.y, bar.w, bar.h, HIT_BLOCK, 0, 0U);
        const float tool_y = bar.y + pad - 1.0f;
        float right = bar.x + bar.w - pad;
        viewer_tool(app, &right, tool_y, tool_h, fullscreen ? "WINDOW" : "FULL", HIT_VIEWER_FULLSCREEN, 0);
        viewer_tool(app, &right, tool_y, tool_h, "SAVE", HIT_VIEWER_SAVE, 0);
        if (bar.w > px(app, 700.0f)) viewer_tool(app, &right, tool_y, tool_h, "OPEN WITH", HIT_VIEWER_OPEN_WITH, 0);
        viewer_tool(app, &right, tool_y, tool_h, "ROTATE", HIT_VIEWER_ROTATE, 0);
        viewer_tool(app, &right, tool_y, tool_h, "1:1", HIT_VIEWER_ACTUAL, 0);
        viewer_tool(app, &right, tool_y, tool_h, "FIT", HIT_VIEWER_ZOOM, 0);
        viewer_tool(app, &right, tool_y, tool_h, "+", HIT_VIEWER_ZOOM, 1);
        viewer_tool(app, &right, tool_y, tool_h, "-", HIT_VIEWER_ZOOM, -1);
        if (album) {
            const size_t used = strlen(info);
            snprintf(info + used, sizeof(info) - used, "%s%zu / %zu", used > 0U ? " \xC2\xB7 " : "", album_position + 1U, album_count);
            side_arrow(app, &area, -1);
            side_arrow(app, &area, 1);
        }
        draw_pixel_fitted(app, info, bar.x + pad, tool_y + (tool_h - pixel_height(app)) * 0.5f, right - bar.x - pad, C_TEXT);
        draw_corner_close(app, &area, HIT_VIEWER_CLOSE);
        if (!app->demo_mode) (void)SDL_ShowCursor();
    } else if (!app->demo_mode) (void)SDL_HideCursor();
    if (status[0] != '\0') {
        const float label_w = pixel_width(app, status) + px(app, 16.0f);
        const float label_h = pixel_height(app) + px(app, 10.0f);
        const float label_x = area.x + (area.w - label_w) * 0.5f;
        const float label_y = area.y + area.h - label_h - px(app, 10.0f) - bar_h - pad;
        boxed(app, label_x, label_y, label_w, label_h, state == DOWNLOAD_FAILED ? C_ACCENT : C_PANEL);
        draw_pixel(app, status, label_x + px(app, 8.0f), label_y + px(app, 5.0f), C_TEXT);
    }
    if (fullscreen) return;
    const bool narrow = width < px(app, 900.0f);
    if (narrow) draw_footer(app, &layout, album_count > 1U ? "+ - ZOOM   0 FIT   R ROTATE   F FULL   PGUP PGDN PHOTOS   ESC CLOSE"
                                                           : "+ - ZOOM   0 FIT   1 ACTUAL   R ROTATE   F FULL   S SAVE   ESC CLOSE");
    else draw_footer(app, &layout, album_count > 1U
        ? "+ - ZOOM   \xE2\x86\x91\xE2\x86\x93\xE2\x86\x90\xE2\x86\x92 PAN   PGUP PGDN PHOTOS   0 FIT   1 ACTUAL   R ROTATE   F FULLSCREEN   S SAVE   O OPEN WITH   ESC CLOSE"
        : "+ - ZOOM   \xE2\x86\x91\xE2\x86\x93\xE2\x86\x90\xE2\x86\x92 PAN   0 FIT   1 ACTUAL   R ROTATE   F FULLSCREEN   S SAVE   O OPEN WITH   ESC CLOSE");
}

void draw_message_reader(App *app, float width, float height)
{
    Message *message = find_message(app, app->active_chat_id, app->reader_message_id);
    if (!message) { app->reader_message_id = 0; return; }
    const ChatLayout layout = app->layout;
    const float panel_w = fminf(px(app, 760.0f), width - px(app, 32.0f));
    const float panel_x = (width - panel_w) * 0.5f;
    const float panel_y = layout.status.h + px(app, 10.0f);
    const float panel_h = height - layout.footer.h - px(app, 10.0f) - panel_y;
    fill(app, 0.0f, layout.status.h, width, height - layout.status.h - layout.footer.h, C_BG);
    char title[160];
    upper_copy(title, sizeof(title), message->outgoing ? "you" : message->sender);
    const Box body = draw_window(app, panel_x, panel_y, panel_w, panel_h, title, true, px(app, 6.0f));
    fill(app, body.x, body.y, body.w, body.h, C_BUBBLE);
    const float close_w = pixel_width(app, "ESC CLOSE") + px(app, 14.0f);
    draw_button(app, body.x + body.w - close_w - px(app, 10.0f), body.y + px(app, 8.0f), close_w, px(app, 22.0f), "ESC CLOSE", C_PANEL);
    add_hit(app, body.x + body.w - close_w - px(app, 10.0f), body.y + px(app, 8.0f), close_w, px(app, 22.0f), HIT_READER_CLOSE, 0, 0U);
    char clock[64] = "";
    if (message->date > 0) {
        const time_t value = (time_t)message->date;
        const struct tm *local = localtime(&value);
        if (local) (void)strftime(clock, sizeof(clock), "%a %d %b %Y \xC2\xB7 %H:%M", local);
    }
    char upper_clock[64];
    upper_copy(upper_clock, sizeof(upper_clock), clock);
    draw_pixel(app, upper_clock, body.x + px(app, 16.0f), body.y + px(app, 15.0f), C_TEXT);
    const float text_top = body.y + px(app, 40.0f);
    fill(app, body.x + px(app, 12.0f), text_top - px(app, 6.0f), body.w - px(app, 24.0f), 2.0f, C_LINE);
    const float body_w = body.w - px(app, 40.0f);
    const float body_h = fmaxf(1.0f, body.y + body.h - px(app, 10.0f) - text_top);
    const TextStyle measure_style = {message->spans, message->span_count, message->spoiler_revealed, 0};
    const TextStyle draw_style = {message->spans, message->span_count, message->spoiler_revealed, message->id};
    const float text_h = styled_layout(app, app->font, message->text, body_w, 0.0f, 0.0f, C_TEXT, false, NULL, &measure_style);
    app->reader_scroll = SDL_clamp(app->reader_scroll, 0.0f, fmaxf(0.0f, text_h - body_h));
    const SDL_Rect clip = {(int)(body.x + px(app, 16.0f)), (int)text_top, (int)body_w + 4, (int)body_h};
    SDL_SetRenderClipRect(app->renderer, &clip);
    (void)styled_layout(app, app->font, message->text, body_w, body.x + px(app, 16.0f), text_top - app->reader_scroll,
                        C_TEXT, true, NULL, &draw_style);
    SDL_SetRenderClipRect(app->renderer, NULL);
    if (text_h > body_h) {
        const float thumb = fmaxf(px(app, 20.0f), body_h * body_h / text_h);
        const float top = text_top + (body_h - thumb) * app->reader_scroll / (text_h - body_h);
        fill(app, body.x + body.w - px(app, 10.0f), text_top, px(app, 2.0f), body_h, C_SOFT);
        fill(app, body.x + body.w - px(app, 11.0f), top, px(app, 4.0f), thumb, C_LINE);
    }
    draw_footer(app, &layout, "\xE2\x86\x91\xE2\x86\x93 SCROLL   PGUP PGDN PAGE   ESC CLOSE");
}
