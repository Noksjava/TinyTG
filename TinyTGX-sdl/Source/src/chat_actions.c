#include "chat_actions.h"
#include "actions.h"
#include "input.h"
#include "layout.h"
#include "profile.h"
#include "requests.h"
#include "state.h"
#include "threads.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool is_saved_chat(const App *app, const Chat *chat);
static void chat_list_json(const App *app, const Chat *chat, char *out, size_t capacity, bool *pinned);
static int search_generation_of(const JsonValue *root, const char *prefix);

static bool is_saved_chat(const App *app, const Chat *chat)
{
    return app->my_user_id != 0 && chat->private_user_id == app->my_user_id;
}

static void chat_list_json(const App *app, const Chat *chat, char *out, size_t capacity, bool *pinned)
{
    int64_t order = 0;
    if (chat_in_current_list(app, chat, &order, pinned)) {
        if (app->show_archive) copy_text(out, capacity, "{\"@type\":\"chatListArchive\"}");
        else if (app->active_folder_id != 0)
            snprintf(out, capacity, "{\"@type\":\"chatListFolder\",\"chat_folder_id\":%d}", app->active_folder_id);
        else copy_text(out, capacity, "{\"@type\":\"chatListMain\"}");
        return;
    }
    *pinned = chat->archive_member ? chat->archive_pinned : chat->main_pinned;
    copy_text(out, capacity, chat->archive_member ? "{\"@type\":\"chatListArchive\"}" : "{\"@type\":\"chatListMain\"}");
}

void open_chat_menu(App *app, int64_t chat_id, float x, float y)
{
    if (find_chat(app, chat_id) == NULL) return;
    app->chat_menu_open = true;
    app->chat_menu_mode = 0;
    app->chat_menu_chat_id = chat_id;
    app->chat_menu_selection = 0U;
    app->chat_menu_x = x;
    app->chat_menu_y = y;
}

int chat_menu_action_at(App *app, const Chat *chat, size_t row, const char **label)
{
    if (app->chat_menu_mode != 0) return moderation_action_at(app, row, label);
    size_t index = 0U;
    const bool saved = is_saved_chat(app, chat);
    bool pinned = false;
    char list[96];
    chat_list_json(app, chat, list, sizeof(list), &pinned);
#define CHAT_ITEM(condition, action, text) \
    do { if (condition) { if (index == row) { *label = (text); return (action); } ++index; } } while (0)
    CHAT_ITEM(chat->id != app->active_chat_id, CHAT_ACTION_OPEN, "OPEN");
    CHAT_ITEM(true, CHAT_ACTION_INFO, saved ? "MY PROFILE" : "CHAT INFO");
    CHAT_ITEM(chat->unread_count > 0, CHAT_ACTION_READ, "MARK AS READ");
    CHAT_ITEM(!saved, CHAT_ACTION_MUTE, chat_muted(app, chat) ? "UNMUTE" : "MUTE");
    CHAT_ITEM(true, CHAT_ACTION_PIN, pinned ? "UNPIN" : "PIN");
    CHAT_ITEM(!saved, CHAT_ACTION_ARCHIVE, chat->archive_member ? "UNARCHIVE" : "ARCHIVE");
    CHAT_ITEM(!saved, CHAT_ACTION_LEAVE, leave_chat_label(app, chat));
#undef CHAT_ITEM
    *label = "";
    return -1;
}

size_t chat_menu_count(App *app, const Chat *chat)
{
    size_t count = 0U;
    const char *label = NULL;
    while (chat_menu_action_at(app, chat, count, &label) >= 0) ++count;
    return count;
}

const char *leave_chat_label(App *app, const Chat *chat)
{
    (void)app;
    if (chat->private_user_id != 0) return "DELETE CHAT";
    return chat->is_channel ? "LEAVE CHANNEL" : "LEAVE GROUP";
}

const char *leave_chat_question(App *app, const Chat *chat)
{
    (void)app;
    if (chat->private_user_id != 0) return "Delete this chat for you?";
    return chat->is_channel ? "Leave this channel?" : "Leave this group?";
}

void set_chat_muted(App *app, int64_t chat_id, bool muted)
{
    Chat *chat = find_chat(app, chat_id);
    if (chat == NULL) return;
    char request[640];
    snprintf(request, sizeof(request),
        "{\"@type\":\"setChatNotificationSettings\",\"chat_id\":%lld,\"notification_settings\":{"
        "\"@type\":\"chatNotificationSettings\",\"use_default_mute_for\":false,\"mute_for\":%d,"
        "\"use_default_sound\":true,\"use_default_show_preview\":true,\"use_default_mute_stories\":true,"
        "\"use_default_story_sound\":true,\"use_default_show_story_poster\":true,"
        "\"use_default_disable_pinned_message_notifications\":true,\"use_default_disable_mention_notifications\":true}}",
        (long long)chat_id, muted ? 2147483647 : 0);
    send_request(app, request);
    chat->mute_default = false;
    chat->mute_for = muted ? 2147483647 : 0;
    copy_text(app->status, sizeof(app->status), muted ? "Chat muted." : "Chat unmuted.");
}

