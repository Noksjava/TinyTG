#include "profile.h"
#include "actions.h"
#include "chat_actions.h"
#include "media.h"
#include "requests.h"
#include "state.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void profile_request(App *app, const char *request_type, const char *id_field, int64_t id, const char *suffix);
static void request_media_counts(App *app);
static void describe_status(const JsonValue *status, char *out, size_t capacity);
static void first_username(const JsonValue *object, char *out, size_t capacity);
static void format_members(Profile *profile);
static Chat *profile_chat(App *app);
static void erase_last_character(char *text);

static void profile_request(App *app, const char *request_type, const char *id_field, int64_t id, const char *suffix)
{
    char request[256];
    snprintf(request, sizeof(request), "{\"@type\":\"%s\",\"%s\":%lld,\"@extra\":\"profile:%d%s\"}",
             request_type, id_field, (long long)id, app->profile.generation, suffix);
    send_request(app, request);
}

static void request_media_counts(App *app)
{
    static const char *filters[PROFILE_MEDIA_KINDS] = {
        "searchMessagesFilterPhotoAndVideo", "searchMessagesFilterDocument", "searchMessagesFilterUrl",
        "searchMessagesFilterVoiceNote"
    };
    for (int i = 0; i < PROFILE_MEDIA_KINDS; ++i) {
        char request[320];
        snprintf(request, sizeof(request),
                 "{\"@type\":\"getChatMessageCount\",\"chat_id\":%lld,\"filter\":{\"@type\":\"%s\"},"
                 "\"return_local\":false,\"@extra\":\"profile:%d:count%d\"}",
                 (long long)app->profile.chat_id, filters[i], app->profile.generation, i);
        send_request(app, request);
        app->profile.media_counts[i] = -1;
    }
}

static Chat *profile_chat(App *app)
{
    return app->profile.chat_id != 0 ? find_chat(app, app->profile.chat_id) : NULL;
}

static void begin_profile(App *app)
{
    const int generation = app->profile.generation + 1;
    memset(&app->profile, 0, sizeof(app->profile));
    app->profile.generation = generation;
    for (int i = 0; i < PROFILE_MEDIA_KINDS; ++i) app->profile.media_counts[i] = -2;
    app->profile_open = true;
    app->profile_selection = 0U;
    app->profile_editing = false;
    app->chat_menu_open = false;
    app->misc_open = false;
}

void open_chat_profile(App *app, int64_t chat_id)
{
    Chat *chat = find_chat(app, chat_id);
    if (chat == NULL) return;
    begin_profile(app);
    Profile *profile = &app->profile;
    profile->chat_id = chat_id;
    copy_text(profile->title, sizeof(profile->title), chat->title);
    profile->is_self = app->my_user_id != 0 && chat->private_user_id == app->my_user_id;
    if (chat->private_user_id != 0) {
        profile->user_id = chat->private_user_id;
        profile_request(app, "getUser", "user_id", profile->user_id, "");
        profile_request(app, "getUserFullInfo", "user_id", profile->user_id, "");
    } else if (chat->supergroup_id != 0) {
        profile->is_channel = chat->is_channel;
        profile_request(app, "getSupergroup", "supergroup_id", chat->supergroup_id, "");
        profile_request(app, "getSupergroupFullInfo", "supergroup_id", chat->supergroup_id, "");
    } else if (chat->basic_group_id != 0) {
        profile_request(app, "getBasicGroup", "basic_group_id", chat->basic_group_id, "");
        profile_request(app, "getBasicGroupFullInfo", "basic_group_id", chat->basic_group_id, "");
    }
    request_media_counts(app);
}

void open_my_profile(App *app)
{
    if (app->my_user_id == 0) return;
    begin_profile(app);
    Profile *profile = &app->profile;
    profile->user_id = app->my_user_id;
    profile->is_self = true;
    const User *me = find_user(app, app->my_user_id);
    copy_text(profile->title, sizeof(profile->title), me != NULL ? me->name : "");
    profile_request(app, "getUser", "user_id", profile->user_id, "");
    profile_request(app, "getUserFullInfo", "user_id", profile->user_id, "");
}

