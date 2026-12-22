#include "actions.h"
#include "notify.h"
#include "forward.h"
#include "motion.h"
#include "compose.h"
#include "playback.h"
#include "layout.h"
#include "profile.h"
#include "media.h"
#include "input.h"
#include "requests.h"
#include "state.h"
#include "threads.h"
static void open_photo_viewer(App *app, const Message *message);

static void toggle_quick_reaction(App *app, Message *message);
static size_t message_actions(const App *app, const Message *message, int *actions, const char **labels);

void open_chat_by_id(App *app, int64_t chat_id)
{
    size_t chat_index = 0U;
    while (chat_index < app->chat_count && app->chats[chat_index].id != chat_id) ++chat_index;
    if (chat_index >= app->chat_count) return;
    if (chat_id != app->active_chat_id) {
        stop_typing(app, true);
        if (app->picker_open) close_picker(app);
    }
    app->keyboard_focus = FOCUS_MESSAGES;
    app->focus_index = 0U;
    app->composer_editing = false;
    if (app->active_chat_id == chat_id) return;
    remember_active_draft(app, true);
    remember_reading_position(app);
    reset_thread(app);
    if (app->active_chat_id != 0) {
        char close_request[128];
        snprintf(close_request, sizeof(close_request), "{\"@type\":\"closeChat\",\"chat_id\":%lld}",
                 (long long)app->active_chat_id);
        send_request(app, close_request);
    }
    app->reader_message_id = 0;
    app->focused_message_id = 0;
    app->jump_back_count = 0U;
    app->active_chat_id = app->chats[chat_index].id;
    app->status[0] = '\0';
    app->message_count = 0U;
    set_message_scroll(app, 0U);
    app->oldest_message_id = 0;
    app->history_loading = false;
    app->history_exhausted = false;
    app->message_search_open = false;
    app->message_search_focused = false;
    app->message_search_loading = false;
    ++app->search_generation;
    app->message_query[0] = '\0';
    app->search_result_count = 0U;
    app->search_result_offset = 0U;
    app->replying_to_id = 0;
    app->editing_message_id = 0;
    app->editing_caption = false;
    app->message_action_open = false;
    close_photo_viewer(app);
    app->reply_sender[0] = '\0';
    app->reply_text[0] = '\0';
    copy_text(app->input, sizeof(app->input), app->chats[chat_index].draft);
    char request[128];
    snprintf(request, sizeof(request), "{\"@type\":\"openChat\",\"chat_id\":%lld}",
             (long long)app->active_chat_id);
    send_request(app, request);
    const Chat *opened = &app->chats[chat_index];
    if (chat_is_forum(app, opened)) {
        show_topics(app);
        return;
    }
    const int64_t saved = stored_reading_position(app, opened->id);
    app->unread_after_id = opened->unread_count > 0 ? opened->last_read_inbox_message_id : 0;
    if (app->unread_after_id != 0) request_history_around(app, app->unread_after_id, 0);
    else if (saved != 0 && saved != opened->last_message_id) request_history_around(app, saved, saved);
    else request_chat_history(app, app->active_chat_id);
}

