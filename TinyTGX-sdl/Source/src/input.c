#include "input.h"
#include "chat_actions.h"
#include "compose.h"
#include "playback.h"
#include "notify.h"
#include "forward.h"
#include "profile.h"
#include "media.h"
#include "actions.h"
#include "file_picker.h"
#include "layout.h"
#include "requests.h"
#include "state.h"
#include "viewer.h"
#include "text.h"
#include "ui.h"
#include "updates.h"
#include "view_overlays.h"
#include "view_settings.h"
#include "threads.h"

static bool is_enter(SDL_Keycode key);
static void toggle_archive_list(App *app);
static void toggle_chat_search(App *app);
static void open_saved_messages(App *app);
static void activate_misc(App *app, size_t row);
static void jump_to_latest(App *app);
static void read_focused_message(App *app, size_t index);
static void erase_previous_utf8(char *text, size_t *cursor);
static void erase_last_utf8(char *text);
static void handle_composer_edit(App *app, SDL_Keycode key);
static void close_active_chat(App *app);
static size_t search_page_size(App *app);
static void reveal_search_result(App *app);
static void handle_message_search_keys(App *app, SDL_Keycode key);
static const Hit *hit_at(const App *app, float x, float y);
static void cancel_reply_or_edit(App *app);
static void handle_search_hit(App *app, const Hit *hit);

void append_input(App *app, const char *text)
{
    const size_t used = strlen(app->input);
    const size_t incoming = strlen(text);
    if (used + incoming >= sizeof(app->input)) return;
    if (app->authenticated && app->composer_editing) {
        const size_t cursor = SDL_min(used, app->input_cursor);
        memmove(app->input + cursor + incoming, app->input + cursor, used - cursor + 1U);
        memcpy(app->input + cursor, text, incoming);
        app->input_cursor = cursor + incoming;
    } else memcpy(app->input + used, text, incoming + 1U);
}

void set_keyboard_focus(App *app, KeyboardFocus area, size_t index)
{
    app->keyboard_focus = area;
    app->focus_index = index;
    app->composer_editing = false;
    app->search_focused = false;
    app->message_search_focused = false;
}

static bool is_enter(SDL_Keycode key)
{
    return key == SDLK_RETURN || key == SDLK_KP_ENTER;
}

static void toggle_archive_list(App *app)
{
    app->show_archive = !app->show_archive;
    app->selected_chat = 0U;
    app->chat_scroll = 0.0f;
    sort_chats(app);
    request_more_chats(app, app->show_archive);
}

static void toggle_chat_search(App *app)
{
    app->chat_search_open = !app->chat_search_open;
    if (!app->chat_search_open) app->search[0] = '\0';
    chat_search_changed(app);
    set_keyboard_focus(app, app->chat_search_open ? FOCUS_CHAT_QUERY : FOCUS_CHAT_SEARCH, 0U);
    app->search_focused = app->chat_search_open;
}

static void open_saved_messages(App *app)
{
    if (app->my_user_id == 0) return;
    for (size_t i = 0U; i < app->chat_count; ++i) {
        if (app->chats[i].private_user_id != app->my_user_id) continue;
        open_chat_by_id(app, app->chats[i].id);
        return;
    }
    char request[192];
    snprintf(request, sizeof(request), "{\"@type\":\"createPrivateChat\",\"user_id\":%lld,\"force\":false,\"@extra\":\"open_saved_messages\"}", (long long)app->my_user_id);
    send_request(app, request);
}

static void activate_misc(App *app, size_t row)
{
    app->misc_open = false;
    if (row == 2U) app->running = false;
    else if (row == 1U) open_my_profile(app);
    else {
        app->settings_open = true;
        app->settings_page = 0;
        app->settings_selected = 0U;
    }
}

void activate_header(App *app, size_t index)
{
    if (selecting(app)) { /* the bar shows FORWARD and CANCEL then */
        if (index == 0U) forward_open_selection(app);
        else selection_stop(app);
        set_keyboard_focus(app, FOCUS_MESSAGES, 0U);
        return;
    }
    Chat *chat = find_chat(app, app->active_chat_id);
    if (!chat) return;
    if (index == 0U) {
        move_active_chat_archive(app);
        set_keyboard_focus(app, FOCUS_CHATS, 0U);
    } else if (index == 1U && !chat->archive_member) toggle_active_chat_pin(app);
    else if (index == 2U && chat->last_message_id != 0)
        view_message(app, chat->id, chat->last_message_id, true);
    else if (index == 4U) {
        const ChatLayout layout = current_layout(app);
        open_chat_menu(app, chat->id, layout.right.x + layout.right.w - px(app, 200.0f), layout.right.y + titlebar_height(app) + px(app, 4.0f));
    } else if (index == 3U) {
        if (!app->message_search_open && app->search_result_count == 0U) app->search_total_count = -1;
        app->message_search_open = true;
        set_keyboard_focus(app, FOCUS_SEARCH_QUERY, 0U);
        app->message_search_focused = true;
        app->search_selected = 0U;
    }
}

static void read_focused_message(App *app, size_t index)
{
    if (index >= app->message_count) return;
    const Message *message = &app->messages[index];
    const Chat *chat = find_chat(app, app->active_chat_id);
    if (chat != NULL && chat->unread_count > 0 && !message->outgoing &&
        message->id > chat->last_read_inbox_message_id)
        mark_message_viewed(app, app->active_chat_id, message->id);
    if (index + 3U >= app->message_count) request_newer_history(app);
}

static void jump_to_latest(App *app)
{
    if (!app->history_at_newest) {
        reload_latest_history(app);
        set_keyboard_focus(app, FOCUS_MESSAGES, 0U);
        return;
    }
    app->focused_message_id = app->message_count > 0U ? app->messages[app->message_count - 1U].id : 0;
    app->revealed_message_id = app->focused_message_id;
    scroll_to_bottom_smooth(app);
    set_keyboard_focus(app, FOCUS_MESSAGES, 0U);
    if (app->active_chat_id != 0 && app->message_count > 0U)
        mark_message_viewed(app, app->active_chat_id, app->messages[app->message_count - 1U].id);
}

void start_composer_edit(App *app)
{
    set_keyboard_focus(app, FOCUS_COMPOSER, 2U);
    app->composer_editing = true;
    app->input_cursor = strlen(app->input);
}

static void erase_previous_utf8(char *text, size_t *cursor)
{
    if (*cursor == 0U) return;
    const size_t end = *cursor;
    size_t start = end - 1U;
    while (start > 0U && (((unsigned char)text[start] & 0xc0U) == 0x80U)) --start;
    memmove(text + start, text + end, strlen(text + end) + 1U);
    *cursor = start;
}

static void erase_last_utf8(char *text)
{
    size_t cursor = strlen(text);
    erase_previous_utf8(text, &cursor);
}