void close_profile(App *app)
{
    app->profile_open = false;
    app->profile_editing = false;
    ++app->profile.generation;
}

static void describe_status(const JsonValue *status, char *out, size_t capacity)
{
    const char *type = json_string(json_get(status, "@type"));
    out[0] = '\0';
    if (type == NULL) return;
    if (strcmp(type, "userStatusOnline") == 0) copy_text(out, capacity, "online");
    else if (strcmp(type, "userStatusRecently") == 0) copy_text(out, capacity, "last seen recently");
    else if (strcmp(type, "userStatusLastWeek") == 0) copy_text(out, capacity, "last seen within a week");
    else if (strcmp(type, "userStatusLastMonth") == 0) copy_text(out, capacity, "last seen within a month");
    else if (strcmp(type, "userStatusOffline") == 0) {
        const time_t seen = (time_t)json_integer(json_get(status, "was_online"), 0);
        const struct tm *local = seen > 0 ? localtime(&seen) : NULL;
        char when[48] = "";
        if (local != NULL) (void)strftime(when, sizeof(when), "%d %b, %H:%M", local);
        snprintf(out, capacity, "last seen %s", when);
    } else copy_text(out, capacity, "last seen a long time ago");
}

static void first_username(const JsonValue *object, char *out, size_t capacity)
{
    const char *name = json_string(json_at(json_get(json_get(object, "usernames"), "active_usernames"), 0U));
    if (name == NULL) name = json_string(json_get(object, "username"));
    if (name != NULL && name[0] != '\0') snprintf(out, capacity, "@%s", name);
}

static void format_members(Profile *profile)
{
    if (profile->member_count <= 0) return;
    snprintf(profile->status, sizeof(profile->status), "%d %s", profile->member_count,
             profile->is_channel ? (profile->member_count == 1 ? "subscriber" : "subscribers")
                                 : (profile->member_count == 1 ? "member" : "members"));
}

bool profile_handle_response(App *app, const JsonValue *root, const char *type)
{
    const char *extra = json_string(json_get(root, "@extra"));
    if (extra == NULL || strncmp(extra, "profile:", 8U) != 0) return false;
    char *rest = NULL;
    const long generation = strtol(extra + 8, &rest, 10);
    if (!app->profile_open || generation != app->profile.generation) return true;
    Profile *profile = &app->profile;
    if (strcmp(type, "error") == 0) return true;
    if (rest != NULL && strncmp(rest, ":count", 6U) == 0) {
        const int index = atoi(rest + 6);
        if (index >= 0 && index < PROFILE_MEDIA_KINDS)
            profile->media_counts[index] = (int)json_integer(json_get(root, "count"), 0);
        return true;
    }
    if (strcmp(type, "user") == 0) {
        User *user = upsert_user(app, root);
        if (user != NULL) copy_text(profile->title, sizeof(profile->title), user->name);
        first_username(root, profile->username, sizeof(profile->username));
        const char *phone = json_string(json_get(root, "phone_number"));
        if (phone != NULL && phone[0] != '\0') snprintf(profile->phone, sizeof(profile->phone), "+%s", phone);
        const char *user_type = json_string(json_get(json_get(root, "type"), "@type"));
        profile->is_bot = user_type != NULL && strcmp(user_type, "userTypeBot") == 0;
        if (profile->is_bot) copy_text(profile->status, sizeof(profile->status), "bot");
        else describe_status(json_get(root, "status"), profile->status, sizeof(profile->status));
        copy_text(profile->first_name, sizeof(profile->first_name), json_string(json_get(root, "first_name")));
        copy_text(profile->last_name, sizeof(profile->last_name), json_string(json_get(root, "last_name")));
    } else if (strcmp(type, "userFullInfo") == 0) {
        const char *bio = json_string(json_get(json_get(root, "bio"), "text"));
        copy_text(profile->about, sizeof(profile->about), bio);
        const JsonValue *block = json_get(root, "block_list");
        profile->blocked = block != NULL && block->type == JSON_OBJECT;
    } else if (strcmp(type, "supergroup") == 0) {
        first_username(root, profile->username, sizeof(profile->username));
        profile->is_channel = json_true(json_get(root, "is_channel"));
        const int count = (int)json_integer(json_get(root, "member_count"), 0);
        if (count > 0) profile->member_count = count;
        format_members(profile);
    } else if (strcmp(type, "supergroupFullInfo") == 0 || strcmp(type, "basicGroupFullInfo") == 0) {
        copy_text(profile->about, sizeof(profile->about), json_string(json_get(root, "description")));
        int count = (int)json_integer(json_get(root, "member_count"), 0);
        if (count == 0) count = (int)json_count(json_get(root, "members"));
        if (count > 0) profile->member_count = count;
        format_members(profile);
    } else if (strcmp(type, "basicGroup") == 0) {
        const int count = (int)json_integer(json_get(root, "member_count"), 0);
        if (count > 0) profile->member_count = count;
        format_members(profile);
    }
    return true;
}

