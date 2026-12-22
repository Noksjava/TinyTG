#include "view_chats.h"
#include "forward.h"
#include "motion.h"
#include "chat_actions.h"
#include <string.h>
#include "requests.h"
#include "state.h"
#include "text.h"
#include "ui.h"
#include "threads.h"

static const char *connection_label(const App *app);
static void draw_folder_tabs(App *app, Box strip);
static void draw_chat_list(App *app, const ChatLayout *layout);

static const char *connection_label(const App *app)
{
    const char *state = app->connection_state;
    if (app->demo_mode) return "ONLINE";
    if (strcmp(state, "connectionStateReady") == 0) return "ONLINE";
    if (strcmp(state, "connectionStateUpdating") == 0) return "UPDATING";
    if (strcmp(state, "connectionStateConnecting") == 0) return "CONNECTING";
    if (strcmp(state, "connectionStateConnectingToProxy") == 0) return "PROXY";
    if (strcmp(state, "connectionStateWaitingForNetwork") == 0) return "NO NETWORK";
    return app->authenticated ? "ONLINE" : "STARTING";
}

void draw_status_bar(App *app, const ChatLayout *layout)
{
    const Box bar = layout->status;
    fill(app, bar.x, bar.y, bar.w, bar.h, C_PANEL);
    fill(app, bar.x, bar.y + bar.h - 2.0f, bar.w, 2.0f, C_LINE);
    const float text_y = bar.y + (bar.h - 2.0f - pixel_height(app)) * 0.5f;
    size_t chats = 0U;
    for (size_t i = 0U; i < app->chat_count; ++i) if (app->chats[i].main_member) ++chats;
    char left[128];
    snprintf(left, sizeof(left), "TINYTG \xC2\xB7 %s \xC2\xB7 %zu CHATS", TINYTG_VERSION, chats);
    draw_pixel(app, left, bar.x + px(app, 10.0f), text_y, C_TEXT);
    char clock[16];
    format_clock(app_now(app), clock, sizeof(clock));
    char right[96];
    snprintf(right, sizeof(right), "\xE2\x97\x8F %s \xC2\xB7 %s", connection_label(app), clock);
    const float right_width = pixel_width(app, right);
    draw_pixel(app, right, bar.x + bar.w - right_width - px(app, 10.0f), text_y, C_TEXT);
    if (app->status[0] && strcmp(app->status, "Connected to Telegram.") != 0) {
        char status[160];
        upper_copy(status, sizeof(status), app->status);
        const float start = bar.x + px(app, 24.0f) + pixel_width(app, left);
        const float limit = bar.x + bar.w - right_width - px(app, 24.0f) - start;
        if (limit > px(app, 40.0f)) {
            const float width = fminf(pixel_width(app, status), limit);
            draw_pixel_fitted(app, status, start + (limit - width) * 0.5f, text_y, limit, C_SOFT);
        }
    }
}

void draw_footer(App *app, const ChatLayout *layout, const char *hints)
{
    const Box bar = layout->footer;
    fill(app, bar.x, bar.y, bar.w, bar.h, C_PANEL);
    fill(app, bar.x, bar.y, bar.w, 2.0f, C_LINE);
    const float width = pixel_width(app, hints);
    draw_pixel_fitted(app, hints, bar.x + fmaxf(px(app, 8.0f), (bar.w - width) * 0.5f),
                      bar.y + 2.0f + (bar.h - 2.0f - pixel_height(app)) * 0.5f, bar.w - px(app, 16.0f), C_TEXT);
}