static void handle_composer_edit(App *app, SDL_Keycode key)
{
    size_t length = strlen(app->input);
    if (app->input_cursor > length) app->input_cursor = length;
    if (key == SDLK_ESCAPE || key == SDLK_UP || key == SDLK_DOWN) {
        app->composer_editing = false;
        if (key == SDLK_UP) set_keyboard_focus(app, FOCUS_MESSAGES, 0U);
        return;
    }
    if (is_enter(key)) {
        send_text_message(app);
        app->input_cursor = strlen(app->input);
    } else if (key == SDLK_LEFT && app->input_cursor > 0U) {
        --app->input_cursor;
        while (app->input_cursor > 0U && (((unsigned char)app->input[app->input_cursor] & 0xc0U) == 0x80U))
            --app->input_cursor;
    } else if (key == SDLK_RIGHT && app->input_cursor < length) {
        ++app->input_cursor;
        while (app->input_cursor < length && (((unsigned char)app->input[app->input_cursor] & 0xc0U) == 0x80U))
            ++app->input_cursor;
    } else if (key == SDLK_HOME) app->input_cursor = 0U;
    else if (key == SDLK_END) app->input_cursor = length;
    else if (key == SDLK_BACKSPACE) {
        erase_previous_utf8(app->input, &app->input_cursor);
        remember_active_draft(app, false);
    } else if (key == SDLK_DELETE && app->input_cursor < length) {
        size_t end = app->input_cursor + 1U;
        while (end < length && (((unsigned char)app->input[end] & 0xc0U) == 0x80U)) ++end;
        memmove(app->input + app->input_cursor, app->input + end, length - end + 1U);
        remember_active_draft(app, false);
    }
}

static void close_active_chat(App *app)
{
    stop_typing(app, true);
    if (app->picker_open) close_picker(app);
    remember_active_draft(app, true);
    remember_reading_position(app);
    const size_t filtered = filtered_chat_count(app);
    for (size_t i = 0U; i < filtered; ++i) {
        const size_t index = filtered_chat_index(app, i);
        if (index < app->chat_count && app->chats[index].id == app->active_chat_id) {
            app->selected_chat = i;
            break;
        }
    }
    if (app->active_chat_id != 0) {
        char request[128];
        snprintf(request, sizeof(request), "{\"@type\":\"closeChat\",\"chat_id\":%lld}", (long long)app->active_chat_id);
        send_request(app, request);
        app->active_chat_id = 0;
        ++app->history_generation;
        ++app->search_generation;
    }
    reset_thread(app);
    app->input[0] = '\0';
    set_keyboard_focus(app, FOCUS_CHATS, 0U);
    reveal_selected_chat(app);
}

static size_t search_page_size(App *app)
{
    return search_visible_rows(app);
}

static void reveal_search_result(App *app)
{
    if (app->search_result_count == 0U) return;
    if (app->search_selected >= app->search_result_count) app->search_selected = app->search_result_count - 1U;
    const size_t visible = search_page_size(app);
    if (app->search_selected < app->search_result_offset) app->search_result_offset = app->search_selected;
    else if (app->search_selected >= app->search_result_offset + visible)
        app->search_result_offset = app->search_selected - visible + 1U;
}

static void handle_message_search_keys(App *app, SDL_Keycode key)
{
    if (key == SDLK_ESCAPE) {
        app->message_search_open = false;
        set_keyboard_focus(app, FOCUS_HEADER, 3U);
        return;
    }
    if (app->keyboard_focus < FOCUS_SEARCH_QUERY) set_keyboard_focus(app, FOCUS_SEARCH_QUERY, 0U);
    if (app->keyboard_focus == FOCUS_SEARCH_QUERY) {
        if (key == SDLK_BACKSPACE) erase_last_utf8(app->message_query);
        else if (is_enter(key)) {
            app->search_selected = 0U;
            set_keyboard_focus(app, FOCUS_SEARCH_SUBMIT, 0U);
            request_message_search(app, false);
        } else if (key == SDLK_RIGHT) set_keyboard_focus(app, FOCUS_SEARCH_SUBMIT, 0U);
        else if (key == SDLK_DOWN && app->search_result_count) {
            set_keyboard_focus(app, FOCUS_SEARCH_RESULTS, 0U);
            reveal_search_result(app);
        }
    } else if (app->keyboard_focus == FOCUS_SEARCH_SUBMIT) {
        if (is_enter(key)) { app->search_selected = 0U; request_message_search(app, false); }
        else if (key == SDLK_LEFT || key == SDLK_UP) {
            set_keyboard_focus(app, FOCUS_SEARCH_QUERY, 0U);
            app->message_search_focused = true;
        } else if (key == SDLK_DOWN && app->search_result_count) {
            set_keyboard_focus(app, FOCUS_SEARCH_RESULTS, 0U);
            reveal_search_result(app);
        }
    } else if (app->keyboard_focus == FOCUS_SEARCH_RESULTS) {
        if (app->search_result_count == 0U) { set_keyboard_focus(app, FOCUS_SEARCH_QUERY, 0U); app->message_search_focused = true; return; }
        if (app->search_selected >= app->search_result_count) app->search_selected = app->search_result_count - 1U;
        if (is_enter(key)) {
            const int64_t message_id = app->search_results[app->search_selected].message_id;
            jump_to_search_result(app, message_id);
            set_keyboard_focus(app, FOCUS_MESSAGES, 0U);
            app->focused_message_id = message_id;
        } else if (key == SDLK_UP && app->search_selected > 0U) --app->search_selected;
        else if (key == SDLK_UP) { set_keyboard_focus(app, FOCUS_SEARCH_QUERY, 0U); app->message_search_focused = true; }
        else if (key == SDLK_DOWN && app->search_selected + 1U < app->search_result_count) ++app->search_selected;
        else if (key == SDLK_DOWN && app->search_next_from_id) set_keyboard_focus(app, FOCUS_SEARCH_MORE, 0U);
        else if (key == SDLK_LEFT && app->search_result_offset > 0U) set_keyboard_focus(app, FOCUS_SEARCH_PREVIOUS, 0U);
        else if (key == SDLK_RIGHT && (app->search_next_from_id || app->search_result_offset + search_page_size(app) < app->search_result_count))
            set_keyboard_focus(app, FOCUS_SEARCH_MORE, 0U);
        else if (key == SDLK_PAGEUP) app->search_selected = app->search_selected > search_page_size(app) ? app->search_selected - search_page_size(app) : 0U;
        else if (key == SDLK_PAGEDOWN) app->search_selected = SDL_min(app->search_result_count - 1U, app->search_selected + search_page_size(app));
        if (app->keyboard_focus == FOCUS_SEARCH_RESULTS) reveal_search_result(app);
    } else {
        if (key == SDLK_UP) { set_keyboard_focus(app, FOCUS_SEARCH_RESULTS, 0U); reveal_search_result(app); }
        else if (key == SDLK_LEFT && app->search_result_offset > 0U) set_keyboard_focus(app, FOCUS_SEARCH_PREVIOUS, 0U);
        else if (key == SDLK_RIGHT && app->search_next_from_id != 0) set_keyboard_focus(app, FOCUS_SEARCH_MORE, 0U);
        else if (is_enter(key)) {
            const size_t visible = search_page_size(app);
            if (app->keyboard_focus == FOCUS_SEARCH_PREVIOUS) {
                app->search_result_offset = app->search_result_offset > visible ? app->search_result_offset - visible : 0U;
                app->search_selected = app->search_result_offset;
                set_keyboard_focus(app, FOCUS_SEARCH_RESULTS, 0U);
            } else if (app->search_result_offset + visible < app->search_result_count) {
                app->search_result_offset += visible;
                app->search_selected = app->search_result_offset;
                set_keyboard_focus(app, FOCUS_SEARCH_RESULTS, 0U);
            } else if (app->search_next_from_id != 0) {
                request_message_search(app, true);
                app->search_selected = app->search_result_count;
                set_keyboard_focus(app, FOCUS_SEARCH_RESULTS, 0U);
            }
        }
    }
}