void execute_chat_menu_row(App *app, size_t row)
{
    Chat *chat = find_chat(app, app->chat_menu_chat_id);
    if (chat == NULL) { app->chat_menu_open = false; return; }
    const char *label = NULL;
    const int action = chat_menu_action_at(app, chat, row, &label);
    if (app->chat_menu_mode != 0) {
        if (action >= 0) execute_moderation(app, action);
        app->chat_menu_open = false;
        app->chat_menu_mode = 0;
        return;
    }
    app->chat_menu_open = false;
    char request[320];
    if (action == CHAT_ACTION_OPEN) open_chat_by_id(app, chat->id);
    else if (action == CHAT_ACTION_INFO) {
        if (is_saved_chat(app, chat)) open_my_profile(app);
        else open_chat_profile(app, chat->id);
    }
    else if (action == CHAT_ACTION_READ) {
        view_message(app, chat->id, chat->last_message_id, true);
        copy_text(app->status, sizeof(app->status), "Marked as read.");
    } else if (action == CHAT_ACTION_MUTE) set_chat_muted(app, chat->id, !chat_muted(app, chat));
    else if (action == CHAT_ACTION_PIN) {
        bool pinned = false;
        char list[96];
        chat_list_json(app, chat, list, sizeof(list), &pinned);
        snprintf(request, sizeof(request), "{\"@type\":\"toggleChatIsPinned\",\"chat_list\":%s,\"chat_id\":%lld,\"is_pinned\":%s}",
                 list, (long long)chat->id, pinned ? "false" : "true");
        send_request(app, request);
    } else if (action == CHAT_ACTION_ARCHIVE) {
        if (chat->id == app->active_chat_id) move_active_chat_archive(app);
        else {
            snprintf(request, sizeof(request), "{\"@type\":\"addChatToList\",\"chat_id\":%lld,\"chat_list\":{\"@type\":\"chatList%s\"}}",
                     (long long)chat->id, chat->archive_member ? "Main" : "Archive");
            send_request(app, request);
            copy_text(app->status, sizeof(app->status), chat->archive_member ? "Moving chat to Main\xE2\x80\xA6" : "Archiving chat\xE2\x80\xA6");
        }
    } else if (action == CHAT_ACTION_LEAVE) {
        app->leave_confirmation = true;
        app->leave_confirm_selected = false;
        app->confirm_sign_out = false;
        app->confirm_moderation = 0;
        app->leave_chat_id = chat->id;
    }
}

void confirm_leave_chat(App *app)
{
    app->leave_confirmation = false;
    if (app->confirm_sign_out) {
        request_sign_out(app);
        return;
    }
    if (app->confirm_moderation != 0) {
        confirm_moderation(app);
        return;
    }
    Chat *chat = find_chat(app, app->leave_chat_id);
    if (chat == NULL || is_saved_chat(app, chat)) return;
    char request[256];
    if (chat->private_user_id != 0)
        snprintf(request, sizeof(request),
                 "{\"@type\":\"deleteChatHistory\",\"chat_id\":%lld,\"remove_from_chat_list\":true,\"revoke\":false}",
                 (long long)chat->id);
    else snprintf(request, sizeof(request), "{\"@type\":\"leaveChat\",\"chat_id\":%lld}", (long long)chat->id);
    send_request(app, request);
    copy_text(app->status, sizeof(app->status), chat->private_user_id != 0 ? "Chat deleted." : "Left the chat.");
    if (chat->id == app->active_chat_id) {
        snprintf(request, sizeof(request), "{\"@type\":\"closeChat\",\"chat_id\":%lld}", (long long)chat->id);
        send_request(app, request);
        app->active_chat_id = 0;
        reset_thread(app);
        ++app->history_generation;
        set_keyboard_focus(app, FOCUS_CHATS, 0U);
    }
    app->leave_chat_id = 0;
}

void handle_chat_folders(App *app, const JsonValue *folders)
{
    app->folder_count = 0U;
    bool active_exists = false;
    for (size_t i = 0U; i < json_count(folders) && app->folder_count < MAX_FOLDERS; ++i) {
        const JsonValue *info = json_at(folders, i);
        ChatFolder *folder = &app->folders[app->folder_count];
        folder->id = (int)json_integer(json_get(info, "id"), 0);
        const char *name = json_string(json_get(json_get(json_get(info, "name"), "text"), "text"));
        if (name == NULL) name = json_string(json_get(info, "title"));
        copy_text(folder->name, sizeof(folder->name), name ? name : "Folder");
        if (folder->id == 0) continue;
        if (folder->id == app->active_folder_id) active_exists = true;
        ++app->folder_count;
    }
    if (!active_exists && app->active_folder_id != 0) select_folder(app, 0);
}

size_t folder_tab_count(const App *app) { return app->folder_count > 0U ? app->folder_count + 1U : 0U; }

int folder_tab_id(const App *app, size_t index)
{
    return index == 0U || index > app->folder_count ? 0 : app->folders[index - 1U].id;
}

