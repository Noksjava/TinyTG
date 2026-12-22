#include "threads.h"
#include "notify.h"

#include "actions.h"
#include "input.h"
#include "json.h"
#include "layout.h"
#include "requests.h"
#include "state.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static GroupInfo *group_slot(App *app, int64_t id, bool basic);
static void read_member_status(GroupInfo *group, const JsonValue *status);
static int64_t message_topic(const JsonValue *message, ThreadKind kind);
static void handle_topics(App *app, const JsonValue *root);
static void read_topic(App *app, Topic *topic, const JsonValue *object);
static Topic *find_topic(App *app, int64_t id);
static ThreadDraft *find_thread_draft(App *app, int64_t chat_id, ThreadKind kind, int64_t thread_id);
static void clear_message_view(App *app);
static int extra_generation(const JsonValue *root, const char *prefix);
static void send_member_status(App *app, const char *status, const char *done);

static GroupInfo *group_slot(App *app, int64_t id, bool basic)
{
    if (id == 0) return NULL;
    for (size_t i = 0U; i < app->group_count; ++i)
        if (app->groups[i].id == id && app->groups[i].basic == basic) return &app->groups[i];
    if (app->group_count >= MAX_GROUPS) return NULL;
    GroupInfo *group = &app->groups[app->group_count++];
    memset(group, 0, sizeof(*group));
    group->id = id;
    group->basic = basic;
    return group;
}

static void read_member_status(GroupInfo *group, const JsonValue *status)
{
    const char *type = json_string(json_get(status, "@type"));
    group->can_restrict = false;
    group->can_delete = false;
    if (type == NULL) return;
    if (strcmp(type, "chatMemberStatusCreator") == 0) {
        group->can_restrict = true;
        group->can_delete = true;
    } else if (strcmp(type, "chatMemberStatusAdministrator") == 0) {
        const JsonValue *rights = json_get(status, "rights");
        group->can_restrict = json_true(json_get(rights, "can_restrict_members"));
        group->can_delete = json_true(json_get(rights, "can_delete_messages"));
    }
}

const GroupInfo *chat_group(const App *app, const Chat *chat)
{
    if (chat == NULL) return NULL;
    const bool basic = chat->basic_group_id != 0;
    const int64_t id = basic ? chat->basic_group_id : chat->supergroup_id;
    if (id == 0) return NULL;
    for (size_t i = 0U; i < app->group_count; ++i)
        if (app->groups[i].id == id && app->groups[i].basic == basic) return &app->groups[i];
    return NULL;
}

bool chat_is_forum(const App *app, const Chat *chat)
{
    const GroupInfo *group = chat_group(app, chat);
    return group != NULL && group->is_forum && chat != NULL && !chat->is_channel;
}

const char *thread_topic_json(const App *app, int64_t chat_id)
{
    static char topic[160];
    if (chat_id != app->active_chat_id || app->thread_kind == THREAD_NONE)
        snprintf(topic, sizeof(topic), "\"topic_id\":null");
    else if (app->thread_kind == THREAD_COMMENTS)
        snprintf(topic, sizeof(topic), "\"topic_id\":{\"@type\":\"messageTopicThread\",\"message_thread_id\":%lld}",
                 (long long)app->thread_id);
    else
        snprintf(topic, sizeof(topic), "\"topic_id\":{\"@type\":\"messageTopicForum\",\"forum_topic_id\":%lld}",
                 (long long)app->thread_id);
    return topic;
}

void format_history_request(const App *app, char *out, size_t capacity, int64_t from_message_id, int offset)
{
    const long long chat = (long long)app->active_chat_id;
    const long long extra = (long long)app->history_generation;
    if (app->thread_kind == THREAD_COMMENTS)
        snprintf(out, capacity,
                 "{\"@type\":\"getMessageThreadHistory\",\"chat_id\":%lld,\"message_id\":%lld,"
                 "\"from_message_id\":%lld,\"offset\":%d,\"limit\":40,\"@extra\":%lld}",
                 chat, (long long)app->thread_id, (long long)from_message_id, offset, extra);
    else if (app->thread_kind == THREAD_TOPIC)
        snprintf(out, capacity,
                 "{\"@type\":\"getForumTopicHistory\",\"chat_id\":%lld,\"forum_topic_id\":%lld,"
                 "\"from_message_id\":%lld,\"offset\":%d,\"limit\":40,\"@extra\":%lld}",
                 chat, (long long)app->thread_id, (long long)from_message_id, offset, extra);
    else
        snprintf(out, capacity,
                 "{\"@type\":\"getChatHistory\",\"chat_id\":%lld,\"from_message_id\":%lld,\"offset\":%d,"
                 "\"limit\":40,\"only_local\":false,\"@extra\":%lld}",
                 chat, (long long)from_message_id, offset, extra);
}