void open_settings(App *app)
{
    if (app->settings_open || app->file_picker_open || app->picker_open || app->forward_open || app->misc_open || app->profile_open ||
        app->chat_menu_open || app->leave_confirmation || app->delete_confirmation || app->message_action_open ||
        app->details_message_id != 0 || app->message_search_open || app->reader_message_id != 0 || app->photo_viewer_open || app->video_open) return;
    app->settings_open = true;
    app->settings_page = 0;
    app->settings_selected = 0U;
}

void handle_key(App *app, SDL_Keycode key)
{
    app->keyboard_mode = true;
    app->ignore_digit_text = false;
    if (key == SDLK_F1) {
        open_settings(app);
        return;
    }
    if (app->file_picker_open) {
        int height = 0;
        SDL_GetRenderOutputSize(app->renderer, NULL, &height);
        if (key == SDLK_ESCAPE) app->file_picker_open = false;
        else if (key == SDLK_LEFT) open_parent_folder(app);
        else if (is_enter(key) || key == SDLK_RIGHT) {
            if (is_enter(key) || (app->file_choice_selected < app->file_choice_count && app->file_choices[app->file_choice_selected].directory))
                activate_file_choice(app);
        } else if (key == SDLK_UP && app->file_choice_selected > 0U) --app->file_choice_selected;
        else if (key == SDLK_DOWN && app->file_choice_selected + 1U < app->file_choice_count) ++app->file_choice_selected;
        else if (key == SDLK_PAGEUP) {
            const size_t page = file_picker_visible((float)height);
            app->file_choice_selected = app->file_choice_selected > page ? app->file_choice_selected - page : 0U;
        } else if (key == SDLK_PAGEDOWN && app->file_choice_count) {
            const size_t page = file_picker_visible((float)height);
            app->file_choice_selected = SDL_min(app->file_choice_count - 1U, app->file_choice_selected + page);
        }
        reveal_file_choice(app, (float)height);
        return;
    }
    if (app->forward_open) {
        forward_key(app, key);
        return;
    }
    if (app->picker_open) {
        picker_key(app, key);
        return;
    }
    if (app->misc_open) {
        if (key >= SDLK_1 && key <= SDLK_3) { activate_misc(app, (size_t)(key - SDLK_1)); return; }
        if (key == SDLK_ESCAPE) app->misc_open = false;
        else if (key == SDLK_UP && app->misc_selected > 0U) --app->misc_selected;
        else if (key == SDLK_DOWN && app->misc_selected < 2U) ++app->misc_selected;
        else if (is_enter(key)) activate_misc(app, app->misc_selected);
        return;
    }
    if (app->profile_open) {
        if (app->profile_editing) { profile_edit_key(app, key); return; }
        const size_t count = profile_action_count(app);
        if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE) close_profile(app);
        else if ((key == SDLK_LEFT || key == SDLK_UP) && app->profile_selection > 0U) --app->profile_selection;
        else if ((key == SDLK_RIGHT || key == SDLK_DOWN) && app->profile_selection + 1U < count) ++app->profile_selection;
        else if (key >= SDLK_1 && key <= SDLK_9 && (size_t)(key - SDLK_1) < count) profile_activate(app, (size_t)(key - SDLK_1));
        else if (is_enter(key)) profile_activate(app, app->profile_selection);
        return;
    }
    if (app->leave_confirmation) {
        if (key == SDLK_ESCAPE) app->leave_confirmation = false;
        else if (key == SDLK_LEFT || key == SDLK_RIGHT) app->leave_confirm_selected = key == SDLK_RIGHT;
        else if (is_enter(key)) {
            if (app->leave_confirm_selected) confirm_leave_chat(app);
            else app->leave_confirmation = false;
        }
        return;
    }
    if (app->chat_menu_open) {
        Chat *chat = find_chat(app, app->chat_menu_chat_id);
        if (chat == NULL || key == SDLK_ESCAPE) { app->chat_menu_open = false; return; }
        const size_t count = chat_menu_count(app, chat);
        if (key >= SDLK_1 && key <= SDLK_9) {
            const size_t row = (size_t)(key - SDLK_1);
            if (row < count) execute_chat_menu_row(app, row);
            return;
        }
        if (key == SDLK_UP && app->chat_menu_selection > 0U) --app->chat_menu_selection;
        else if (key == SDLK_DOWN && app->chat_menu_selection + 1U < count) ++app->chat_menu_selection;
        else if (is_enter(key) && count > 0U) execute_chat_menu_row(app, app->chat_menu_selection);
        return;
    }
    if (app->settings_open) {
        settings_key(app, key);
        return;
    }
    if (app->video_open) {
        if (key == SDLK_R && app->video_failed) {
            app->video_failed = false;
            media_retry(app, app->video_file_id);
        } else video_key(app, key);
        return;
    }
    if (app->photo_viewer_open) {
        const float step = px(app, 60.0f);
        viewer_touch(app);
        if (key == SDLK_ESCAPE && app->viewer_fullscreen) viewer_leave_fullscreen(app);
        else if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE || is_enter(key)) close_photo_viewer(app);
        else if (key == SDLK_F) viewer_toggle_fullscreen(app);
        else if (key == SDLK_S) viewer_save(app);
        else if (key == SDLK_O) viewer_open_with(app);
        else if (key == SDLK_1 || key == SDLK_KP_1) viewer_actual_size(app);
        else if (key == SDLK_PLUS || key == SDLK_EQUALS || key == SDLK_KP_PLUS) viewer_zoom_center(app, 1.25f);
        else if (key == SDLK_MINUS || key == SDLK_KP_MINUS) viewer_zoom_center(app, 0.8f);
        else if (key == SDLK_0 || key == SDLK_KP_0 || key == SDLK_HOME) viewer_reset(app);
        else if (key == SDLK_LEFT) app->viewer_pan_x += step;
        else if (key == SDLK_RIGHT) app->viewer_pan_x -= step;
        else if (key == SDLK_UP) app->viewer_pan_y += step;
        else if (key == SDLK_DOWN) app->viewer_pan_y -= step;
        else if (key == SDLK_R) {
            if (media_state(app, app->viewer_file_id) == DOWNLOAD_FAILED) media_retry(app, app->viewer_file_id);
            else viewer_rotate(app);
        }
        else if (key == SDLK_PAGEUP || key == SDLK_COMMA || key == SDLK_LEFTBRACKET) viewer_step(app, -1);
        else if (key == SDLK_PAGEDOWN || key == SDLK_PERIOD || key == SDLK_RIGHTBRACKET) viewer_step(app, 1);
        return;
    }
    if (app->reader_message_id != 0) {
        if (key == SDLK_ESCAPE || is_enter(key)) app->reader_message_id = 0;
        else if (key == SDLK_UP || key == SDLK_PAGEUP) app->reader_scroll -= key == SDLK_UP ? 40.0f : 240.0f;
        else if (key == SDLK_DOWN || key == SDLK_PAGEDOWN) app->reader_scroll += key == SDLK_DOWN ? 40.0f : 240.0f;
        else if (key == SDLK_HOME) app->reader_scroll = 0.0f;
        else if (key == SDLK_END) app->reader_scroll = 1000000.0f;
        return;
    }
    if (app->delete_confirmation) {
        if (key == SDLK_ESCAPE) app->delete_confirmation = false;
        else if (key == SDLK_LEFT || key == SDLK_UP) app->delete_confirm_selected = false;
        else if (key == SDLK_RIGHT || key == SDLK_DOWN) app->delete_confirm_selected = true;
        else if (is_enter(key)) {
            if (app->delete_confirm_selected) confirm_delete_message(app);
            else app->delete_confirmation = false;
        }
        return;
    }
    if (app->message_action_open) {
        Message *message = find_message(app, app->active_chat_id, app->action_message_id);
        if (!message || key == SDLK_ESCAPE) app->message_action_open = false;
        else {
            const size_t count = message_action_count(app, message);
            if (key >= SDLK_1 && key <= SDLK_9) {
                const size_t row = (size_t)(key - SDLK_1);
                if (row < count) {
                    app->menu_selection = row;
                    app->ignore_digit_text = true;
                    execute_selected_message_action(app);
                }
                return;
            }
            if (key == SDLK_UP && app->menu_selection > 0U) --app->menu_selection;
            else if (key == SDLK_DOWN && app->menu_selection + 1U < count) ++app->menu_selection;
            else if (is_enter(key) && count > 0U) execute_selected_message_action(app);
        }
        return;
    }
    if (app->details_message_id != 0) {
        if (key == SDLK_ESCAPE || is_enter(key)) app->details_message_id = 0;
        return;
    }
    if (app->message_search_open) { handle_message_search_keys(app, key); return; }
    if (!app->authenticated) {
        const bool qr_available = strcmp(app->auth_state, "authorizationStateWaitPhoneNumber") == 0;
        if (app->auth_selected > (qr_available ? 2U : 1U)) app->auth_selected = 0U;
        if (key == SDLK_ESCAPE) app->running = false;
        else if (key == SDLK_UP && app->auth_selected > 0U) --app->auth_selected;
        else if (key == SDLK_DOWN && app->auth_selected < (qr_available ? 2U : 1U)) ++app->auth_selected;
        else if (key == SDLK_BACKSPACE && app->auth_selected == 0U) erase_last_utf8(app->input);
        else if ((key == SDLK_Q && qr_available) || (is_enter(key) && app->auth_selected == 2U && qr_available)) {
            app->qr_requested = false;
            request_qr_login(app);
            app->ignore_q_text = key == SDLK_Q;
        } else if (is_enter(key)) send_auth_input(app);
        return;
    }
    if (app->composer_editing) { handle_composer_edit(app, key); return; }
    const bool in_chat = app->active_chat_id != 0 && app->keyboard_focus >= FOCUS_HEADER;
    if (key == SDLK_ESCAPE) {
        if (selecting(app)) selection_stop(app);
        else if (in_chat) {
            if (app->replying_to_id != 0 || app->editing_message_id != 0) {
                app->replying_to_id = app->editing_message_id = 0;
                app->editing_caption = false;
                Chat *chat = find_chat(app, app->active_chat_id);
                if (chat) copy_text(app->input, sizeof(app->input), chat->draft);
            } else if (!jump_back(app) && !leave_thread(app)) close_active_chat(app);
        } else if (app->keyboard_focus == FOCUS_CHAT_QUERY || app->chat_search_open) {
            app->chat_search_open = false;
            app->search[0] = '\0';
            chat_search_changed(app);
            set_keyboard_focus(app, FOCUS_CHATS, 0U);
        } else if (app->show_archive) toggle_archive_list(app);
        else if (app->keyboard_focus != FOCUS_CHATS) set_keyboard_focus(app, FOCUS_CHATS, 0U);
        return;
    }
    if (app->active_chat_id == 0 && app->keyboard_focus >= FOCUS_HEADER)
        set_keyboard_focus(app, FOCUS_CHATS, 0U);
    if (key == SDLK_TAB) {
        if (!in_chat) return;
        if (app->keyboard_focus == FOCUS_HEADER) set_keyboard_focus(app, FOCUS_MESSAGES, 0U);
        else if (app->keyboard_focus == FOCUS_MESSAGES) set_keyboard_focus(app, FOCUS_COMPOSER, 2U);
        else set_keyboard_focus(app, FOCUS_HEADER, 0U);
        return;
    }
    switch (app->keyboard_focus) {
    case FOCUS_MISC:
        if (is_enter(key)) { app->misc_open = true; app->misc_selected = 0U; }
        else if (key == SDLK_LEFT) set_keyboard_focus(app, FOCUS_CHAT_SEARCH, 0U);
        else if (key == SDLK_DOWN) set_keyboard_focus(app, FOCUS_SAVED, 0U);
        break;
    case FOCUS_CHAT_SEARCH:
        if (is_enter(key)) toggle_chat_search(app);
        else if (key == SDLK_RIGHT) set_keyboard_focus(app, FOCUS_MISC, 0U);
        else if (key == SDLK_DOWN) set_keyboard_focus(app, FOCUS_SAVED, 0U);
        break;
    case FOCUS_SAVED:
        if (is_enter(key)) open_saved_messages(app);
        else if (key == SDLK_UP) set_keyboard_focus(app, FOCUS_CHAT_SEARCH, 0U);
        else if (key == SDLK_DOWN) set_keyboard_focus(app, FOCUS_ARCHIVE, 0U);
        break;
    case FOCUS_ARCHIVE:
        if (is_enter(key)) { toggle_archive_list(app); set_keyboard_focus(app, FOCUS_CHATS, 0U); }
        else if (key == SDLK_UP) set_keyboard_focus(app, FOCUS_SAVED, 0U);
        else if (key == SDLK_DOWN && folder_tab_count(app) > 0U && !app->show_archive)
            set_keyboard_focus(app, FOCUS_FOLDERS, active_folder_tab(app));
        else if (key == SDLK_DOWN) {
            set_keyboard_focus(app, app->chat_search_open ? FOCUS_CHAT_QUERY : FOCUS_CHATS, 0U);
            app->search_focused = app->chat_search_open;
        }
        break;
    case FOCUS_FOLDERS: {
        const size_t tabs = folder_tab_count(app);
        if (tabs == 0U || app->show_archive) { set_keyboard_focus(app, FOCUS_CHATS, 0U); break; }
        size_t tab = active_folder_tab(app);
        if (key == SDLK_LEFT && tab > 0U) --tab;
        else if (key == SDLK_RIGHT && tab + 1U < tabs) ++tab;
        else if (key == SDLK_UP) { set_keyboard_focus(app, FOCUS_ARCHIVE, 0U); break; }
        else if (key == SDLK_DOWN || is_enter(key)) {
            set_keyboard_focus(app, app->chat_search_open ? FOCUS_CHAT_QUERY : FOCUS_CHATS, 0U);
            app->search_focused = app->chat_search_open;
            break;
        }
        if (folder_tab_id(app, tab) != app->active_folder_id) select_folder(app, folder_tab_id(app, tab));
        app->focus_index = tab;
        break;
    }
    case FOCUS_CHAT_QUERY:
        if (key == SDLK_BACKSPACE) { erase_last_utf8(app->search); chat_search_changed(app); }
        else if (is_enter(key) || key == SDLK_DOWN) set_keyboard_focus(app, FOCUS_CHATS, 0U);
        else if (key != SDLK_UP) app->search_focused = true;
        break;
    case FOCUS_CHATS:
        if (key == SDLK_UP && app->selected_chat > 0U) { --app->selected_chat; reveal_selected_chat(app); }
        else if (key == SDLK_UP) {
            if (app->chat_search_open) set_keyboard_focus(app, FOCUS_CHAT_QUERY, 0U);
            else if (folder_tab_count(app) > 0U && !app->show_archive) set_keyboard_focus(app, FOCUS_FOLDERS, active_folder_tab(app));
            else set_keyboard_focus(app, FOCUS_ARCHIVE, 0U);
            app->search_focused = app->chat_search_open;
        } else if (key == SDLK_DOWN && app->selected_chat + 1U < chat_row_count(app)) {
            ++app->selected_chat; reveal_selected_chat(app);
        } else if (key == SDLK_DOWN && app->search[0] == '\0' && app->active_folder_id == 0) request_more_chats(app, app->show_archive);
        else if (key == SDLK_HOME) { app->selected_chat = 0U; reveal_selected_chat(app); }
        else if (key == SDLK_END && chat_row_count(app)) { app->selected_chat = chat_row_count(app) - 1U; reveal_selected_chat(app); }
        else if (is_enter(key)) activate_chat_row(app, app->selected_chat);
        else if (key == SDLK_M || key == SDLK_MENU || key == SDLK_APPLICATION) {
            ChatRow entry;
            if (chat_row_at(app, app->selected_chat, &entry) && entry.kind != CHAT_ROW_MESSAGE) {
                const ChatLayout layout = current_layout(app);
                const float row_y = layout.list.y + (float)app->selected_chat * layout.row_height - app->chat_scroll;
                open_chat_menu(app, entry.chat_id, layout.list.x + layout.list.w * 0.35f, row_y + layout.row_height * 0.6f);
            }
        }
        break;
    case FOCUS_HEADER: {
        Chat *chat = find_chat(app, app->active_chat_id);
        if (!chat) break;
        if (selecting(app)) {
            if (key == SDLK_LEFT) app->focus_index = 0U;
            else if (key == SDLK_RIGHT) app->focus_index = 1U;
            else if (key == SDLK_DOWN) set_keyboard_focus(app, FOCUS_MESSAGES, 0U);
            else if (is_enter(key)) activate_header(app, app->focus_index);
            break;
        }
        if (app->focus_index == 1U && chat->archive_member) app->focus_index = 0U;
        if (key == SDLK_LEFT && app->focus_index > 0U) {
            --app->focus_index;
            if (app->focus_index == 1U && chat->archive_member) app->focus_index = 0U;
        } else if (key == SDLK_RIGHT && app->focus_index < 4U) {
            ++app->focus_index;
            if (app->focus_index == 1U && chat->archive_member) ++app->focus_index;
        } else if (key == SDLK_DOWN) set_keyboard_focus(app, FOCUS_MESSAGES, 0U);
        else if (is_enter(key)) activate_header(app, app->focus_index);
        break;
    }
    case FOCUS_MESSAGES: {
        if (app->topics_open) {
            topics_key(app, key);
            break;
        }
        if ((key == SDLK_LEFT || key == SDLK_RIGHT) && app->audio != NULL && app->audio_message_id == app->focused_message_id) {
            audio_seek_by(app, key == SDLK_LEFT ? -5.0 : 5.0);
            break;
        }
        if (app->message_count > 0U && (key == SDLK_S || selecting(app))) {
            const Message *current = &app->messages[focused_message_index(app)];
            if (!selecting(app)) { selection_start(app, current); break; }
            if (key == SDLK_SPACE || key == SDLK_S) { selection_toggle(app, current); break; }
            if (is_enter(key)) { forward_open_selection(app); break; }
        }
        if (key == SDLK_SPACE && audio_active(app)) {
            audio_toggle(app);
            break;
        }
        if (app->message_count == 0U) {
            if (is_enter(key) && app->history_failed) { retry_history(app); break; }
            if (key == SDLK_UP) set_keyboard_focus(app, FOCUS_HEADER, 0U);
            else if (key == SDLK_DOWN || is_enter(key)) set_keyboard_focus(app, FOCUS_COMPOSER, 2U);
            break;
        }
        size_t selected = focused_message_index(app);
        size_t above = album_first(app, selected);
        if (above > 0U) above = album_lead(app, above - 1U);
        const bool can_go_up = album_first(app, selected) > 0U;
        if (key == SDLK_UP && can_go_up) selected = above;
        else if (key == SDLK_UP) {
            if (app->history_failed && app->history_older) retry_history(app);
            else if (!app->history_exhausted) request_older_history(app);
            else set_keyboard_focus(app, FOCUS_HEADER, 0U);
        } else if (key == SDLK_DOWN && selected + 1U < app->message_count) selected = album_lead(app, selected + 1U);
        else if (key == SDLK_DOWN && !app->history_at_newest) request_newer_history(app);
        else if (key == SDLK_DOWN) set_keyboard_focus(app, FOCUS_COMPOSER, 2U);
        else if (key == SDLK_PAGEUP) {
            selected = selected > 8U ? selected - 8U : 0U;
            if (selected == 0U) request_older_history(app);
        } else if (key == SDLK_PAGEDOWN) selected = SDL_min(app->message_count - 1U, selected + 8U);
        else if (key == SDLK_HOME) set_keyboard_focus(app, FOCUS_HEADER, 0U);
        else if (key == SDLK_END) jump_to_latest(app);
        else if (is_enter(key)) {
            const ChatLayout layout = current_layout(app);
            open_message_menu(app, app->messages[selected].id, layout.messages.x + px(app, 40.0f),
                              layout.messages.y + px(app, 30.0f));
        }
        if (app->keyboard_focus == FOCUS_MESSAGES && key != SDLK_END && app->message_count > 0U) {
            if (selected >= app->message_count) selected = app->message_count - 1U;
            app->focused_message_id = app->messages[selected].id;
            reveal_focused_message(app);
            read_focused_message(app, selected);
        }
        break;
    }
    case FOCUS_COMPOSER: {
        static const size_t order[5] = {1U, 2U, 4U, 0U, 3U};
        size_t position = 0U;
        while (position < 5U && order[position] != app->focus_index) ++position;
        if (position >= 5U) position = 1U;
        if (key == SDLK_LEFT && position > 0U) app->focus_index = order[position - 1U];
        else if (key == SDLK_RIGHT && position < 4U) app->focus_index = order[position + 1U];
        else if (key == SDLK_UP) set_keyboard_focus(app, app->replying_to_id ? FOCUS_REPLY_CANCEL :
                                                    (!messages_at_bottom(app) || !app->history_at_newest ? FOCUS_JUMP_LATEST : FOCUS_MESSAGES), 0U);
        else if (is_enter(key)) {
            if (app->focus_index < 2U) open_file_dialog(app, (int)app->focus_index + 1);
            else if (app->focus_index == 4U) open_picker(app, app->picker_tab);
            else if (app->focus_index == 2U) start_composer_edit(app);
            else send_text_message(app);
        }
        break;
    }
    case FOCUS_REPLY_CANCEL:
        if (is_enter(key)) {
            app->replying_to_id = 0;
            app->reply_sender[0] = app->reply_text[0] = '\0';
            set_keyboard_focus(app, FOCUS_COMPOSER, 2U);
        } else if (key == SDLK_UP) set_keyboard_focus(app, !messages_at_bottom(app) || !app->history_at_newest ? FOCUS_JUMP_LATEST : FOCUS_MESSAGES, 0U);
        else if (key == SDLK_DOWN) set_keyboard_focus(app, FOCUS_COMPOSER, 2U);
        break;
    case FOCUS_JUMP_LATEST:
        if (is_enter(key)) jump_to_latest(app);
        else if (key == SDLK_UP) set_keyboard_focus(app, FOCUS_MESSAGES, 0U);
        else if (key == SDLK_DOWN) set_keyboard_focus(app, FOCUS_COMPOSER, 2U);
        break;
    default:
        set_keyboard_focus(app, FOCUS_CHATS, 0U);
        break;
    }
}