void send_text_message(App *app)
{
    if (app->active_chat_id == 0 || app->input[0] == '\0') return;
    const bool was_editing = app->editing_message_id != 0;
    const size_t capacity = strlen(app->input) * 6U + 512U;
    char *request = malloc(capacity);
    if (request == NULL) return;
    char *quoted = malloc(strlen(app->input) * 6U + 3U);
    if (quoted == NULL) { free(request); return; }
    size_t j = 0U;
    quoted[j++] = '"';
    for (size_t i = 0U; app->input[i] != '\0'; ++i) {
        const unsigned char c = (unsigned char)app->input[i];
        if (c == '"' || c == '\\') { quoted[j++] = '\\'; quoted[j++] = (char)c; }
        else if (c == '\n') { quoted[j++] = '\\'; quoted[j++] = 'n'; }
        else if (c == '\r') { quoted[j++] = '\\'; quoted[j++] = 'r'; }
        else if (c < 0x20U) continue;
        else quoted[j++] = (char)c;
    }
    quoted[j++] = '"';
    quoted[j] = '\0';
    if (app->replying_to_id != 0) {
        snprintf(request, capacity,
            "{\"@type\":\"sendMessage\",\"chat_id\":%lld,%s,"
            "\"reply_to\":{\"@type\":\"inputMessageReplyToMessage\",\"message_id\":%lld,\"quote\":null,\"checklist_task_id\":0},"
            "\"options\":null,\"reply_markup\":null,\"input_message_content\":{"
            "\"@type\":\"inputMessageText\",\"text\":{\"@type\":\"formattedText\",\"text\":%s,\"entities\":[]}}}",
            (long long)app->active_chat_id, thread_topic_json(app, app->active_chat_id), (long long)app->replying_to_id, quoted);
    } else if (app->editing_message_id != 0) {
        if (app->editing_caption) {
            snprintf(request, capacity,
                "{\"@type\":\"editMessageCaption\",\"chat_id\":%lld,\"message_id\":%lld,"
                "\"reply_markup\":null,\"caption\":{\"@type\":\"formattedText\",\"text\":%s,\"entities\":[]},"
                "\"show_caption_above_media\":false}",
                (long long)app->active_chat_id, (long long)app->editing_message_id, quoted);
        } else {
            snprintf(request, capacity,
                "{\"@type\":\"editMessageText\",\"chat_id\":%lld,\"message_id\":%lld,"
                "\"input_message_content\":{\"@type\":\"inputMessageText\","
                "\"text\":{\"@type\":\"formattedText\",\"text\":%s,\"entities\":[]}}}",
                (long long)app->active_chat_id, (long long)app->editing_message_id, quoted);
        }
    } else {
        snprintf(request, capacity,
            "{\"@type\":\"sendMessage\",\"chat_id\":%lld,%s,\"input_message_content\":{"
            "\"@type\":\"inputMessageText\",\"text\":{\"@type\":\"formattedText\",\"text\":%s,\"entities\":[]}}}",
            (long long)app->active_chat_id, thread_topic_json(app, app->active_chat_id), quoted);
    }
    send_request(app, request);
    stop_typing(app, false);
    copy_text(app->motion_sent, sizeof(app->motion_sent), app->input);
    motion_add(app, MOTION_SEND, 0, 0U);
    app->input[0] = '\0';
    app->replying_to_id = 0;
    app->editing_message_id = 0;
    app->editing_caption = false;
    app->reply_sender[0] = '\0';
    app->reply_text[0] = '\0';
    if (was_editing) {
        Chat *chat = find_chat(app, app->active_chat_id);
        copy_text(app->input, sizeof(app->input), chat != NULL ? chat->draft : "");
    } else remember_active_draft(app, true);
    free(quoted);
    free(request);
}

static void toggle_quick_reaction(App *app, Message *message)
{
    bool chosen = false;
    for (size_t i = 0U; i < message->reaction_count; ++i) {
        if (strcmp(message->reaction_emoji[i], "👍") == 0 && message->reaction_chosen[i]) chosen = true;
    }
    char request[256];
    if (chosen) {
        snprintf(request, sizeof(request),
                 "{\"@type\":\"removeMessageReaction\",\"chat_id\":%lld,\"message_id\":%lld,\"reaction_type\":{\"@type\":\"reactionTypeEmoji\",\"emoji\":\"👍\"}}",
                 (long long)app->active_chat_id, (long long)message->id);
    } else {
        snprintf(request, sizeof(request),
                 "{\"@type\":\"addMessageReaction\",\"chat_id\":%lld,\"message_id\":%lld,\"reaction_type\":{\"@type\":\"reactionTypeEmoji\",\"emoji\":\"👍\"},\"is_big\":false,\"update_recent_reactions\":true}",
                 (long long)app->active_chat_id, (long long)message->id);
    }
    send_request(app, request);
}