const char *folder_tab_name(const App *app, size_t index)
{
    return index == 0U || index > app->folder_count ? "ALL" : app->folders[index - 1U].name;
}

size_t active_folder_tab(const App *app)
{
    for (size_t i = 0U; i < app->folder_count; ++i)
        if (app->folders[i].id == app->active_folder_id) return i + 1U;
    return 0U;
}

void select_folder(App *app, int folder_id)
{
    app->active_folder_id = folder_id;
    app->selected_chat = 0U;
    app->chat_scroll = 0.0f;
    sort_chats(app);
    if (folder_id == 0) return;
    char request[192];
    snprintf(request, sizeof(request),
             "{\"@type\":\"loadChats\",\"chat_list\":{\"@type\":\"chatListFolder\",\"chat_folder_id\":%d},\"limit\":100,\"@extra\":\"chat_list_folder\"}",
             folder_id);
    send_request(app, request);
}

void chat_search_changed(App *app)
{
    app->public_count = 0U;
    app->found_count = 0U;
    app->public_pending = app->found_pending = false;
    app->global_query[0] = '\0';
    ++app->global_search_generation;
    app->search_changed_tick = app->search[0] ? app_ticks() | 1U : 0U;
    app->chat_scroll = 0.0f;
    app->selected_chat = 0U;
}

void global_search_tick(App *app, uint64_t now)
{
    if (app->search_changed_tick == 0U || app->search[0] == '\0') return;
    if (now - app->search_changed_tick < 450U) return;
    app->search_changed_tick = 0U;
    copy_text(app->global_query, sizeof(app->global_query), app->search);
    char *query = quote_json_text(app->search);
    if (query == NULL) return;
    const size_t capacity = strlen(query) + 320U;
    char *request = malloc(capacity);
    if (request != NULL) {
        snprintf(request, capacity, "{\"@type\":\"searchPublicChats\",\"query\":%s,\"@extra\":\"public_search:%d\"}",
                 query, app->global_search_generation);
        send_request(app, request);
        snprintf(request, capacity,
                 "{\"@type\":\"searchMessages\",\"chat_list\":null,\"query\":%s,\"offset\":\"\",\"limit\":%d,"
                 "\"filter\":null,\"min_date\":0,\"max_date\":0,\"@extra\":\"global_search:%d\"}",
                 query, MAX_SEARCH_EXTRA, app->global_search_generation);
        send_request(app, request);
        app->public_pending = app->found_pending = true;
        free(request);
    }
    free(query);
}

static int search_generation_of(const JsonValue *root, const char *prefix)
{
    const char *extra = json_string(json_get(root, "@extra"));
    const size_t length = strlen(prefix);
    if (extra == NULL || strncmp(extra, prefix, length) != 0) return -1;
    return atoi(extra + length);
}

void handle_public_search(App *app, const JsonValue *root)
{
    if (search_generation_of(root, "public_search:") != app->global_search_generation) return;
    app->public_pending = false;
    app->public_count = 0U;
    const JsonValue *ids = json_get(root, "chat_ids");
    for (size_t i = 0U; i < json_count(ids) && app->public_count < MAX_SEARCH_EXTRA; ++i) {
        const int64_t id = json_integer(json_at(ids, i), 0);
        if (id == 0) continue;
        app->public_results[app->public_count++] = id;
        if (find_chat(app, id) == NULL || find_chat(app, id)->title[0] == '\0') {
            (void)ensure_chat(app, id);
            char request[96];
            snprintf(request, sizeof(request), "{\"@type\":\"getChat\",\"chat_id\":%lld}", (long long)id);
            send_request(app, request);
        }
    }
}

void handle_found_messages(App *app, const JsonValue *root)
{
    if (search_generation_of(root, "global_search:") != app->global_search_generation) return;
    app->found_pending = false;
    app->found_count = 0U;
    const JsonValue *messages = json_get(root, "messages");
    for (size_t i = 0U; i < json_count(messages) && app->found_count < MAX_SEARCH_EXTRA; ++i) {
        const JsonValue *message = json_at(messages, i);
        FoundMessage *found = &app->found_messages[app->found_count];
        found->chat_id = json_integer(json_get(message, "chat_id"), 0);
        found->message_id = json_integer(json_get(message, "id"), 0);
        if (found->chat_id == 0 || found->message_id == 0) continue;
        message_preview_text(app, message, found->text, sizeof(found->text));
        if (find_chat(app, found->chat_id) == NULL) {
            (void)ensure_chat(app, found->chat_id);
            char request[96];
            snprintf(request, sizeof(request), "{\"@type\":\"getChat\",\"chat_id\":%lld}", (long long)found->chat_id);
            send_request(app, request);
        }
        ++app->found_count;
    }
}

void activate_chat_row(App *app, size_t row)
{
    ChatRow target;
    if (!chat_row_at(app, row, &target)) return;
    app->selected_chat = row;
    open_chat_by_id(app, target.chat_id);
    if (target.kind == CHAT_ROW_MESSAGE && target.found_index < app->found_count) {
        const int64_t message_id = app->found_messages[target.found_index].message_id;
        request_history_around(app, message_id, message_id);
    }
}