bool window_to_render_coordinates(App *app, float window_x, float window_y,
                                         float *render_x, float *render_y)
{
    int render_width = 0;
    int render_height = 0;
    int window_width = 0;
    int window_height = 0;
    SDL_GetRenderOutputSize(app->renderer, &render_width, &render_height);
    SDL_GetWindowSize(app->window, &window_width, &window_height);
    if (window_width <= 0 || window_height <= 0 || render_width <= 0 || render_height <= 0)
        return false;
    *render_x = window_x * (float)render_width / (float)window_width;
    *render_y = window_y * (float)render_height / (float)window_height;
    return true;
}

static const Hit *hit_at(const App *app, float x, float y)
{
    for (size_t i = app->hit_count; i > 0U; --i) {
        const Hit *hit = &app->hits[i - 1U];
        if (x >= hit->rect.x && x < hit->rect.x + hit->rect.w && y >= hit->rect.y && y < hit->rect.y + hit->rect.h)
            return hit;
    }
    return NULL;
}

static void cancel_reply_or_edit(App *app)
{
    const bool was_editing = app->editing_message_id != 0;
    app->replying_to_id = 0;
    app->editing_message_id = 0;
    app->editing_caption = false;
    app->reply_sender[0] = '\0';
    app->reply_text[0] = '\0';
    if (was_editing) {
        Chat *chat = find_chat(app, app->active_chat_id);
        if (chat) copy_text(app->input, sizeof(app->input), chat->draft);
    }
}