const char *footer_hints(const App *app)
{
    if (app->forward_open)
        return app->forward_focus == FORWARD_LIST ? "TYPE TO SEARCH   \xE2\x86\x91\xE2\x86\x93 MOVE   SPACE TICK   \xE2\x8F\x8E FORWARD   TAB OPTIONS   ESC CLOSE" :
               app->forward_focus == FORWARD_COMMENT ? "TYPE A COMMENT   \xE2\x8F\x8E FORWARD   TAB NEXT   ESC CLOSE" :
               app->forward_focus == FORWARD_SEND ? "\xE2\x8F\x8E FORWARD   TAB CHATS   ESC CLOSE" : "SPACE CHANGE   \xE2\x86\x90\xE2\x86\x92 CHOOSE   TAB NEXT   ESC CLOSE";
    if (app->picker_open && app->picker_preview) return "\xE2\x8F\x8E SEND   ESC BACK TO THE LIST";
    if (app->picker_open) return "TAB EMOJI / STICKERS / GIFS   \xE2\x8F\x8E PICK   ESC CLOSE";
    if (app->profile_open && app->profile_editing) return "\xE2\x8F\x8E SAVE   ESC CANCEL";
    if (app->profile_open) return "\xE2\x86\x90\xE2\x86\x92 CHOOSE   \xE2\x8F\x8E SELECT   ESC CLOSE";
    if (app->leave_confirmation) return "\xE2\x86\x90\xE2\x86\x92 CHOOSE   \xE2\x8F\x8E CONFIRM   ESC CANCEL";
    if (app->message_action_open || app->chat_menu_open) return "1-9 CHOOSE   \xE2\x8F\x8E SELECT   \xE2\x86\x91\xE2\x86\x93 MOVE   ESC CLOSE";
    if (app->composer_editing) return "\xE2\x8F\x8E SEND   \xE2\x86\x91 MESSAGES   ESC LEAVE FIELD";
    if (selecting(app)) return "SPACE SELECT   \xE2\x86\x91\xE2\x86\x93 MOVE   \xE2\x8F\x8E FORWARD\xE2\x80\xA6   ESC CANCEL";
    if (app->active_chat_id != 0 && app->keyboard_focus == FOCUS_MESSAGES && app->topics_open)
        return "\xE2\x86\x91\xE2\x86\x93 TOPICS   \xE2\x8F\x8E OPEN TOPIC   TAB CHAT BAR   ESC LEAVE CHAT";
    if (app->active_chat_id != 0 && app->keyboard_focus == FOCUS_MESSAGES && app->jump_back_count == 0U && app->thread_kind != THREAD_NONE)
        return app->thread_kind == THREAD_TOPIC ? "\xE2\x86\x91\xE2\x86\x93 MESSAGES   \xE2\x8F\x8E ACTIONS   TAB CHAT BAR   / FIND   ESC TOPICS"
                                                : "\xE2\x86\x91\xE2\x86\x93 MESSAGES   \xE2\x8F\x8E ACTIONS   TAB CHAT BAR   / FIND   ESC BACK TO POST";
    if (app->active_chat_id != 0 && app->keyboard_focus == FOCUS_MESSAGES)
        return app->jump_back_count > 0U ? "\xE2\x86\x91\xE2\x86\x93 MESSAGES   \xE2\x8F\x8E ACTIONS   TAB CHAT BAR   / FIND   ESC BACK"
                                        : "\xE2\x86\x91\xE2\x86\x93 MESSAGES   \xE2\x8F\x8E ACTIONS   TAB CHAT BAR   / FIND   ESC LEAVE CHAT";
    if (app->active_chat_id != 0 && (app->keyboard_focus == FOCUS_HEADER || app->keyboard_focus == FOCUS_COMPOSER))
        return "\xE2\x86\x90\xE2\x86\x92 CHOOSE   \xE2\x8F\x8E SELECT   \xE2\x86\x91\xE2\x86\x93 MOVE   ESC LEAVE CHAT";
    if (app->active_chat_id != 0 && app->keyboard_focus > FOCUS_HEADER)
        return "\xE2\x8F\x8E SELECT   \xE2\x86\x91\xE2\x86\x93 MOVE   ESC LEAVE CHAT";
    if (app->keyboard_focus == FOCUS_CHAT_SEARCH || app->keyboard_focus == FOCUS_MISC)
        return "\xE2\x86\x90\xE2\x86\x92 CHOOSE   \xE2\x8F\x8E SELECT   \xE2\x86\x93 LIST   F1 OPTIONS";
    if (app->keyboard_focus == FOCUS_FOLDERS) return "\xE2\x86\x90\xE2\x86\x92 FOLDER   \xE2\x86\x93 LIST   / SEARCH   F1 OPTIONS";
    return "\xE2\x86\x91\xE2\x86\x93 MOVE   \xE2\x8F\x8E OPEN   M MENU   / SEARCH   F1 OPTIONS";
}

bool focus_in_left(const App *app)
{
    return app->keyboard_focus <= FOCUS_CHAT_QUERY;
}