static int64_t message_topic(const JsonValue *message, ThreadKind kind)
{
    const JsonValue *topic = json_get(message, "topic_id");
    const char *type = json_string(json_get(topic, "@type"));
    if (type != NULL && kind == THREAD_TOPIC && strcmp(type, "messageTopicForum") == 0)
        return json_integer(json_get(topic, "forum_topic_id"), 0);
    if (type != NULL && kind == THREAD_COMMENTS && strcmp(type, "messageTopicThread") == 0)
        return json_integer(json_get(topic, "message_thread_id"), 0);
    return json_integer(json_get(message, "message_thread_id"), 0);
}

bool message_in_view(const App *app, const JsonValue *message)
{
    if (app->topics_open) return false;
    if (app->thread_kind == THREAD_NONE) return true;
    if (app->thread_kind == THREAD_COMMENTS && json_integer(json_get(message, "id"), 0) == app->thread_id) return true;
    const int64_t topic = message_topic(message, app->thread_kind);
    if (topic == 0) return app->thread_kind == THREAD_TOPIC && app->thread_general;
    return topic == app->thread_id;
}

void set_message_replies(App *app, Message *message, const JsonValue *interaction)
{
    const JsonValue *replies = json_get(interaction, "reply_info");
    const Chat *chat = find_chat(app, app->active_chat_id);
    message->has_comments = replies != NULL && chat != NULL && chat->is_channel && app->thread_kind == THREAD_NONE;
    message->reply_count = (int)json_integer(json_get(replies, "reply_count"), 0);
}

void open_comments(App *app, const Message *post)
{
    if (post == NULL || !post->has_comments || app->thread_kind != THREAD_NONE) return;
    const Chat *chat = find_chat(app, app->active_chat_id);
    ++app->thread_generation;
    app->thread_origin_chat_id = app->active_chat_id;
    app->thread_origin_message_id = post->id;
    copy_text(app->thread_title, sizeof(app->thread_title), chat != NULL ? chat->title : "");
    char request[192];
    snprintf(request, sizeof(request), "{\"@type\":\"getMessageThread\",\"chat_id\":%lld,\"message_id\":%lld,\"@extra\":\"thread:%d\"}",
             (long long)app->active_chat_id, (long long)post->id, app->thread_generation);
    send_request(app, request);
    copy_text(app->status, sizeof(app->status), "Opening comments\xE2\x80\xA6");
}

static void clear_message_view(App *app)
{
    app->message_count = 0U;
    set_message_scroll(app, 0U);
    app->oldest_message_id = 0;
    app->history_loading = false;
    app->history_failed = false;
    app->history_exhausted = false;
    app->focused_message_id = 0;
    app->jump_back_count = 0U;
    app->reader_message_id = 0;
    app->replying_to_id = 0;
    app->editing_message_id = 0;
    app->editing_caption = false;
    app->message_action_open = false;
    app->message_search_open = false;
    app->unread_after_id = 0;
    ++app->history_generation;
}

static ThreadDraft *find_thread_draft(App *app, int64_t chat_id, ThreadKind kind, int64_t thread_id)
{
    for (size_t i = 0U; i < app->thread_draft_count; ++i) {
        ThreadDraft *draft = &app->thread_drafts[i];
        if (draft->chat_id == chat_id && draft->kind == kind && draft->thread_id == thread_id) return draft;
    }
    return NULL;
}

void remember_thread_draft(App *app)
{
    if (app->thread_kind == THREAD_NONE || app->active_chat_id == 0) return;
    ThreadDraft *draft = find_thread_draft(app, app->active_chat_id, app->thread_kind, app->thread_id);
    if (app->input[0] == '\0') {
        if (draft == NULL) return;
        const size_t index = (size_t)(draft - app->thread_drafts);
        memmove(draft, draft + 1, (app->thread_draft_count - index - 1U) * sizeof(*draft));
        --app->thread_draft_count;
        return;
    }
    if (draft == NULL) {
        if (app->thread_draft_count == MAX_THREAD_DRAFTS) {
            memmove(app->thread_drafts, app->thread_drafts + 1, (MAX_THREAD_DRAFTS - 1U) * sizeof(app->thread_drafts[0]));
            --app->thread_draft_count;
        }
        draft = &app->thread_drafts[app->thread_draft_count++];
        draft->chat_id = app->active_chat_id;
        draft->kind = app->thread_kind;
        draft->thread_id = app->thread_id;
    }
    copy_text(draft->text, sizeof(draft->text), app->input);
}