static size_t message_actions(const App *app, const Message *message, int *actions, const char **labels)
{
    size_t count = 0U;
#define ADD_ACTION(condition, action, label) \
    do { if (condition) { actions[count] = (action); labels[count] = (label); ++count; } } while (0)
    if (message->link_menu) {
        for (size_t i = 0U; i < message->link_count && count < 16U; ++i) {
            actions[count] = ACTION_LINK_BASE + (int)i;
            labels[count] = message->links[i].url;
            ++count;
        }
        return count;
    }
    ADD_ACTION(message->link_count == 1U, ACTION_OPEN_LINK, "OPEN LINK");
    ADD_ACTION(message->link_count > 1U, ACTION_OPEN_LINK, "LINKS\xE2\x80\xA6");
    ADD_ACTION(message->has_comments && app->thread_kind == THREAD_NONE, ACTION_COMMENTS,
               message->reply_count > 0 ? "COMMENTS" : "LEAVE A COMMENT");
    ADD_ACTION(message->reply_to_id != 0, ACTION_GOTO_REPLY, "GO TO QUOTED");
    ADD_ACTION(message->can_reply, ACTION_REPLY, "REPLY");
    ADD_ACTION(message->forward_message_id != 0, ACTION_GOTO_ORIGIN, "OPEN ORIGINAL");
    ADD_ACTION(message->can_forward, ACTION_FORWARD, "FORWARD\xE2\x80\xA6");
    ADD_ACTION(message->can_forward, ACTION_SELECT, "SELECT");
    ADD_ACTION(message->text[0] != '\0', ACTION_COPY, "COPY TEXT");
    ADD_ACTION(true, ACTION_REACT, "REACT \xF0\x9F\x91\x8D");
    bool spoiler = false;
    for (size_t i = 0U; i < message->span_count; ++i) if (message->spans[i].style & STYLE_SPOILER) spoiler = true;
    ADD_ACTION(spoiler && !message->spoiler_revealed, ACTION_SPOILER, "SHOW SPOILER");
    ADD_ACTION(true, ACTION_DETAILS, "DETAILS");
    ADD_ACTION(message->text[0] != '\0', ACTION_READ, "READ FULL TEXT");
    ADD_ACTION(message->full_file_id > 0 || message->file_id > 0, ACTION_MEDIA,
               message->photo_message ? "VIEW PHOTO" : "OPEN MEDIA");
    ADD_ACTION(message->send_failed && message->retryable, ACTION_RETRY, "RETRY SEND");
    ADD_ACTION(message->can_edit, ACTION_EDIT, "EDIT");
    ADD_ACTION(message->can_pin, ACTION_PIN, message->is_pinned ? "UNPIN" : "PIN");
    ADD_ACTION(can_moderate(app, message), ACTION_MODERATE, "MODERATE\xE2\x80\xA6");
    ADD_ACTION(message->can_delete, ACTION_DELETE, "DELETE");
#undef ADD_ACTION
    return count;
}

size_t message_action_count(const App *app, const Message *message)
{
    int actions[24];
    const char *labels[24];
    return message_actions(app, message, actions, labels);
}

int message_action_at(const App *app, const Message *message, size_t row, const char **label)
{
    int actions[24];
    const char *labels[24];
    const size_t count = message_actions(app, message, actions, labels);
    if (row >= count) { *label = ""; return 0; }
    *label = labels[row];
    return actions[row];
}

void jump_to_message(App *app, int64_t message_id, bool remember)
{
    if (app->active_chat_id == 0 || message_id == 0) return;
    if (remember && app->message_count > 0U) {
        const int64_t current = app->messages[focused_message_index(app)].id;
        if (app->jump_back_count == sizeof(app->jump_back) / sizeof(app->jump_back[0])) {
            memmove(app->jump_back, app->jump_back + 1, (app->jump_back_count - 1U) * sizeof(app->jump_back[0]));
            --app->jump_back_count;
        }
        app->jump_back[app->jump_back_count++] = current;
    }
    app->message_action_open = false;
    app->keyboard_focus = FOCUS_MESSAGES;
    for (size_t i = 0U; i < app->message_count; ++i) {
        if (app->messages[i].id != message_id) continue;
        app->focused_message_id = message_id;
        reveal_message_near_top(app, i);
        return;
    }
    request_history_around(app, message_id, message_id);
}