static void draw_folder_tabs(App *app, Box strip)
{
    const size_t count = folder_tab_count(app);
    const size_t active = active_folder_tab(app);
    float widths[MAX_FOLDERS + 1];
    char labels[MAX_FOLDERS + 1][64];
    for (size_t i = 0U; i < count; ++i) {
        upper_copy(labels[i], sizeof(labels[i]), folder_tab_name(app, i));
        widths[i] = pixel_width(app, labels[i]) + px(app, 14.0f);
    }
    size_t first = 0U;
    float span = 0.0f;
    for (size_t i = 0U; i <= active && i < count; ++i) span += widths[i] + px(app, 4.0f);
    while (first < active && span > strip.w) span -= widths[first++] + px(app, 4.0f);
    const SDL_Rect clip = {(int)strip.x, (int)strip.y, (int)strip.w + 1, (int)strip.h + 1};
    SDL_SetRenderClipRect(app->renderer, &clip);
    float x = strip.x;
    for (size_t i = first; i < count && x < strip.x + strip.w; ++i) {
        const bool selected = i == active;
        const bool hovered = pointer_in(app, x, strip.y, widths[i], strip.h);
        fill(app, x, strip.y, widths[i], strip.h, selected ? C_ACCENT : (hovered ? C_ROW : C_PANEL));
        frame(app, x, strip.y, widths[i], strip.h, 1.0f, C_LINE);
        draw_pixel(app, labels[i], x + px(app, 7.0f), strip.y + (strip.h - pixel_height(app)) * 0.5f, C_TEXT);
        add_hit(app, x, strip.y, widths[i], strip.h, HIT_FOLDER_TAB, folder_tab_id(app, i), i);
        draw_focus(app, FOCUS_FOLDERS, i, x, strip.y, widths[i], strip.h);
        x += widths[i] + px(app, 4.0f);
    }
    SDL_SetRenderClipRect(app->renderer, NULL);
}