int profile_action_at(App *app, size_t index, const char **label)
{
    const Profile *profile = &app->profile;
    Chat *chat = profile_chat(app);
    size_t row = 0U;
#define PROFILE_ITEM(condition, action, text) \
    do { if (condition) { if (row == index) { *label = (text); return (action); } ++row; } } while (0)
    PROFILE_ITEM(profile->is_self, PROFILE_ACTION_EDIT_NAME, "EDIT NAME");
    PROFILE_ITEM(profile->is_self, PROFILE_ACTION_EDIT_BIO, "EDIT BIO");
    PROFILE_ITEM(profile->is_self, PROFILE_ACTION_SIGN_OUT, "SIGN OUT");
    PROFILE_ITEM(!profile->is_self && chat != NULL && chat->id != app->active_chat_id, PROFILE_ACTION_OPEN, "OPEN CHAT");
    PROFILE_ITEM(!profile->is_self && chat != NULL, PROFILE_ACTION_MUTE, chat != NULL && chat_muted(app, chat) ? "UNMUTE" : "MUTE");
    PROFILE_ITEM(!profile->is_self && profile->user_id != 0, PROFILE_ACTION_BLOCK, profile->blocked ? "UNBLOCK" : "BLOCK");
    PROFILE_ITEM(!profile->is_self && chat != NULL && profile->user_id == 0, PROFILE_ACTION_LEAVE, "LEAVE");
    PROFILE_ITEM(true, PROFILE_ACTION_CLOSE, "CLOSE");
#undef PROFILE_ITEM
    *label = "";
    return -1;
}

size_t profile_action_count(App *app)
{
    size_t count = 0U;
    const char *label = NULL;
    while (profile_action_at(app, count, &label) >= 0) ++count;
    return count;
}