bool jump_back(App *app)
{
    if (app->jump_back_count == 0U) return false;
    const int64_t target = app->jump_back[--app->jump_back_count];
    jump_to_message(app, target, false);
    return true;
}

static bool telegram_link(const char *url)
{
    const char *hosts[] = {"tg://", "t.me/", "telegram.me/", "telegram.dog/", "https://t.me/", "http://t.me/",
                           "https://telegram.me/", "https://telegram.dog/"};
    for (size_t i = 0U; i < sizeof(hosts) / sizeof(hosts[0]); ++i)
        if (SDL_strncasecmp(url, hosts[i], strlen(hosts[i])) == 0) return true;
    return false;
}

void open_external_link(App *app, const char *url)
{
    char target[220];
    if (strstr(url, "://") == NULL && strncmp(url, "mailto:", 7U) != 0) snprintf(target, sizeof(target), "https://%s", url);
    else copy_text(target, sizeof(target), url);
    if (SDL_OpenURL(target)) snprintf(app->status, sizeof(app->status), "Opened %s", target);
    else notify_error(app, "There's no web browser to open this link.");
}

void open_link(App *app, const char *url)
{
    if (url == NULL || url[0] == '\0') return;
    char request[512];
    if (url[0] == '@') {
        char *quoted = quote_json_text(url + 1);
        if (quoted == NULL) return;
        snprintf(request, sizeof(request), "{\"@type\":\"searchPublicChat\",\"username\":%s,\"@extra\":\"open_link_chat\"}", quoted);
        free(quoted);
        send_request(app, request);
        snprintf(app->status, sizeof(app->status), "Opening %s\xE2\x80\xA6", url);
        return;
    }
    if (strncmp(url, "tg://user?id=", 13U) == 0) {
        snprintf(request, sizeof(request), "{\"@type\":\"createPrivateChat\",\"user_id\":%lld,\"force\":false,\"@extra\":\"open_link_chat\"}",
                 strtoll(url + 13, NULL, 10));
        send_request(app, request);
        return;
    }
    if (!telegram_link(url)) {
        open_external_link(app, url);
        return;
    }
    char tagged[220];
    snprintf(tagged, sizeof(tagged), "link:%s", url);
    char *quoted = quote_json_text(url);
    char *extra = quote_json_text(tagged);
    if (quoted != NULL && extra != NULL) {
        snprintf(request, sizeof(request), "{\"@type\":\"getInternalLinkType\",\"link\":%s,\"@extra\":%s}", quoted, extra);
        send_request(app, request);
    }
    free(quoted);
    free(extra);
}