static void handle_search_hit(App *app, const Hit *hit)
{
    const size_t visible = search_visible_rows(app);
    if (hit->kind == HIT_SEARCH_QUERY) {
        set_keyboard_focus(app, FOCUS_SEARCH_QUERY, 0U);
        app->message_search_focused = true;
    } else if (hit->kind == HIT_SEARCH_SUBMIT) {
        set_keyboard_focus(app, FOCUS_SEARCH_SUBMIT, 0U);
        app->search_selected = 0U;
        request_message_search(app, false);
    } else if (hit->kind == HIT_SEARCH_RESULT) {
        jump_to_search_result(app, hit->value);
        set_keyboard_focus(app, FOCUS_MESSAGES, 0U);
        app->focused_message_id = hit->value;
    } else if (hit->kind == HIT_SEARCH_PREVIOUS) {
        app->search_result_offset = app->search_result_offset > visible ? app->search_result_offset - visible : 0U;
    } else if (hit->kind == HIT_SEARCH_MORE) {
        if (app->search_result_offset + visible < app->search_result_count) app->search_result_offset += visible;
        else if (app->search_next_from_id != 0) request_message_search(app, true);
    }
}

static bool viewer_button(App *app, HitKind kind)
{
    if (kind == HIT_VIEWER_FULLSCREEN) viewer_toggle_fullscreen(app);
    else if (kind == HIT_VIEWER_SAVE) viewer_save(app);
    else if (kind == HIT_VIEWER_OPEN_WITH) viewer_open_with(app);
    else if (kind == HIT_VIEWER_ROTATE) viewer_rotate(app);
    else if (kind == HIT_VIEWER_ACTUAL) viewer_actual_size(app);
    else return false;
    return true;
}