void profile_activate(App *app, size_t index)
{
    const char *label = NULL;
    const int action = profile_action_at(app, index, &label);
    Profile *profile = &app->profile;
    char request[256];
    if (action == PROFILE_ACTION_CLOSE) close_profile(app);
    else if (action == PROFILE_ACTION_OPEN) {
        const int64_t chat_id = profile->chat_id;
        close_profile(app);
        open_chat_by_id(app, chat_id);
    } else if (action == PROFILE_ACTION_MUTE) {
        Chat *chat = profile_chat(app);
        if (chat != NULL) set_chat_muted(app, chat->id, !chat_muted(app, chat));
    } else if (action == PROFILE_ACTION_BLOCK) {
        snprintf(request, sizeof(request),
                 "{\"@type\":\"setMessageSenderBlockList\",\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":%lld},"
                 "\"block_list\":%s}",
                 (long long)profile->user_id, profile->blocked ? "null" : "{\"@type\":\"blockListMain\"}");
        send_request(app, request);
        profile->blocked = !profile->blocked;
        copy_text(app->status, sizeof(app->status), profile->blocked ? "User blocked." : "User unblocked.");
    } else if (action == PROFILE_ACTION_LEAVE) {
        app->leave_confirmation = true;
        app->leave_confirm_selected = false;
        app->confirm_sign_out = false;
        app->leave_chat_id = profile->chat_id;
        close_profile(app);
    } else if (action == PROFILE_ACTION_SIGN_OUT) {
        app->leave_confirmation = true;
        app->leave_confirm_selected = false;
        app->confirm_sign_out = true;
        app->confirm_moderation = 0;
        app->leave_chat_id = 0;
        close_profile(app);
    } else if (action == PROFILE_ACTION_EDIT_NAME || action == PROFILE_ACTION_EDIT_BIO) {
        app->profile_editing = true;
        app->profile_edit_bio = action == PROFILE_ACTION_EDIT_BIO;
        if (app->profile_edit_bio) copy_text(app->profile_edit, sizeof(app->profile_edit), profile->about);
        else if (profile->last_name[0] != '\0')
            snprintf(app->profile_edit, sizeof(app->profile_edit), "%s %s", profile->first_name, profile->last_name);
        else copy_text(app->profile_edit, sizeof(app->profile_edit), profile->first_name[0] ? profile->first_name : profile->title);
    }
}

static void erase_last_character(char *text)
{
    size_t length = strlen(text);
    while (length > 0U) {
        --length;
        const unsigned char byte = (unsigned char)text[length];
        text[length] = '\0';
        if ((byte & 0xC0U) != 0x80U) break;
    }
}

void profile_edit_text(App *app, const char *text)
{
    const size_t used = strlen(app->profile_edit);
    const size_t incoming = strlen(text);
    const size_t limit = app->profile_edit_bio ? 70U : 128U;
    if (used + incoming < sizeof(app->profile_edit) && used + incoming <= limit)
        memcpy(app->profile_edit + used, text, incoming + 1U);
}

void profile_edit_key(App *app, SDL_Keycode key)
{
    if (key == SDLK_ESCAPE) { app->profile_editing = false; return; }
    if (key == SDLK_BACKSPACE) { erase_last_character(app->profile_edit); return; }
    if (key != SDLK_RETURN && key != SDLK_KP_ENTER) return;
    Profile *profile = &app->profile;
    char *quoted = NULL;
    if (app->profile_edit_bio) {
        quoted = quote_json_text(app->profile_edit);
        if (quoted == NULL) return;
        const size_t capacity = strlen(quoted) + 64U;
        char *request = malloc(capacity);
        if (request != NULL) {
            snprintf(request, capacity, "{\"@type\":\"setBio\",\"bio\":%s}", quoted);
            send_request(app, request);
            free(request);
        }
        copy_text(profile->about, sizeof(profile->about), app->profile_edit);
    } else {
        char first[128];
        copy_text(first, sizeof(first), app->profile_edit);
        char *space = strchr(first, ' ');
        const char *last = "";
        if (space != NULL) { *space = '\0'; last = space + 1; }
        if (first[0] == '\0') return;
        quoted = quote_json_text(first);
        char *quoted_last = quote_json_text(last);
        if (quoted != NULL && quoted_last != NULL) {
            const size_t capacity = strlen(quoted) + strlen(quoted_last) + 96U;
            char *request = malloc(capacity);
            if (request != NULL) {
                snprintf(request, capacity, "{\"@type\":\"setName\",\"first_name\":%s,\"last_name\":%s}", quoted, quoted_last);
                send_request(app, request);
                free(request);
            }
            copy_text(profile->first_name, sizeof(profile->first_name), first);
            copy_text(profile->last_name, sizeof(profile->last_name), last);
            copy_text(profile->title, sizeof(profile->title), app->profile_edit);
        }
        free(quoted_last);
    }
    free(quoted);
    app->profile_editing = false;
    copy_text(app->status, sizeof(app->status), "Profile updated.");
}