void handle_link_response(App *app, const JsonValue *root, const char *type)
{
    char request[512];
    const char *extra = json_string(json_get(root, "@extra"));
    if (strcmp(type, "messageLinkInfo") == 0) {
        const int64_t chat_id = json_integer(json_get(root, "chat_id"), 0);
        const int64_t message_id = json_integer(json_get(json_get(root, "message"), "id"), 0);
        if (chat_id == 0) {
            notify_error(app, "That message isn't available.");
            return;
        }
        (void)open_message_in_chat(app, chat_id, message_id);
        return;
    }
    if (strcmp(type, "chatInviteLinkInfo") == 0) {
        const int64_t chat_id = json_integer(json_get(root, "chat_id"), 0);
        const char *link = extra != NULL && strncmp(extra, "invite:", 7U) == 0 ? extra + 7 : "";
        if (chat_id != 0 && json_get(root, "accessible_for") == NULL) {
            snprintf(request, sizeof(request), "{\"@type\":\"getChat\",\"chat_id\":%lld,\"@extra\":\"open_link_chat\"}", (long long)chat_id);
            send_request(app, request);
            return;
        }
        copy_text(app->pending_invite, sizeof(app->pending_invite), link);
        snprintf(app->status, sizeof(app->status), "Join %s? Open the link again to join.", json_string(json_get(root, "title")));
        return;
    }
    const char *link = extra != NULL && strncmp(extra, "link:", 5U) == 0 ? extra + 5 : "";
    char *quoted = NULL;
    if (strcmp(type, "internalLinkTypePublicChat") == 0) {
        quoted = quote_json_text(json_string(json_get(root, "chat_username")));
        if (quoted != NULL) snprintf(request, sizeof(request), "{\"@type\":\"searchPublicChat\",\"username\":%s,\"@extra\":\"open_link_chat\"}", quoted);
    } else if (strcmp(type, "internalLinkTypeStickerSet") == 0) {
        open_sticker_set_link(app, json_string(json_get(root, "sticker_set_name")));
        return;
    } else if (strcmp(type, "internalLinkTypeMessage") == 0) {
        quoted = quote_json_text(json_string(json_get(root, "url")));
        if (quoted != NULL) snprintf(request, sizeof(request), "{\"@type\":\"getMessageLinkInfo\",\"url\":%s}", quoted);
    } else if (strcmp(type, "internalLinkTypeChatInvite") == 0) {
        const char *invite = json_string(json_get(root, "invite_link"));
        quoted = quote_json_text(invite);
        if (quoted != NULL && strcmp(app->pending_invite, invite != NULL ? invite : "") == 0) {
            snprintf(request, sizeof(request), "{\"@type\":\"joinChatByInviteLink\",\"invite_link\":%s,\"@extra\":\"open_link_chat\"}", quoted);
            app->pending_invite[0] = '\0';
        } else if (quoted != NULL) {
            char tagged[220];
            snprintf(tagged, sizeof(tagged), "invite:%s", invite != NULL ? invite : "");
            char *extra_text = quote_json_text(tagged);
            if (extra_text == NULL) { free(quoted); return; }
            snprintf(request, sizeof(request), "{\"@type\":\"checkChatInviteLink\",\"invite_link\":%s,\"@extra\":%s}", quoted, extra_text);
            free(extra_text);
        }
    } else {
        if (link[0] != '\0' && strncmp(link, "tg://", 5U) != 0) open_external_link(app, link);
        else notify_error(app, "TinyTG can't open this kind of Telegram link yet.");
        return;
    }
    if (quoted == NULL) return;
    free(quoted);
    send_request(app, request);
}

void open_message_menu(App *app, int64_t message_id, float x, float y)
{
    app->action_message_id = message_id;
    app->focused_message_id = message_id;
    Message *menu_message = find_message(app, app->active_chat_id, message_id);
    if (menu_message != NULL) menu_message->link_menu = false;
    app->message_action_open = true;
    app->details_message_id = 0;
    app->menu_selection = 0U;
    app->action_menu_x = x;
    app->action_menu_y = y;
    request_message_properties(app, message_id);
}

bool message_properties_response(App *app, const JsonValue *root, const char *type)
{
    const char *extra = json_string(json_get(root, "@extra"));
    if (extra == NULL || strncmp(extra, "props:", 6U) != 0) return false;
    char *end = NULL;
    const int64_t chat_id = strtoll(extra + 6, &end, 10);
    const int64_t message_id = end != NULL && *end == ':' ? strtoll(end + 1, NULL, 10) : 0;
    Message *message = chat_id == app->active_chat_id ? find_message(app, chat_id, message_id) : NULL;
    if (message == NULL || strcmp(type, "messageProperties") != 0) return true;
    const bool open = app->message_action_open && app->action_message_id == message_id && app->menu_selection > 0U;
    const char *label = "";
    const int chosen = open ? message_action_at(app, message, app->menu_selection, &label) : 0;
    message->can_reply = json_true(json_get(root, "can_be_replied"));
    message->can_forward = json_true(json_get(root, "can_be_forwarded"));
    message->can_edit = json_true(json_get(root, "can_be_edited"));
    message->can_pin = json_true(json_get(root, "can_be_pinned"));
    message->can_delete_all = json_true(json_get(root, "can_be_deleted_for_all_users"));
    message->can_delete = message->can_delete_all || json_true(json_get(root, "can_be_deleted_only_for_self"));
    const size_t rows = open ? message_action_count(app, message) : 0U;
    for (size_t row = 0U; row < rows; ++row)
        if (message_action_at(app, message, row, &label) == chosen) app->menu_selection = row;
    return true;
}