static void draw_chat_list(App *app, const ChatLayout *layout)
{
    const Box list = layout->list;
    const float row_height = layout->row_height;
    const size_t match_count = chat_row_count(app);
    static Chat placeholder;
    if (match_count > 0U && app->selected_chat >= match_count) app->selected_chat = match_count - 1U;
    const float max_scroll = fmaxf(0.0f, (float)match_count * row_height - list.h);
    app->chat_scroll = SDL_clamp(app->chat_scroll, 0.0f, max_scroll);
    const float drawn_scroll = roundf(app->chat_scroll);
    if (app->search[0] == '\0' && app->active_folder_id == 0 && app->chat_scroll + row_height * 2.0f >= max_scroll)
        request_more_chats(app, app->show_archive);
    const size_t start = (size_t)(app->chat_scroll / row_height);
    const SDL_Rect clip = {(int)list.x, (int)list.y, (int)list.w, (int)list.h};
    SDL_SetRenderClipRect(app->renderer, &clip);
    const float scrollbar = max_scroll > 0.0f ? px(app, 6.0f) : 0.0f;
    const float row_width = list.w - scrollbar;
    for (size_t fi = start; fi < match_count && (float)fi * row_height - app->chat_scroll < list.h; ++fi) {
        ChatRow entry;
        if (!chat_row_at(app, fi, &entry)) break;
        const bool active = entry.kind == CHAT_ROW_LOCAL && entry.chat_index < app->chat_count &&
                            app->chats[entry.chat_index].id == app->active_chat_id;
        const bool selected = fi == app->selected_chat && app->keyboard_focus == FOCUS_CHATS && app->active_chat_id == 0;
        if (!active && !selected) continue;
        const float at = motion_slide(app, SLIDE_CHATS, 0, (float)fi);
        boxed(app, list.x, list.y + at * row_height - drawn_scroll, row_width, row_height - 2.0f, C_ACCENT);
        break;
    }
    for (size_t fi = start; fi < match_count; ++fi) {
        const float y = list.y + (float)fi * row_height - drawn_scroll;
        if (y >= list.y + list.h) break;
        ChatRow entry;
        if (!chat_row_at(app, fi, &entry)) break;
        Chat *chat = &placeholder;
        if (entry.chat_index < app->chat_count) chat = &app->chats[entry.chat_index];
        else { memset(&placeholder, 0, sizeof(placeholder)); placeholder.id = entry.chat_id; }
        const bool active = entry.kind == CHAT_ROW_LOCAL && chat->id == app->active_chat_id;
        const bool selected = fi == app->selected_chat && app->keyboard_focus == FOCUS_CHATS;
        const bool highlighted = active || (selected && app->active_chat_id == 0);
        const bool hovered = pointer_in(app, list.x, fmaxf(y, list.y), row_width, row_height);
        if (highlighted) { /* drawn already */ }
        else if (hovered || selected) fill(app, list.x, y, row_width, row_height - 2.0f, C_ROW);
        else dotted_line(app, list.x, list.x + row_width, y + row_height - 2.0f);
        add_hit(app, list.x, fmaxf(y, list.y), row_width, fminf(row_height, list.y + list.h - fmaxf(y, list.y)),
                HIT_CHAT_ROW, entry.chat_id, fi);
        char ordinal[16];
        snprintf(ordinal, sizeof(ordinal), "%u", (unsigned)(fi + 1U));
        draw_pixel(app, ordinal, list.x + px(app, 6.0f), y + (row_height - pixel_height(app)) * 0.5f - 1.0f, C_TEXT);
        const float avatar_size = row_height - px(app, 14.0f);
        const float avatar_x = list.x + px(app, 6.0f) + pixel_width(app, match_count >= 100U ? "000" : "00") + px(app, 8.0f);
        const float avatar_y = y + (row_height - 2.0f - avatar_size) * 0.5f;
        draw_avatar(app, chat, avatar_x, avatar_y, avatar_size);
        const float text_x = avatar_x + avatar_size + px(app, 10.0f);
        const float right = list.x + row_width - px(app, 6.0f);
        float badge_space = 0.0f;
        const float badge_y = y + px(app, 8.0f) - motion_bounce(motion_item(app, MOTION_BADGE, chat->id, 0U)) * px(app, 5.0f);
        const char *tag = entry.kind == CHAT_ROW_PUBLIC ? "PUBLIC" : (entry.kind == CHAT_ROW_MESSAGE ? "MESSAGE" : NULL);
        if (tag != NULL) {
            const float tag_width = pixel_width(app, tag);
            draw_pixel(app, tag, right - tag_width, badge_y + px(app, 3.0f), C_MUTED);
            badge_space = tag_width + px(app, 8.0f);
        } else if (chat->unread_count > 0 && chat_muted(app, chat)) {
            char unread[16];
            if (chat->unread_count > 999) copy_text(unread, sizeof(unread), "999+");
            else snprintf(unread, sizeof(unread), "%d", chat->unread_count);
            const float muted_w = pixel_width(app, unread) + px(app, 8.0f);
            fill(app, right - muted_w, badge_y, muted_w, pixel_height(app) + px(app, 6.0f), C_SOFT);
            draw_pixel(app, unread, right - muted_w + px(app, 4.0f), badge_y + px(app, 3.0f), C_WHITE);
            badge_space = muted_w + px(app, 6.0f);
        } else if (chat->unread_count > 0) {
            char unread[16];
            if (chat->unread_count > 999) copy_text(unread, sizeof(unread), "999+");
            else snprintf(unread, sizeof(unread), "%d", chat->unread_count);
            draw_badge(app, unread, right, badge_y, highlighted);
            badge_space = pixel_width(app, unread) + px(app, 14.0f);
        } else if (chat->last_message_date > 0) {
            char clock[16];
            format_clock(chat->last_message_date, clock, sizeof(clock));
            const float clock_width = pixel_width(app, clock);
            draw_pixel(app, clock, right - clock_width, badge_y + px(app, 3.0f), C_MUTED);
            badge_space = clock_width + px(app, 8.0f);
        }
        int64_t list_order = 0;
        bool pinned = false;
        (void)chat_in_current_list(app, chat, &list_order, &pinned);
        if (pinned && entry.kind == CHAT_ROW_LOCAL) {
            const char *pin = "\xF0\x9F\x93\x8C";
            draw_pixel(app, pin, right - badge_space - pixel_width(app, pin), badge_y + px(app, 3.0f), C_TEXT);
            badge_space += pixel_width(app, pin) + px(app, 6.0f);
        }
        const float name_y = y + row_height * 0.5f - font_line(app->font_bold) - 1.0f;
        draw_fitted(app, app->font_bold, chat->title[0] ? chat->title : "Telegram chat", text_x, name_y,
                    right - text_x - badge_space, C_TEXT, false);
        const char *preview = entry.kind == CHAT_ROW_MESSAGE ? app->found_messages[entry.found_index].text
                              : (entry.kind == CHAT_ROW_PUBLIC ? "public chat" : chat->preview);
        draw_fitted(app, app->font_small, preview[0] ? preview : "No recent message",
                    text_x, y + row_height * 0.5f + 1.0f, right - text_x, highlighted ? C_TEXT : C_MUTED, true);
        if (app->keyboard_focus == FOCUS_CHATS && fi == app->selected_chat && !highlighted)
            focus_outline(app, list.x + 2.0f, y + 2.0f, row_width - 4.0f, row_height - 6.0f);
    }
    if (match_count == 0U) {
        const char *empty = app->search[0] ? (app->public_pending || app->found_pending ? "SEARCHING\xE2\x80\xA6" : "NO MATCHING CHATS")
            : ((app->show_archive ? app->archive_loading : app->chat_list_loading) ? "LOADING CHATS\xE2\x80\xA6" : "NO CONVERSATIONS");
        const float empty_x = list.x + (list.w - pixel_width(app, empty)) * 0.5f;
        if (strncmp(empty, "NO ", 3U) == 0) draw_pixel(app, empty, empty_x, list.y + px(app, 24.0f), C_TEXT);
        else motion_loading(app, empty, empty_x, list.y + px(app, 24.0f), C_TEXT);
    } else if ((app->search[0] && (app->public_pending || app->found_pending)) ||
               (app->search[0] == '\0' && (app->show_archive ? app->archive_loading : app->chat_list_loading))) {
        const float end_y = list.y + (float)match_count * row_height - drawn_scroll;
        const char *more = app->search[0] ? "SEARCHING TELEGRAM\xE2\x80\xA6" : "LOADING CHATS\xE2\x80\xA6";
        if (end_y + px(app, 20.0f) <= list.y + list.h)
            motion_loading(app, more, list.x + px(app, 8.0f), end_y + px(app, 8.0f), C_TEXT);
    }
    SDL_SetRenderClipRect(app->renderer, NULL);
    if (max_scroll > 0.0f) {
        const float track_x = list.x + list.w - px(app, 4.0f);
        const float thumb = fminf(list.h, fmaxf(px(app, 20.0f), list.h * list.h / ((float)match_count * row_height)));
        fill(app, track_x + px(app, 1.0f), list.y, px(app, 2.0f), list.h, C_SOFT);
        fill(app, track_x, list.y + (list.h - thumb) * app->chat_scroll / max_scroll, px(app, 4.0f), thumb, C_LINE);
        add_hit(app, track_x - px(app, 4.0f), list.y, px(app, 8.0f), list.h, HIT_CHAT_SCROLLBAR, 0, 0U);
    }
}