static bool inside(const Box *box, float x, float y)
{
    return box->w > 0.0f && x >= box->x && x < box->x + box->w && y >= box->y && y < box->y + box->h;
}

/* The seek bar follows the pointer and jumps once, when it is let go: seeking on every pixel would stall slow machines. */
static void drag_video_controls(App *app, float x)
{
    if (!app->video_dragging && !app->volume_dragging) {
        if (inside(&app->video_seek_box, app->mouse_press_x, app->mouse_press_y)) app->video_dragging = true;
        else if (inside(&app->video_volume_box, app->mouse_press_x, app->mouse_press_y)) app->volume_dragging = true;
        else return;
    }
    const Box *box = app->video_dragging ? &app->video_seek_box : &app->video_volume_box;
    const double fraction = SDL_clamp((double)((x - box->x) / box->w), 0.0, 1.0);
    if (app->video_dragging) app->video_drag_fraction = fraction;
    else video_set_volume(app, (int)(fraction * 100.0 + 0.5));
    viewer_touch(app);
}

void handle_mouse_button(App *app, const SDL_MouseButtonEvent *button)
{
    app->pointer_seen = true;
    app->keyboard_mode = false;
    const bool right_button = button->button == SDL_BUTTON_RIGHT;
    if (button->button != SDL_BUTTON_LEFT && !right_button) return;
    float x = 0.0f;
    float y = 0.0f;
    if (!window_to_render_coordinates(app, button->x, button->y, &x, &y)) return;
    app->pointer_x = x;
    app->pointer_y = y;
    const Hit *hit = hit_at(app, x, y);
    const HitKind kind = hit ? hit->kind : HIT_NONE;

    if ((kind == HIT_TOAST || kind == HIT_TOAST_CLOSE || kind == HIT_TOAST_RETRY) && !app->video_dragging && !app->volume_dragging) {
        if (kind == HIT_TOAST_CLOSE || right_button) notify_dismiss(app, hit->index);
        else if (kind == HIT_TOAST_RETRY) notify_retry(app, hit->index);
        else notify_open(app, hit->index);
        return;
    }
    if (app->file_picker_open) {
        if (kind == HIT_PICKER_CANCEL) app->file_picker_open = false;
        else if (kind == HIT_PICKER_PARENT) open_parent_folder(app);
        else if (kind == HIT_PICKER_ACCEPT) activate_file_choice(app);
        else if (kind == HIT_PICKER_ROW && hit->index < app->file_choice_count) {
            const bool again = app->file_choice_selected == hit->index;
            app->file_choice_selected = hit->index;
            if (button->clicks >= 2 || (again && app->file_choices[hit->index].directory)) activate_file_choice(app);
        }
        return;
    }
    if (app->video_open) {
        if (button->button != SDL_BUTTON_LEFT) return;
        viewer_touch(app);
        const bool dragged = app->video_dragging || app->volume_dragging;
        if (app->video_dragging) video_seek_fraction(app, app->video_drag_fraction);
        app->video_dragging = app->volume_dragging = false;
        if (dragged) return;
        if (viewer_button(app, kind)) return;
        if (kind == HIT_VIDEO_CLOSE) close_video_player(app);
        else if (kind == HIT_VIDEO_MUTE) video_toggle_mute(app);
        else if (kind == HIT_VIDEO_TOGGLE) video_toggle(app);
        else if (kind == HIT_VIDEO_SEEK && hit->rect.w > 0.0f) video_seek_fraction(app, (double)((x - hit->rect.x) / hit->rect.w));
        return;
    }
    if (app->photo_viewer_open) {
        if (button->button != SDL_BUTTON_LEFT) return;
        viewer_touch(app);
        if (viewer_button(app, kind)) return;
        if (kind == HIT_VIEWER_STEP) viewer_step(app, (int)hit->value);
        else if (kind == HIT_VIEWER_ZOOM) {
            if (hit->value == 0) viewer_reset(app);
            else viewer_zoom_center(app, hit->value > 0 ? 1.25f : 0.8f);
        } else if (kind == HIT_VIEWER_IMAGE) {
            if (button->clicks >= 2) {
                if (app->viewer_zoom > 1.01f) viewer_reset(app);
                else viewer_zoom_by(app, 2.5f, app->pointer_x, app->pointer_y);
            }
        } else if (kind == HIT_VIEWER_CLOSE) close_photo_viewer(app);
        return;
    }
    if (app->reader_message_id != 0 && !app->settings_open) {
        if (kind == HIT_READER_CLOSE) app->reader_message_id = 0;
        else if (kind == HIT_LINK) {
            const Message *linked = find_message(app, app->active_chat_id, hit->value);
            if (linked != NULL && hit->index < linked->link_count) open_link(app, linked->links[hit->index].url);
        }
        return;
    }
    if (app->settings_open) {
        if (kind == HIT_SETTINGS_BACK) {
            if (app->settings_page != 0) settings_open_page(app, 0);
            else app->settings_open = false;
        } else if (kind == HIT_SETTINGS_ROW) {
            if (app->settings_selected != hit->index) app->settings_confirm = 0;
            app->settings_selected = hit->index;
            settings_activate(app, 0);
        }
        return;
    }
    if (!app->authenticated) {
        if (kind == HIT_AUTH_FIELD) app->auth_selected = 0U;
        else if (kind == HIT_AUTH_QR) handle_key(app, SDLK_Q);
        else if (kind == HIT_AUTH_CONTINUE) send_auth_input(app);
        return;
    }
    if (app->forward_open) {
        if (kind == HIT_FORWARD_CLOSE) forward_close(app);
        else if (kind == HIT_FORWARD_CHAT) {
            app->forward_selected = hit->index;
            app->forward_focus = FORWARD_LIST;
            forward_tick(app, hit->value);
        } else if (kind == HIT_FORWARD_OPTION) {
            app->forward_focus = (int)hit->index;
            forward_toggle(app, (int)hit->index);
            if (hit->index == FORWARD_SEND) forward_send(app);
        }
        return;
    }
    if (app->picker_open && app->picker_preview) {
        if (kind == HIT_PICKER_SEND) picker_activate(app, app->picker_index);
        else if (kind != HIT_BLOCK) app->picker_preview = false;
        return;
    }
    if (app->picker_open) {
        if (kind == HIT_PICKER_TAB) { app->picker_row = 0; picker_select_tab(app, (int)hit->index); return; }
        if (kind == HIT_PICKER_STRIP) {
            app->picker_row = 1;
            if (hit->index == app->picker_strip && app->picker_tab == PICKER_STICKERS) picker_key(app, SDLK_RETURN);
            else picker_select_strip(app, hit->index);
            return;
        }
        if (kind == HIT_PICKER_CELL) {
            app->picker_row = 2;
            picker_activate(app, hit->index);
            return;
        }
        if (kind == HIT_BLOCK) return;
        close_picker(app);
        if (kind == HIT_PICKER_OPEN) return;
    }
    if (app->misc_open) {
        if (kind == HIT_MISC_ITEM) activate_misc(app, hit->index);
        else if (kind != HIT_BLOCK) app->misc_open = false;
        return;
    }
    if (app->profile_open) {
        if (kind == HIT_PROFILE_BUTTON && !app->profile_editing) {
            app->profile_selection = hit->index;
            profile_activate(app, hit->index);
        } else if (kind != HIT_BLOCK) close_profile(app);
        return;
    }
    if (app->leave_confirmation) {
        if (kind == HIT_LEAVE_CONFIRM) confirm_leave_chat(app);
        else if (kind == HIT_LEAVE_CANCEL || kind != HIT_BLOCK) app->leave_confirmation = false;
        return;
    }
    if (app->chat_menu_open) {
        if (kind == HIT_CHAT_MENU_ITEM) execute_chat_menu_row(app, hit->index);
        else if (kind != HIT_BLOCK) app->chat_menu_open = false;
        return;
    }
    if (app->delete_confirmation) {
        if (kind == HIT_DELETE_CONFIRM) confirm_delete_message(app);
        else if (kind == HIT_DELETE_CANCEL || kind != HIT_BLOCK) app->delete_confirmation = false;
        return;
    }
    if (app->message_action_open) {
        if (kind == HIT_MENU_ITEM) {
            app->menu_selection = hit->index;
            execute_selected_message_action(app);
        } else if (kind != HIT_BLOCK) app->message_action_open = false;
        return;
    }
    if (app->details_message_id != 0) {
        if (kind == HIT_DETAILS_COPY) {
            Message *message = find_message(app, app->active_chat_id, hit->value);
            if (message && message->text[0]) {
                (void)SDL_SetClipboardText(message->text);
                copy_text(app->status, sizeof(app->status), "Message text copied.");
            }
        } else if (kind != HIT_BLOCK) app->details_message_id = 0;
        return;
    }
    if (app->message_search_open) {
        if (kind >= HIT_SEARCH_QUERY && kind <= HIT_SEARCH_MORE) handle_search_hit(app, hit);
        else if (kind != HIT_BLOCK) {
            app->message_search_open = false;
            set_keyboard_focus(app, FOCUS_HEADER, 3U);
        }
        return;
    }
    if (kind != HIT_CHAT_SEARCH) app->search_focused = false;
    Message *message = NULL;
    if (kind == HIT_MESSAGE || kind == HIT_MEDIA || kind == HIT_REACTION || kind == HIT_RETRY || kind == HIT_REPLY_QUOTE || kind == HIT_LINK ||
        kind == HIT_FORWARD_ORIGIN)
        message = find_message(app, app->active_chat_id, hit->value);
    if (message != NULL && selecting(app) && !right_button) {
        set_keyboard_focus(app, FOCUS_MESSAGES, 0U);
        app->focused_message_id = message->id;
        selection_toggle(app, message);
        return;
    }
    switch (kind) {
    case HIT_MISC:
        set_keyboard_focus(app, FOCUS_MISC, 0U);
        app->misc_open = true;
        app->misc_selected = 0U;
        break;
    case HIT_CHAT_SEARCH:
        app->chat_search_open = true;
        set_keyboard_focus(app, FOCUS_CHAT_QUERY, 0U);
        app->search_focused = true;
        break;
    case HIT_SAVED:
        set_keyboard_focus(app, FOCUS_SAVED, 0U);
        open_saved_messages(app);
        break;
    case HIT_ARCHIVE:
        toggle_archive_list(app);
        set_keyboard_focus(app, FOCUS_CHATS, 0U);
        break;
    case HIT_CHAT_ROW:
        app->selected_chat = hit->index;
        set_keyboard_focus(app, FOCUS_CHATS, 0U);
        if (right_button) open_chat_menu(app, hit->value, x, y);
        else activate_chat_row(app, hit->index);
        break;
    case HIT_FOLDER_TAB:
        set_keyboard_focus(app, FOCUS_FOLDERS, hit->index);
        select_folder(app, (int)hit->value);
        break;
    case HIT_CHAT_SCROLLBAR: {
        const ChatLayout layout = current_layout(app);
        const float fraction = (y - layout.list.y) / fmaxf(1.0f, layout.list.h);
        app->chat_scroll = SDL_clamp(fraction, 0.0f, 1.0f) * chat_scroll_limit(app);
        break;
    }
    case HIT_HEADER:
        set_keyboard_focus(app, FOCUS_HEADER, hit->index);
        activate_header(app, hit->index);
        break;
    case HIT_JUMP:
        jump_to_latest(app);
        break;
    case HIT_TOPIC_ROW:
        set_keyboard_focus(app, FOCUS_MESSAGES, 0U);
        if (app->topic_selected == hit->index || button->clicks >= 2) open_topic_row(app, hit->index);
        else app->topic_selected = hit->index;
        break;
    case HIT_COMMENTS:
        open_comments(app, find_message(app, app->active_chat_id, hit->value));
        break;
    case HIT_AUDIO_TOGGLE:
        audio_toggle(app);
        break;
    case HIT_AUDIO_CLOSE:
        app->audio_pending_message_id = 0;
        stop_audio(app);
        break;
    case HIT_AUDIO_SEEK:
        if (hit->rect.w > 0.0f) audio_seek_fraction(app, (double)((x - hit->rect.x) / hit->rect.w));
        break;
    case HIT_REPLY_QUOTE:
        open_reply_target(app, message);
        break;
    case HIT_HISTORY_RETRY:
        retry_history(app);
        break;
    case HIT_LINK:
        if (message != NULL && hit->index < message->link_count) open_link(app, message->links[hit->index].url);
        break;
    case HIT_MEDIA:
        if (!message) break;
        set_keyboard_focus(app, FOCUS_MESSAGES, 0U);
        app->focused_message_id = message->id;
        if (right_button) open_message_menu(app, message->id, x, y);
        else activate_message_media(app, message);
        break;
    case HIT_REACTION:
        if (message && hit->index < message->reaction_count)
            set_reaction(app, message, message->reaction_emoji[hit->index], !message->reaction_chosen[hit->index]);
        break;
    case HIT_RETRY:
        if (!message) break;
        app->action_message_id = message->id;
        execute_message_action(app, ACTION_RETRY);
        break;
    case HIT_MESSAGE:
        if (!message) break;
        set_keyboard_focus(app, FOCUS_MESSAGES, 0U);
        open_message_menu(app, message->id, x, y);
        break;
    case HIT_ATTACH_FILE:
        set_keyboard_focus(app, FOCUS_COMPOSER, 1U);
        open_file_dialog(app, 2);
        break;
    case HIT_ATTACH_PHOTO:
        set_keyboard_focus(app, FOCUS_COMPOSER, 0U);
        open_file_dialog(app, 1);
        break;
    case HIT_COMPOSER:
        start_composer_edit(app);
        break;
    case HIT_PICKER_OPEN:
        set_keyboard_focus(app, FOCUS_COMPOSER, 4U);
        open_picker(app, app->picker_tab);
        break;
    case HIT_SEND:
        set_keyboard_focus(app, FOCUS_COMPOSER, 3U);
        send_text_message(app);
        break;
    case HIT_REPLY_CANCEL:
        cancel_reply_or_edit(app);
        set_keyboard_focus(app, FOCUS_COMPOSER, 2U);
        break;
    case HIT_FORWARD_ORIGIN:
        if (message != NULL) (void)open_message_in_chat(app, message->forward_chat_id, message->forward_message_id);
        break;
    default:
        break;
    }
}