bool open_message_in_chat(App *app, int64_t chat_id, int64_t message_id)
{
    if (chat_id == 0) return false;
    if (chat_id == app->active_chat_id) {
        if (message_id != 0) jump_to_message(app, message_id, true);
        return true;
    }
    app->link_message_id = message_id;
    char request[160];
    snprintf(request, sizeof(request), "{\"@type\":\"getChat\",\"chat_id\":%lld,\"@extra\":\"open_link_chat\"}", (long long)chat_id);
    send_request(app, request);
    return true;
}

void open_reply_target(App *app, const Message *message)
{
    if (message == NULL || message->reply_to_id == 0) return;
    if (message->reply_chat_id != 0) (void)open_message_in_chat(app, message->reply_chat_id, message->reply_to_id);
    else jump_to_message(app, message->reply_to_id, true);
}

void execute_message_action(App *app, int action)
{
    Message *message = find_message(app, app->active_chat_id, app->action_message_id);
    if (message == NULL) {
        app->message_action_open = false;
        return;
    }
    if (action == ACTION_COPY && message->text[0]) {
        (void)SDL_SetClipboardText(message->text);
        copy_text(app->status, sizeof(app->status), "Message text copied.");
    } else if (action >= ACTION_LINK_BASE && (size_t)(action - ACTION_LINK_BASE) < message->link_count) {
        message->link_menu = false;
        open_link(app, message->links[action - ACTION_LINK_BASE].url);
    } else if (action == ACTION_OPEN_LINK && message->link_count == 1U) {
        open_link(app, message->links[0].url);
    } else if (action == ACTION_OPEN_LINK && message->link_count > 1U) {
        message->link_menu = true;
        app->menu_selection = 0U;
        return;
    } else if (action == ACTION_COMMENTS) {
        open_comments(app, message);
    } else if (action == ACTION_MODERATE) {
        open_moderation_menu(app, message, app->action_menu_x, app->action_menu_y);
    } else if (action == ACTION_SPOILER) {
        message->spoiler_revealed = true;
    } else if (action == ACTION_GOTO_REPLY && message->reply_to_id != 0) {
        open_reply_target(app, message);
    } else if (action == ACTION_DETAILS) {
        app->details_message_id = message->id;
        request_read_receipt(app, message);
    } else if (action == ACTION_READ && message->text[0]) {
        app->reader_message_id = message->id;
        app->reader_scroll = 0.0f;
    } else if (action == ACTION_MEDIA) {
        activate_message_media(app, message);
    } else if (action == ACTION_REACT) {
        toggle_quick_reaction(app, message);
    } else if (action == ACTION_RETRY && message->retryable) {
        resend_message(app, app->active_chat_id, message->id);
    } else if (action == ACTION_REPLY && message->can_reply) {
        app->replying_to_id = message->id;
        copy_text(app->reply_sender, sizeof(app->reply_sender), message->sender);
        copy_text(app->reply_text, sizeof(app->reply_text),
                  message->text[0] != '\0' ? message->text : "Media message");
        start_composer_edit(app);
    } else if (action == ACTION_FORWARD && message->can_forward) {
        if (selecting(app) && selection_has(app, message->id)) forward_open_selection(app);
        else forward_open_message(app, message);
    } else if (action == ACTION_SELECT) {
        selection_start(app, message);
        set_keyboard_focus(app, FOCUS_MESSAGES, 0U);
    } else if (action == ACTION_GOTO_ORIGIN) {
        (void)open_message_in_chat(app, message->forward_chat_id, message->forward_message_id);
    } else if (action == ACTION_EDIT && message->can_edit) {
        remember_active_draft(app, true);
        app->editing_message_id = message->id;
        app->editing_caption = message->media_caption;
        app->replying_to_id = 0;
        copy_text(app->input, sizeof(app->input), message->text);
        start_composer_edit(app);
    } else if (action == ACTION_PIN && message->can_pin) {
        char request[224];
        if (message->is_pinned) {
            snprintf(request, sizeof(request),
                "{\"@type\":\"unpinChatMessage\",\"chat_id\":%lld,\"message_id\":%lld}",
                (long long)app->active_chat_id, (long long)message->id);
        } else {
            snprintf(request, sizeof(request),
                "{\"@type\":\"pinChatMessage\",\"chat_id\":%lld,\"message_id\":%lld,\"disable_notification\":true,\"only_for_self\":false}",
                (long long)app->active_chat_id, (long long)message->id);
        }
        send_request(app, request);
    } else if (action == ACTION_DELETE && message->can_delete) {
        app->delete_confirmation = true;
        app->delete_confirm_selected = false;
    }
    app->message_action_open = false;
}