void reset_thread(App *app)
{
    app->thread_kind = THREAD_NONE;
    app->thread_id = 0;
    app->thread_general = false;
    app->topics_open = false;
    app->topics_loading = false;
    ++app->topics_generation;
}

void enter_thread(App *app, int64_t chat_id, ThreadKind kind, int64_t thread_id, const char *title, bool general)
{
    remember_thread_draft(app);
    if (chat_id != app->active_chat_id) {
        open_chat_by_id(app, chat_id);
        if (app->active_chat_id != chat_id) {
            notify_error(app, "Couldn't open the discussion.");
            return;
        }
    } else if (app->thread_kind == THREAD_NONE) remember_active_draft(app, false);
    app->thread_kind = kind;
    app->thread_id = thread_id;
    app->thread_general = general;
    if (kind == THREAD_TOPIC) copy_text(app->thread_title, sizeof(app->thread_title), title);
    app->topics_open = false;
    app->topics_loading = false;
    clear_message_view(app);
    const ThreadDraft *draft = find_thread_draft(app, chat_id, kind, thread_id);
    copy_text(app->input, sizeof(app->input), draft != NULL ? draft->text : "");
    app->status[0] = '\0';
    request_chat_history(app, chat_id);
    set_keyboard_focus(app, FOCUS_MESSAGES, 0U);
}

bool leave_thread(App *app)
{
    if (app->thread_kind == THREAD_NONE) return false;
    remember_thread_draft(app);
    app->input[0] = '\0';
    if (app->thread_kind == THREAD_TOPIC) {
        app->thread_kind = THREAD_NONE;
        app->thread_id = 0;
        app->thread_general = false;
        clear_message_view(app);
        const Chat *chat = find_chat(app, app->active_chat_id);
        if (chat != NULL) copy_text(app->input, sizeof(app->input), chat->draft);
        app->topics_open = true;
        app->topics_reveal = true;
        set_keyboard_focus(app, FOCUS_MESSAGES, 0U);
        return true;
    }
    const int64_t origin_chat = app->thread_origin_chat_id;
    const int64_t origin_message = app->thread_origin_message_id;
    app->thread_kind = THREAD_NONE;
    app->thread_id = 0;
    open_chat_by_id(app, origin_chat);
    if (app->active_chat_id == origin_chat && origin_message != 0) jump_to_message(app, origin_message, false);
    return true;
}

void show_topics(App *app)
{
    app->topics_open = true;
    app->topics_chat_id = app->active_chat_id;
    app->topic_count = 0U;
    app->topic_selected = 0U;
    app->topic_scroll = 0.0f;
    app->topics_exhausted = false;
    app->topics_loading = false;
    request_topics(app, false);
}

void request_topics(App *app, bool more)
{
    if (!app->topics_open || app->topics_loading || (more && app->topics_exhausted)) return;
    if (!more) {
        app->topics_offset_date = 0;
        app->topics_offset_message_id = 0;
        app->topics_offset_topic_id = 0;
    }
    char request[320];
    snprintf(request, sizeof(request),
             "{\"@type\":\"getForumTopics\",\"chat_id\":%lld,\"query\":\"\",\"offset_date\":%lld,\"offset_message_id\":%lld,"
             "\"offset_forum_topic_id\":%lld,\"limit\":40,\"@extra\":\"topics:%d\"}",
             (long long)app->topics_chat_id, (long long)app->topics_offset_date, (long long)app->topics_offset_message_id,
             (long long)app->topics_offset_topic_id, ++app->topics_generation);
    app->topics_loading = true;
    send_request(app, request);
}

static Topic *find_topic(App *app, int64_t id)
{
    for (size_t i = 0U; i < app->topic_count; ++i) if (app->topics[i].id == id) return &app->topics[i];
    return NULL;
}