void update_mouse_drag(App *app, float x, float y)
{
    if (!app->mouse_press_pending || !app->mouse_left_down) return;
    if (app->video_open) {
        drag_video_controls(app, x);
        return;
    }
    if (app->photo_viewer_open) {
        const Box area = app->viewer_area;
        if (app->mouse_press_x < area.x || app->mouse_press_x > area.x + area.w ||
            app->mouse_press_y < area.y || app->mouse_press_y > area.y + area.h) return;
        if (!app->mouse_dragging && fabsf(x - app->mouse_press_x) + fabsf(y - app->mouse_press_y) >= 4.0f)
            app->mouse_dragging = true;
        if (app->mouse_dragging) {
            app->viewer_pan_x += x - app->mouse_last_x;
            app->viewer_pan_y += y - app->mouse_last_y;
        }
        app->mouse_last_x = x;
        app->mouse_last_y = y;
        app->pointer_x = x;
        app->pointer_y = y;
        return;
    }
    if (app->file_picker_open || app->reader_message_id != 0 || app->settings_open || app->forward_open) return;
    app->pointer_x = x;
    app->pointer_y = y;
    const float total_y = y - app->mouse_press_y;
    if (!app->mouse_dragging && fabsf(total_y) >= 12.0f) app->mouse_dragging = true;
    if (!app->mouse_dragging) {
        app->mouse_last_y = y;
        return;
    }
    app->mouse_drag_remainder += y - app->mouse_last_y;
    app->mouse_last_y = y;
    const ChatLayout layout = current_layout(app);
    if (app->mouse_press_x < layout.right.x) {
        if (app->mouse_press_y >= layout.list.y) {
            if (app->mouse_press_x >= layout.list.x + layout.list.w - px(app, 8.0f)) {
                const float fraction = (y - layout.list.y) / fmaxf(1.0f, layout.list.h);
                app->chat_scroll = SDL_clamp(fraction, 0.0f, 1.0f) * chat_scroll_limit(app);
            } else {
                scroll_chats(app, -app->mouse_drag_remainder);
                app->chat_scroll = app->chat_scroll_target;
                app->chat_scroll_seen = app->chat_scroll;
            }
            app->mouse_drag_remainder = 0.0f;
        }
    } else if (app->active_chat_id != 0) {
        const uint64_t now = SDL_GetTicks();
        const float delta = app->mouse_drag_remainder;
        app->scroll_pending = 0.0f;
        app->scroll_velocity = 0.0f;
        (void)scroll_messages_by(app, delta);
        const float elapsed = (float)SDL_max(1U, now - app->drag_tick);
        const float sample = delta / elapsed * 16.0f;
        app->drag_velocity = elapsed > 80.0f ? sample : app->drag_velocity * 0.6f + sample * 0.4f;
        app->drag_tick = now;
        app->mouse_drag_remainder = 0.0f;
    }
}