void resend_message(App *app, int64_t chat_id, int64_t message_id)
{
    char request[192];
    snprintf(request, sizeof(request),
        "{\"@type\":\"resendMessages\",\"chat_id\":%lld,\"message_ids\":[%lld],\"quote\":null,\"paid_message_star_count\":0}",
        (long long)chat_id, (long long)message_id);
    send_request(app, request);
    Message *message = find_message(app, chat_id, message_id);
    if (message == NULL) return;
    message->send_failed = false;
    message->send_pending = true;
    message->retryable = false;
}

void execute_selected_message_action(App *app)
{
    Message *message = find_message(app, app->active_chat_id, app->action_message_id);
    if (message == NULL) {
        app->message_action_open = false;
        return;
    }
    const char *label = "";
    const int action = message_action_at(app, message, app->menu_selection, &label);
    (void)label;
    execute_message_action(app, action);
}

void confirm_delete_message(App *app)
{
    Message *message = find_message(app, app->active_chat_id, app->action_message_id);
    if (message != NULL && message->can_delete) {
        char request[192];
        snprintf(request, sizeof(request),
            "{\"@type\":\"deleteMessages\",\"chat_id\":%lld,\"message_ids\":[%lld],\"revoke\":%s}",
            (long long)app->active_chat_id, (long long)message->id,
            message->can_delete_all ? "true" : "false");
        send_request(app, request);
    }
    app->delete_confirmation = false;
}

void close_photo_viewer(App *app)
{
    app->photo_viewer_open = false;
    app->viewer_file_id = 0;
    app->viewer_preview_id = 0;
}

void viewer_zoom_by(App *app, float factor, float anchor_x, float anchor_y)
{
    const float before = app->viewer_zoom > 0.0f ? app->viewer_zoom : 1.0f;
    const float after = SDL_clamp(before * factor, 1.0f, 8.0f);
    const float ratio = after / before;
    const float offset_x = anchor_x - (app->viewer_area.x + app->viewer_area.w * 0.5f);
    const float offset_y = anchor_y - (app->viewer_area.y + app->viewer_area.h * 0.5f);
    app->viewer_pan_x = offset_x - (offset_x - app->viewer_pan_x) * ratio;
    app->viewer_pan_y = offset_y - (offset_y - app->viewer_pan_y) * ratio;
    app->viewer_zoom = after;
    if (after <= 1.0f) app->viewer_pan_x = app->viewer_pan_y = 0.0f;
}

void viewer_zoom_center(App *app, float factor)
{
    viewer_zoom_by(app, factor, app->viewer_area.x + app->viewer_area.w * 0.5f,
                   app->viewer_area.y + app->viewer_area.h * 0.5f);
}

void viewer_reset(App *app)
{
    app->viewer_zoom = 1.0f;
    app->viewer_pan_x = 0.0f;
    app->viewer_pan_y = 0.0f;
    app->viewer_rotation = 0;
}