static void read_topic(App *app, Topic *topic, const JsonValue *object)
{
    const JsonValue *info = json_get(object, "info");
    if (info != NULL) {
        const char *name = json_string(json_get(info, "name"));
        if (name != NULL) copy_text(topic->name, sizeof(topic->name), name);
        topic->color = (uint32_t)json_integer(json_get(json_get(info, "icon"), "color"), (int64_t)topic->color);
        topic->general = json_true(json_get(info, "is_general"));
        topic->closed = json_true(json_get(info, "is_closed"));
    }
    if (json_get(object, "is_pinned") != NULL) topic->pinned = json_true(json_get(object, "is_pinned"));
    topic->unread = (int)json_integer(json_get(object, "unread_count"), topic->unread);
    const JsonValue *last = json_get(object, "last_message");
    if (last != NULL) {
        message_preview_text(app, last, topic->preview, sizeof(topic->preview));
        topic->last_date = json_integer(json_get(last, "date"), topic->last_date);
    }
}

static int64_t topic_id_of(const JsonValue *object)
{
    const JsonValue *info = json_get(object, "info");
    if (info == NULL) info = object;
    return json_integer(json_get(info, "forum_topic_id"), json_integer(json_get(info, "message_thread_id"), 0));
}

static void handle_topics(App *app, const JsonValue *root)
{
    const bool first_page = app->topics_offset_date == 0 && app->topics_offset_message_id == 0 && app->topics_offset_topic_id == 0;
    app->topics_loading = false;
    if (first_page) app->topic_count = 0U;
    const JsonValue *list = json_get(root, "topics");
    const size_t amount = json_count(list);
    for (size_t i = 0U; i < amount; ++i) {
        const JsonValue *object = json_at(list, i);
        const int64_t id = topic_id_of(object);
        if (id == 0) continue;
        Topic *topic = find_topic(app, id);
        if (topic == NULL) {
            if (app->topic_count >= MAX_TOPICS) break;
            topic = &app->topics[app->topic_count++];
            memset(topic, 0, sizeof(*topic));
            topic->id = id;
            topic->color = 0x6FB9F0U;
        }
        read_topic(app, topic, object);
    }
    app->topics_offset_date = json_integer(json_get(root, "next_offset_date"), 0);
    app->topics_offset_message_id = json_integer(json_get(root, "next_offset_message_id"), 0);
    app->topics_offset_topic_id = json_integer(json_get(root, "next_offset_forum_topic_id"), 0);
    app->topics_exhausted = amount == 0U || app->topic_count >= MAX_TOPICS ||
        (app->topics_offset_date == 0 && app->topics_offset_message_id == 0 && app->topics_offset_topic_id == 0);
    if (app->topic_selected >= app->topic_count) app->topic_selected = app->topic_count > 0U ? app->topic_count - 1U : 0U;
}

void open_topic_row(App *app, size_t row)
{
    if (row >= app->topic_count) return;
    app->topic_selected = row;
    Topic *topic = &app->topics[row];
    topic->unread = 0;
    enter_thread(app, app->topics_chat_id, THREAD_TOPIC, topic->id, topic->name, topic->general);
}

void topics_key(App *app, SDL_Keycode key)
{
    const size_t count = app->topic_count;
    if (key == SDLK_UP) {
        if (app->topic_selected > 0U) --app->topic_selected;
        else set_keyboard_focus(app, FOCUS_HEADER, 0U);
    } else if (key == SDLK_DOWN) {
        if (app->topic_selected + 1U < count) ++app->topic_selected;
        else set_keyboard_focus(app, FOCUS_COMPOSER, 2U);
    } else if (key == SDLK_PAGEUP) app->topic_selected = app->topic_selected > 8U ? app->topic_selected - 8U : 0U;
    else if (key == SDLK_PAGEDOWN && count > 0U) app->topic_selected = SDL_min(count - 1U, app->topic_selected + 8U);
    else if (key == SDLK_HOME) app->topic_selected = 0U;
    else if (key == SDLK_END && count > 0U) app->topic_selected = count - 1U;
    else if ((key == SDLK_RETURN || key == SDLK_KP_ENTER) && count > 0U) {
        open_topic_row(app, app->topic_selected);
        return;
    } else if ((key == SDLK_RETURN || key == SDLK_KP_ENTER) && !app->topics_loading) {
        request_topics(app, false);
        return;
    }
    app->topics_reveal = true;
    if (count > 0U && app->topic_selected + 6U >= count) request_topics(app, true);
}

void scroll_topics(App *app, float pixels)
{
    app->topic_scroll += pixels;
    if (app->topic_scroll < 0.0f) app->topic_scroll = 0.0f;
}

static int extra_generation(const JsonValue *root, const char *prefix)
{
    const char *extra = json_string(json_get(root, "@extra"));
    const size_t length = strlen(prefix);
    if (extra == NULL || strncmp(extra, prefix, length) != 0) return -1;
    return atoi(extra + length);
}