void draw_sidebar(App *app, const ChatLayout *layout)
{
    int new_messages = 0;
    size_t archived = 0U;
    for (size_t i = 0U; i < app->chat_count; ++i) {
        const Chat *chat = &app->chats[i];
        if (chat->archive_member) ++archived;
        int64_t list_order = 0;
        bool list_pinned = false;
        const bool listed = chat_in_current_list(app, chat, &list_order, &list_pinned);
        if (listed && !chat_muted(app, chat) && !(app->my_user_id != 0 && chat->private_user_id == app->my_user_id))
            new_messages += chat->unread_count;
    }
    char title[96];
    char folder[64];
    upper_copy(folder, sizeof(folder), folder_tab_name(app, active_folder_tab(app)));
    snprintf(title, sizeof(title), "%s \xC2\xB7 %d NEW",
             app->show_archive ? "ARCHIVE" : (app->active_folder_id != 0 ? folder : "CHATS"), new_messages);
    const Box pane = layout->left;
    (void)draw_window(app, pane.x, pane.y, pane.w, pane.h, title, focus_in_left(app), 0.0f);
    const Box body = layout->left_body;
    fill(app, body.x, body.y, body.w, body.h, C_CANVAS);

    const Box search = layout->search;
    boxed(app, search.x, search.y, search.w, search.h, C_SEARCH);
    draw_magnifier(app, search.x + px(app, 8.0f), search.y + (search.h - px(app, 10.0f)) * 0.5f);
    const float field_x = search.x + px(app, 24.0f);
    const float field_y = search.y + (search.h - font_line(app->font_small)) * 0.5f;
    const float field_w = search.w - px(app, 44.0f);
    if (app->search[0]) {
        draw_fitted(app, app->font_small, app->search, field_x, field_y, field_w, C_TEXT, true);
    } else draw_font_text(app, app->font_small, "search chats", field_x, field_y, C_SOFT);
    if (app->search_focused) {
        const float caret = field_x + fminf(field_w, text_width(app, app->font_small, app->search)) + 1.0f;
        fill(app, caret, search.y + px(app, 6.0f), 2.0f, search.h - px(app, 12.0f), C_LINE);
    }
    draw_pixel(app, "/", search.x + search.w - px(app, 14.0f), search.y + (search.h - pixel_height(app)) * 0.5f, C_TEXT);
    add_hit(app, search.x, search.y, search.w, search.h, HIT_CHAT_SEARCH, 0, 0U);
    draw_focus(app, app->chat_search_open ? FOCUS_CHAT_QUERY : FOCUS_CHAT_SEARCH, 0U, search.x, search.y, search.w, search.h);

    const Box misc = layout->misc;
    const Box gear = motion_button(app, misc.x, misc.y, misc.w, misc.h);
    boxed(app, gear.x, gear.y, gear.w, gear.h, app->misc_open || pointer_in(app, misc.x, misc.y, misc.w, misc.h) ? C_ACCENT : C_PANEL);
    draw_gear(app, gear.x + gear.w * 0.5f, gear.y + gear.h * 0.5f);
    add_hit(app, misc.x, misc.y, misc.w, misc.h, HIT_MISC, 0, 0U);
    draw_focus(app, FOCUS_MISC, 0U, misc.x, misc.y, misc.w, misc.h);

    const Box saved = layout->saved;
    const bool saved_hover = pointer_in(app, saved.x, saved.y, saved.w, saved.h);
    boxed(app, saved.x, saved.y, saved.w, saved.h, saved_hover ? C_ROW : C_CANVAS);
    const float icon = saved.h - px(app, 8.0f);
    draw_bookmark_icon(app, saved.x + px(app, 5.0f), saved.y + px(app, 4.0f), icon);
    const float label_y = saved.y + (saved.h - font_line(app->font_bold)) * 0.5f;
    draw_fitted(app, app->font_bold, "saved messages", saved.x + icon + px(app, 14.0f), label_y,
                saved.w - icon - px(app, 74.0f), C_TEXT, false);
    draw_pixel(app, "PINNED", saved.x + saved.w - pixel_width(app, "PINNED") - px(app, 8.0f),
               saved.y + (saved.h - pixel_height(app)) * 0.5f, C_TEXT);
    add_hit(app, saved.x, saved.y, saved.w, saved.h, HIT_SAVED, 0, 0U);
    draw_focus(app, FOCUS_SAVED, 0U, saved.x, saved.y, saved.w, saved.h);

    const Box archive = layout->archive;
    const bool archive_hover = pointer_in(app, archive.x, archive.y, archive.w, archive.h);
    boxed(app, archive.x, archive.y, archive.w, archive.h,
          app->show_archive ? C_ACCENT : (archive_hover ? C_ROW : C_CANVAS));
    draw_archive_icon(app, archive.x + px(app, 5.0f), archive.y + px(app, 4.0f), icon);
    draw_fitted(app, app->font_bold, app->show_archive ? "back to chats" : "archived chats",
                archive.x + icon + px(app, 14.0f), label_y + (archive.y - saved.y),
                archive.w - icon - px(app, 60.0f), C_TEXT, false);
    if (archived > 0U && !app->show_archive) {
        char count[24];
        snprintf(count, sizeof(count), "%zu", archived);
        const float count_w = pixel_width(app, count) + px(app, 8.0f);
        const float count_h = pixel_height(app) + px(app, 6.0f);
        const float count_x = archive.x + archive.w - count_w - px(app, 6.0f);
        boxed(app, count_x, archive.y + (archive.h - count_h) * 0.5f, count_w, count_h, C_PANEL);
        draw_pixel(app, count, count_x + px(app, 4.0f), archive.y + (archive.h - pixel_height(app)) * 0.5f, C_TEXT);
    }
    add_hit(app, archive.x, archive.y, archive.w, archive.h, HIT_ARCHIVE, 0, 0U);
    draw_focus(app, FOCUS_ARCHIVE, 0U, archive.x, archive.y, archive.w, archive.h);

    if (layout->folders.w > 0.0f) draw_folder_tabs(app, layout->folders);
    const float rule_y = layout->list.y - 3.0f - px(app, 6.0f);
    fill(app, body.x + px(app, 8.0f), rule_y, body.w - px(app, 16.0f), 2.0f, C_LINE);
    fill(app, body.x + px(app, 8.0f), rule_y + 2.0f, body.w - px(app, 16.0f), 1.0f, C_PANEL);
    draw_chat_list(app, layout);
}