void begin_mouse_press(App *app, float window_x, float window_y)
{
    float x = 0.0f;
    float y = 0.0f;
    if (!window_to_render_coordinates(app, window_x, window_y, &x, &y)) return;
    app->pointer_x = x;
    app->pointer_y = y;
    app->pointer_seen = true;
    app->mouse_press_x = x;
    app->mouse_press_y = y;
    app->mouse_last_y = y;
    app->mouse_last_x = x;
    app->mouse_drag_remainder = 0.0f;
    app->mouse_dragging = false;
    app->scroll_pending = 0.0f;
    app->scroll_velocity = 0.0f;
    app->drag_velocity = 0.0f;
    app->drag_tick = SDL_GetTicks();
    app->mouse_press_polled = false;
    app->mouse_press_pending = true;
}

void finish_mouse_press(App *app, const SDL_MouseButtonEvent *button)
{
    if (app->mouse_press_pending && !app->mouse_dragging) handle_mouse_button(app, button);
    if (app->mouse_dragging && app->active_chat_id != 0 && app->mouse_press_x >= app->layout.right.x &&
        SDL_GetTicks() - app->drag_tick < 90U && fabsf(app->drag_velocity) > 2.0f && !app->reduced_motion)
        app->scroll_velocity = SDL_clamp(app->drag_velocity, -90.0f, 90.0f);
    app->mouse_press_pending = false;
    app->mouse_press_polled = false;
    app->mouse_dragging = false;
    app->mouse_drag_remainder = 0.0f;
}