bool threads_handle_update(App *app, const JsonValue *root, const char *type)
{
    if (strcmp(type, "updateSupergroup") == 0) {
        const JsonValue *object = json_get(root, "supergroup");
        GroupInfo *group = group_slot(app, json_integer(json_get(object, "id"), 0), false);
        if (group != NULL) {
            group->is_forum = json_true(json_get(object, "is_forum"));
            read_member_status(group, json_get(object, "status"));
        }
        return false;
    }
    if (strcmp(type, "updateBasicGroup") == 0) {
        const JsonValue *object = json_get(root, "basic_group");
        GroupInfo *group = group_slot(app, json_integer(json_get(object, "id"), 0), true);
        if (group != NULL) read_member_status(group, json_get(object, "status"));
        return false;
    }
    if (strcmp(type, "updateForumTopicInfo") == 0 || strcmp(type, "updateForumTopic") == 0) {
        const JsonValue *info = json_get(root, "info");
        const int64_t chat_id = json_integer(json_get(info != NULL ? info : root, "chat_id"), 0);
        if (!app->topics_open && app->thread_kind != THREAD_TOPIC) return true;
        if (chat_id != app->topics_chat_id) return true;
        Topic *topic = find_topic(app, info != NULL ? topic_id_of(root) : json_integer(json_get(root, "forum_topic_id"), 0));
        if (topic != NULL) read_topic(app, topic, root);
        if (topic != NULL && info != NULL && app->thread_kind == THREAD_TOPIC && topic->id == app->thread_id)
            copy_text(app->thread_title, sizeof(app->thread_title), topic->name);
        return true;
    }
    int generation = extra_generation(root, "topics:");
    if (generation >= 0) {
        if (generation != app->topics_generation) return true;
        if (strcmp(type, "forumTopics") == 0) handle_topics(app, root);
        else {
            app->topics_loading = false;
            app->topics_exhausted = true;
            notify_error(app, "Couldn't load topics.");
        }
        return true;
    }
    generation = extra_generation(root, "thread:");
    if (generation >= 0) {
        if (generation != app->thread_generation) return true;
        if (strcmp(type, "messageThreadInfo") != 0) {
            const char *reason = json_string(json_get(root, "message"));
            char text[200];
            snprintf(text, sizeof(text), "Couldn't open comments%s%.160s", reason ? ": " : ".", reason ? reason : "");
            notify_error(app, text);
            return true;
        }
        const int64_t chat_id = json_integer(json_get(root, "chat_id"), 0);
        enter_thread(app, chat_id, THREAD_COMMENTS, json_integer(json_get(root, "message_thread_id"), 0), "", false);
        if (app->thread_kind != THREAD_COMMENTS) return true;
        const JsonValue *roots = json_get(root, "messages");
        for (size_t i = json_count(roots); i > 0U; --i) add_message(app, json_at(roots, i - 1U), false);
        resolve_reply_quotes(app);
        if (app->message_count > 0U) app->focused_message_id = app->messages[0].id;
        return true;
    }
    const char *extra = json_string(json_get(root, "@extra"));
    if (extra != NULL && strcmp(extra, "moderation") == 0) {
        if (strcmp(type, "error") == 0) {
            const char *reason = json_string(json_get(root, "message"));
            char text[200];
            snprintf(text, sizeof(text), "Moderation failed: %.170s", reason != NULL ? reason : "unknown error");
            notify_error(app, text);
        }
        return true;
    }
    return false;
}

bool can_moderate(const App *app, const Message *message)
{
    const Chat *chat = NULL;
    for (size_t i = 0U; i < app->chat_count; ++i) if (app->chats[i].id == app->active_chat_id) chat = &app->chats[i];
    if (chat == NULL || chat->is_channel || !chat->is_group || message == NULL || message->outgoing) return false;
    if (message->sender_user_id == 0 || message->sender_user_id == app->my_user_id) return false;
    const GroupInfo *group = chat_group(app, chat);
    return group != NULL && group->can_restrict;
}

void open_moderation_menu(App *app, const Message *message, float x, float y)
{
    if (!can_moderate(app, message)) return;
    app->chat_menu_open = true;
    app->chat_menu_mode = 1;
    app->chat_menu_chat_id = app->active_chat_id;
    app->chat_menu_selection = 0U;
    app->chat_menu_x = x;
    app->chat_menu_y = y;
    app->moderation_user_id = message->sender_user_id;
    copy_text(app->moderation_name, sizeof(app->moderation_name), message->sender[0] ? message->sender : "Member");
}