static void open_photo_viewer(App *app, const Message *message)
{
    app->viewer_file_id = message->full_file_id > 0 ? message->full_file_id : message->file_id;
    app->viewer_preview_id = message->file_id;
    app->viewer_message_id = message->id;
    copy_text(app->viewer_title, sizeof(app->viewer_title), message->media_name);
    viewer_reset(app);
    app->photo_viewer_open = true;
    app->message_action_open = false;
    media_request(app, app->viewer_file_id, MEDIA_PRIORITY_USER, true);
}

bool viewer_album_position(App *app, size_t *position, size_t *count)
{
    for (size_t i = 0U; i < app->message_count; ++i) {
        if (app->messages[i].id != app->viewer_message_id || app->messages[i].album_id == 0) continue;
        const size_t lead = album_lead(app, i);
        const size_t first = album_first(app, lead);
        *position = i - first;
        *count = lead - first + 1U;
        return *count > 1U;
    }
    return false;
}

void viewer_step(App *app, int direction)
{
    size_t position = 0U;
    size_t count = 0U;
    if (!viewer_album_position(app, &position, &count)) return;
    if ((direction < 0 && position == 0U) || (direction > 0 && position + 1U >= count)) return;
    for (size_t i = 0U; i < app->message_count; ++i) {
        if (app->messages[i].id != app->viewer_message_id) continue;
        Message *target = &app->messages[direction < 0 ? i - 1U : i + 1U];
        if (target->media_kind == MEDIA_PHOTO) open_photo_viewer(app, target);
        else activate_message_media(app, target);
        return;
    }
}

void activate_message_media(App *app, Message *message)
{
    if (message->file_id > 0 && media_state(app, message->file_id) == DOWNLOAD_FAILED) {
        media_retry(app, message->file_id);
        copy_text(app->status, sizeof(app->status), "Retrying download...");
        if (!message->photo_message) return;
    }
    if (message->photo_message) {
        open_photo_viewer(app, message);
        return;
    }
    if (message->media_kind == MEDIA_VOICE || message->media_kind == MEDIA_AUDIO) {
        toggle_message_audio(app, message);
        return;
    }
    if (message->media_kind == MEDIA_VIDEO || message->media_kind == MEDIA_VIDEO_NOTE || message->media_kind == MEDIA_ANIMATION) {
        open_video_player(app, message);
        return;
    }
    if (message->media_kind == MEDIA_STICKER) {
        if (message->sticker_set_id != 0) open_sticker_set_id(app, message->sticker_set_id);
        return;
    }
    const int file = message->full_file_id > 0 ? message->full_file_id : message->file_id;
    const char *path = media_path(app, file);
    if (path != NULL) {
        open_media_path(path);
        return;
    }
    if (media_state(app, file) == DOWNLOAD_FAILED) media_retry(app, file);
    else media_request(app, file, MEDIA_PRIORITY_USER, true);
    copy_text(app->status, sizeof(app->status), "Downloading media...");
}

void set_reaction(App *app, Message *message, const char *emoji, bool add)
{
    char *quoted = quote_json_text(emoji);
    if (quoted == NULL) return;
    char request[512];
    if (add)
        snprintf(request, sizeof(request),
                 "{\"@type\":\"addMessageReaction\",\"chat_id\":%lld,\"message_id\":%lld,\"reaction_type\":{\"@type\":\"reactionTypeEmoji\",\"emoji\":%s},\"is_big\":false,\"update_recent_reactions\":true}",
                 (long long)app->active_chat_id, (long long)message->id, quoted);
    else
        snprintf(request, sizeof(request),
                 "{\"@type\":\"removeMessageReaction\",\"chat_id\":%lld,\"message_id\":%lld,\"reaction_type\":{\"@type\":\"reactionTypeEmoji\",\"emoji\":%s}}",
                 (long long)app->active_chat_id, (long long)message->id, quoted);
    free(quoted);
    send_request(app, request);
}