void request_sign_out(App *app)
{
    app->confirm_sign_out = false;
    app->signing_out = true;
    send_request(app, "{\"@type\":\"logOut\"}");
    copy_text(app->status, sizeof(app->status), "Signing out\xE2\x80\xA6");
}

void reset_account_state(App *app)
{
    app->chat_count = 0U;
    app->message_count = 0U;
    app->user_count = 0U;
    app->draft_count = 0U;
    app->reading_position_count = 0U;
    app->folder_count = 0U;
    app->active_folder_id = 0;
    app->active_chat_id = 0;
    app->group_count = 0U;
    app->thread_draft_count = 0U;
    app->thread_kind = THREAD_NONE;
    app->topics_open = false;
    app->my_user_id = 0;
    app->authenticated = false;
    app->show_archive = false;
    app->selected_chat = 0U;
    app->chat_scroll = 0.0f;
    app->search[0] = '\0';
    app->input[0] = '\0';
    app->chat_search_open = false;
    app->public_count = app->found_count = 0U;
    app->toast_count = 0U;
    app->profile_open = false;
    app->chat_menu_open = false;
    app->leave_confirmation = false;
    app->chat_list_loading = app->archive_loading = false;
    app->chat_list_exhausted = app->archive_exhausted = false;
    ++app->history_generation;
    if (app->draft_path[0] != '\0') (void)remove(app->draft_path);
    if (app->positions_path[0] != '\0') (void)remove(app->positions_path);
    app->drafts_dirty = app->positions_dirty = false;
}

void request_read_receipt(App *app, const Message *message)
{
    app->details_receipt[0] = '\0';
    if (!message->outgoing || message->send_pending || message->send_failed) return;
    const Chat *chat = find_chat(app, app->active_chat_id);
    if (chat == NULL || (app->my_user_id != 0 && chat->private_user_id == app->my_user_id) || chat->is_channel) return;
    copy_text(app->details_receipt, sizeof(app->details_receipt), "\xE2\x80\xA6");
    char request[192];
    snprintf(request, sizeof(request), "{\"@type\":\"%s\",\"chat_id\":%lld,\"message_id\":%lld,\"@extra\":\"receipt:%lld\"}",
             chat->private_user_id != 0 ? "getMessageReadDate" : "getMessageViewers",
             (long long)chat->id, (long long)message->id, (long long)message->id);
    send_request(app, request);
}

bool read_receipt_response(App *app, const JsonValue *root, const char *type)
{
    const char *extra = json_string(json_get(root, "@extra"));
    if (extra == NULL || strncmp(extra, "receipt:", 8U) != 0) return false;
    if (strtoll(extra + 8, NULL, 10) != app->details_message_id) return true;
    if (strcmp(type, "messageReadDateRead") == 0) {
        const time_t when = (time_t)json_integer(json_get(root, "read_date"), 0);
        const struct tm *local = when > 0 ? localtime(&when) : NULL;
        char stamp[48] = "";
        if (local != NULL) (void)strftime(stamp, sizeof(stamp), "%a %d %b, %H:%M", local);
        snprintf(app->details_receipt, sizeof(app->details_receipt), "read %s", stamp);
    } else if (strcmp(type, "messageReadDateUnread") == 0) copy_text(app->details_receipt, sizeof(app->details_receipt), "not read yet");
    else if (strcmp(type, "messageReadDateTooOld") == 0) copy_text(app->details_receipt, sizeof(app->details_receipt), "too old to tell");
    else if (strncmp(type, "messageReadDate", 15U) == 0) copy_text(app->details_receipt, sizeof(app->details_receipt), "hidden by privacy");
    else if (strcmp(type, "messageViewers") == 0) {
        const size_t count = json_count(json_get(root, "viewers"));
        snprintf(app->details_receipt, sizeof(app->details_receipt), count == 1U ? "seen by 1 member" : "seen by %zu members", count);
    } else copy_text(app->details_receipt, sizeof(app->details_receipt), "unavailable");
    return true;
}