int moderation_action_at(const App *app, size_t row, const char **label)
{
    const Chat *chat = NULL;
    for (size_t i = 0U; i < app->chat_count; ++i) if (app->chats[i].id == app->chat_menu_chat_id) chat = &app->chats[i];
    const GroupInfo *group = chat_group(app, chat);
    *label = "";
    if (group == NULL) return -1;
    const bool super = !group->basic;
    size_t index = 0U;
#define MOD_ITEM(condition, action, text) \
    do { if (condition) { if (index == row) { *label = (text); return (action); } ++index; } } while (0)
    MOD_ITEM(super, MOD_MUTE_HOUR, "MUTE FOR 1 HOUR");
    MOD_ITEM(super, MOD_UNRESTRICT, "LIFT RESTRICTIONS");
    MOD_ITEM(super, MOD_UNBAN, "UNBAN");
    MOD_ITEM(true, MOD_REMOVE, "REMOVE FROM GROUP");
    MOD_ITEM(super, MOD_BAN, "BAN");
    MOD_ITEM(super && group->can_delete, MOD_DELETE_ALL, "DELETE THEIR MESSAGES");
#undef MOD_ITEM
    return -1;
}

static void send_member_status(App *app, const char *status, const char *done)
{
    char request[512];
    snprintf(request, sizeof(request),
             "{\"@type\":\"setChatMemberStatus\",\"chat_id\":%lld,\"member_id\":{\"@type\":\"messageSenderUser\",\"user_id\":%lld},"
             "\"status\":%s,\"@extra\":\"moderation\"}",
             (long long)app->chat_menu_chat_id, (long long)app->moderation_user_id, status);
    send_request(app, request);
    snprintf(app->status, sizeof(app->status), "%s %s.", done, app->moderation_name);
}

void execute_moderation(App *app, int action)
{
    app->chat_menu_open = false;
    app->chat_menu_mode = 0;
    char status[256];
    if (action == MOD_MUTE_HOUR) {
        snprintf(status, sizeof(status),
                 "{\"@type\":\"chatMemberStatusRestricted\",\"is_member\":true,\"restricted_until_date\":%lld,"
                 "\"permissions\":{\"@type\":\"chatPermissions\"}}", (long long)(app_now(app) + 3600));
        send_member_status(app, status, "Muted for an hour:");
    } else if (action == MOD_UNRESTRICT) {
        send_member_status(app, "{\"@type\":\"chatMemberStatusMember\",\"member_until_date\":0}", "Lifted restrictions for");
    } else if (action == MOD_UNBAN) {
        send_member_status(app, "{\"@type\":\"chatMemberStatusLeft\"}", "Unbanned");
    } else if (action == MOD_REMOVE || action == MOD_BAN || action == MOD_DELETE_ALL) {
        app->confirm_moderation = action;
        app->confirm_sign_out = false;
        app->leave_confirmation = true;
        app->leave_confirm_selected = false;
        app->leave_chat_id = app->chat_menu_chat_id;
    }
}

void confirm_moderation(App *app)
{
    const int action = app->confirm_moderation;
    app->confirm_moderation = 0;
    app->leave_confirmation = false;
    if (action == MOD_REMOVE) send_member_status(app, "{\"@type\":\"chatMemberStatusLeft\"}", "Removed");
    else if (action == MOD_BAN) send_member_status(app, "{\"@type\":\"chatMemberStatusBanned\",\"banned_until_date\":0}", "Banned");
    else if (action == MOD_DELETE_ALL) {
        char request[256];
        snprintf(request, sizeof(request),
                 "{\"@type\":\"deleteChatMessagesBySender\",\"chat_id\":%lld,\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":%lld},"
                 "\"@extra\":\"moderation\"}", (long long)app->chat_menu_chat_id, (long long)app->moderation_user_id);
        send_request(app, request);
        snprintf(app->status, sizeof(app->status), "Deleting messages from %s\xE2\x80\xA6", app->moderation_name);
    }
}

const char *moderation_question(const App *app)
{
    if (app->confirm_moderation == MOD_BAN) return "Ban this member from the group?";
    if (app->confirm_moderation == MOD_DELETE_ALL) return "Delete all their messages here?";
    return "Remove this member from the group?";
}

const char *moderation_confirm_label(const App *app)
{
    if (app->confirm_moderation == MOD_BAN) return "BAN";
    if (app->confirm_moderation == MOD_DELETE_ALL) return "DELETE";
    return "REMOVE";
}
