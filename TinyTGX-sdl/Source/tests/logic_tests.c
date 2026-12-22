#include "actions.h"
#include "chat_actions.h"
#include "compose.h"
#include "audio.h"
#include "clip.h"
#include "performance.h"
#include "playback.h"
#include "threads.h"
#include "notify.h"
#include "profile.h"
#include "layout.h"
#include "json.h"
#include "media.h"
#include "requests.h"
#include "state.h"
#include "storage.h"
#include "view_settings.h"
#include "updates.h"
#include "input.h"
#include "viewer.h"
#include "forward.h"
#include "motion.h"

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <zlib.h>

static int failures = 0;
static int checks = 0;

#define CHECK(condition) check_result((condition), #condition, __FILE__, __LINE__)

static void check_result(bool passed, const char *text, const char *file, int line)
{
    ++checks;
    if (passed) return;
    ++failures;
    fprintf(stderr, "FAIL %s:%d: %s\n", file, line, text);
}

static App *new_app(void)
{
    App *app = calloc(1U, sizeof(*app));
    if (app == NULL) {
        fprintf(stderr, "out of memory\n");
        exit(2);
    }
    media_init(app);
    return app;
}

static void free_app(App *app)
{
    media_shutdown(app);
    if (app->renderer != NULL) SDL_DestroyRenderer(app->renderer);
    free(app);
}

static void feed(App *app, const char *json)
{
    JsonValue *root = json_parse(json);
    if (root == NULL) {
        fprintf(stderr, "bad fixture JSON: %.80s\n", json);
        ++failures;
        return;
    }
    handle_update(app, root);
    json_destroy(root);
}

static void add_chat(App *app, int64_t id, const char *title, const char *type, long long order)
{
    char json[1024];
    snprintf(json, sizeof(json),
             "{\"@type\":\"updateNewChat\",\"chat\":{\"id\":%lld,\"title\":\"%s\",\"type\":%s,\"unread_count\":0,"
             "\"positions\":[{\"@type\":\"chatPosition\",\"list\":{\"@type\":\"chatListMain\"},\"order\":\"%lld\","
             "\"is_pinned\":false}],\"chat_lists\":[{\"@type\":\"chatListMain\"}]}}",
             (long long)id, title, type, order);
    feed(app, json);
}

static int64_t row_chat(App *app, size_t row)
{
    const size_t index = filtered_chat_index(app, row);
    return index < app->chat_count ? app->chats[index].id : 0;
}

static const char *private_type = "{\"@type\":\"chatTypePrivate\",\"user_id\":7}";

static void test_chat_order(void)
{
    App *app = new_app();
    add_chat(app, 1, "first", private_type, 100);
    add_chat(app, 2, "second", private_type, 300);
    add_chat(app, 3, "third", private_type, 200);
    CHECK(filtered_chat_count(app) == 3U);
    CHECK(row_chat(app, 0) == 2 && row_chat(app, 1) == 3 && row_chat(app, 2) == 1);
    feed(app, "{\"@type\":\"updateChatPosition\",\"chat_id\":1,\"position\":{\"@type\":\"chatPosition\","
              "\"list\":{\"@type\":\"chatListMain\"},\"order\":\"500\",\"is_pinned\":false}}");
    CHECK(row_chat(app, 0) == 1);
    feed(app, "{\"@type\":\"updateChatPosition\",\"chat_id\":3,\"position\":{\"@type\":\"chatPosition\","
              "\"list\":{\"@type\":\"chatListMain\"},\"order\":\"0\",\"is_pinned\":false}}");
    CHECK(filtered_chat_count(app) == 2U);
    CHECK(row_chat(app, 0) == 1 && row_chat(app, 1) == 2);
    add_chat(app, 2, "second renamed", private_type, 300);
    CHECK(app->chat_count == 3U);
    free_app(app);
}

static void test_saved_messages(void)
{
    App *app = new_app();
    add_chat(app, 42, "me myself", "{\"@type\":\"chatTypePrivate\",\"user_id\":4242}", 900);
    add_chat(app, 43, "friend", private_type, 800);
    feed(app, "{\"@type\":\"user\",\"@extra\":\"get_my_profile\",\"id\":4242,\"first_name\":\"me\"}");
    const Chat *saved = find_chat(app, 42);
    CHECK(saved != NULL && strcmp(saved->title, "Saved Messages") == 0);
    CHECK(filtered_chat_count(app) == 1U);
    CHECK(row_chat(app, 0) == 43);
    add_chat(app, 42, "me myself", "{\"@type\":\"chatTypePrivate\",\"user_id\":4242}", 900);
    saved = find_chat(app, 42);
    CHECK(saved != NULL && strcmp(saved->title, "Saved Messages") == 0);
    free_app(app);
}

static void history_page(App *app, int64_t generation, int64_t first_id, int count)
{
    char json[16384];
    size_t used = (size_t)snprintf(json, sizeof(json), "{\"@type\":\"messages\",\"@extra\":%lld,\"messages\":[",
                                   (long long)generation);
    for (int i = 0; i < count; ++i) {
        used += (size_t)snprintf(json + used, sizeof(json) - used,
            "%s{\"@type\":\"message\",\"id\":%lld,\"chat_id\":1,\"date\":%d,\"is_outgoing\":false,"
            "\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":7},"
            "\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"m%d\"}}}",
            i ? "," : "", (long long)(first_id - i), 1000 - i, i);
    }
    snprintf(json + used, sizeof(json) - used, "]}");
    feed(app, json);
}

static void test_stale_history(void)
{
    App *app = new_app();
    add_chat(app, 1, "chat", private_type, 100);
    add_chat(app, 2, "other", private_type, 90);
    open_chat_by_id(app, 1);
    const int64_t first_generation = app->history_generation;
    open_chat_by_id(app, 2);
    open_chat_by_id(app, 1);
    CHECK(app->history_generation != first_generation);
    history_page(app, first_generation, 50, 3);
    CHECK(app->message_count == 0U);
    history_page(app, app->history_generation, 50, 3);
    CHECK(app->message_count == 3U);
    history_page(app, app->history_generation, 50, 3);
    CHECK(app->message_count == 3U);
    CHECK(app->message_count == 3U && app->messages[0].id < app->messages[2].id);
    free_app(app);
}

static void test_unread_anchor(void)
{
    App *app = new_app();
    feed(app, "{\"@type\":\"updateNewChat\",\"chat\":{\"id\":1,\"title\":\"busy\",\"type\":{\"@type\":"
              "\"chatTypePrivate\",\"user_id\":7},\"unread_count\":50,\"last_read_inbox_message_id\":50,"
              "\"positions\":[{\"@type\":\"chatPosition\",\"list\":{\"@type\":\"chatListMain\"},\"order\":\"10\","
              "\"is_pinned\":false}],\"chat_lists\":[{\"@type\":\"chatListMain\"}],"
              "\"last_message\":{\"id\":100,\"date\":5,\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"x\"}}}}}");
    open_chat_by_id(app, 1);
    CHECK(app->unread_after_id == 50);
    CHECK(app->history_jump_pending && !app->history_at_newest);
    history_page(app, app->history_generation, 60, 40);
    CHECK(app->message_count == 40U);
    CHECK(app->focused_message_id == 51);
    CHECK(!app->history_at_newest);
    feed(app, "{\"@type\":\"updateNewMessage\",\"message\":{\"@type\":\"message\",\"id\":101,\"chat_id\":1,"
              "\"date\":9,\"is_outgoing\":false,\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":7},"
              "\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"late\"}}}}");
    CHECK(app->message_count == 40U);
    const size_t scroll_before = app->message_scroll;
    request_newer_history(app);
    CHECK(app->history_newer && app->history_loading);
    history_page(app, app->history_generation, 100, 40);
    CHECK(app->message_count == 80U);
    CHECK(app->message_scroll == scroll_before + 40U);
    CHECK(app->history_at_newest);
    CHECK(app->focused_message_id == 51);
    remember_reading_position(app);
    CHECK(stored_reading_position(app, 1) == 51);
    app->focused_message_id = app->messages[app->message_count - 1U].id;
    app->message_scroll = 0U;
    remember_reading_position(app);
    CHECK(stored_reading_position(app, 1) == 0);
    free_app(app);
}

static void test_reading_position_restore(void)
{
    App *app = new_app();
    feed(app, "{\"@type\":\"updateNewChat\",\"chat\":{\"id\":1,\"title\":\"read\",\"type\":{\"@type\":"
              "\"chatTypePrivate\",\"user_id\":7},\"unread_count\":0,\"last_read_inbox_message_id\":100,"
              "\"positions\":[{\"@type\":\"chatPosition\",\"list\":{\"@type\":\"chatListMain\"},\"order\":\"10\","
              "\"is_pinned\":false}],\"chat_lists\":[{\"@type\":\"chatListMain\"}],"
              "\"last_message\":{\"id\":100,\"date\":5,\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"x\"}}}}}");
    store_reading_position(app, 1, 30);
    open_chat_by_id(app, 1);
    CHECK(app->unread_after_id == 0 && app->history_jump_pending);
    history_page(app, app->history_generation, 50, 40);
    CHECK(app->focused_message_id == 30);
    CHECK(!app->history_at_newest);
    store_reading_position(app, 1, 0);
    CHECK(stored_reading_position(app, 1) == 0);
    for (int i = 0; i < MAX_READING_POSITIONS + 5; ++i) store_reading_position(app, 1000 + i, 7);
    CHECK(app->reading_position_count == MAX_READING_POSITIONS);
    CHECK(stored_reading_position(app, 1000) == 0 && stored_reading_position(app, 1000 + MAX_READING_POSITIONS + 4) == 7);
    free_app(app);
}

static void test_reply_jump_and_back(void)
{
    App *app = new_app();
    add_chat(app, 1, "chat", private_type, 100);
    open_chat_by_id(app, 1);
    history_page(app, app->history_generation, 50, 30);
    app->focused_message_id = 50;
    jump_to_message(app, 30, true);
    CHECK(app->focused_message_id == 30 && app->jump_back_count == 1U);
    jump_to_message(app, 5, true);
    CHECK(app->jump_back_count == 2U && app->jump_back[1] == 30);
    CHECK(app->history_jump_pending && app->message_count == 0U);
    history_page(app, app->history_generation, 25, 25);
    CHECK(app->focused_message_id == 5);
    CHECK(jump_back(app));
    CHECK(app->history_jump_pending && app->jump_back_count == 1U);
    history_page(app, app->history_generation, 45, 30);
    CHECK(app->focused_message_id == 30);
    CHECK(jump_back(app) && app->history_jump_pending);
    history_page(app, app->history_generation, 60, 40);
    CHECK(app->focused_message_id == 50);
    CHECK(!jump_back(app));
    free_app(app);
}

static void test_history_watchdog(void)
{
    App *app = new_app();
    add_chat(app, 1, "chat", private_type, 100);
    open_chat_by_id(app, 1);
    const Uint64 start = app->history_request_tick;
    CHECK(app->history_loading && app->history_request[0] != '\0');
    history_watchdog(app, start + 1000U);
    CHECK(app->history_loading && app->history_attempts == 0U);
    history_watchdog(app, start + 9000U);
    CHECK(app->history_loading && app->history_attempts == 1U);
    history_watchdog(app, start + 18000U);
    CHECK(!app->history_loading && app->history_failed);
    retry_history(app);
    CHECK(app->history_loading && !app->history_failed);
    history_page(app, app->history_generation, 50, 5);
    CHECK(app->message_count == 5U && !app->history_failed);
    char json[256];
    snprintf(json, sizeof(json), "{\"@type\":\"error\",\"code\":500,\"message\":\"x\",\"@extra\":%lld}",
             (long long)app->history_generation);
    request_older_history(app);
    snprintf(json, sizeof(json), "{\"@type\":\"error\",\"code\":500,\"message\":\"x\",\"@extra\":%lld}",
             (long long)app->history_generation);
    feed(app, json);
    CHECK(app->history_failed && app->history_older && !app->history_loading);
    free_app(app);
}

static void test_service_and_forward(void)
{
    App *app = new_app();
    add_chat(app, 1, "group", "{\"@type\":\"chatTypeBasicGroup\",\"basic_group_id\":3}", 100);
    feed(app, "{\"@type\":\"updateUser\",\"user\":{\"@type\":\"user\",\"id\":7,\"first_name\":\"Ana\",\"last_name\":\"\"}}");
    feed(app, "{\"@type\":\"updateUser\",\"user\":{\"@type\":\"user\",\"id\":8,\"first_name\":\"Bo\",\"last_name\":\"\"}}");
    open_chat_by_id(app, 1);
    feed(app, "{\"@type\":\"messages\",\"@extra\":0,\"messages\":[]}");
    char json[1024];
    snprintf(json, sizeof(json), "{\"@type\":\"messages\",\"@extra\":%lld,\"messages\":["
        "{\"@type\":\"message\",\"id\":3,\"chat_id\":1,\"date\":3,\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":8},"
        "\"forward_info\":{\"origin\":{\"@type\":\"messageOriginUser\",\"sender_user_id\":7},\"source\":{\"chat_id\":44,\"message_id\":55}},"
        "\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"fwd\"}}},"
        "{\"@type\":\"message\",\"id\":2,\"chat_id\":1,\"date\":2,\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":7},"
        "\"content\":{\"@type\":\"messageChatAddMembers\",\"member_user_ids\":[8]}},"
        "{\"@type\":\"message\",\"id\":1,\"chat_id\":1,\"date\":1,\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":7},"
        "\"content\":{\"@type\":\"messagePoll\",\"poll\":{\"question\":{\"text\":\"lunch?\"}}}}]}",
        (long long)app->history_generation);
    feed(app, json);
    snprintf(json, sizeof(json), "{\"@type\":\"messages\",\"@extra\":%lld,\"messages\":["
        "{\"@type\":\"message\",\"id\":5,\"chat_id\":1,\"date\":5,\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":7},"
        "\"content\":{\"@type\":\"messagePhoto\",\"photo\":{\"sizes\":[]},\"caption\":{\"text\":\"look\"}}}]}",
        (long long)app->history_generation);
    feed(app, json);
    const Message *photo = find_message(app, 1, 5);
    CHECK(photo != NULL && strcmp(photo->text, "look") == 0);
    CHECK(app->message_count == 4U);
    if (app->message_count == 4U) {
        CHECK(!app->messages[0].service && strstr(app->messages[0].text, "lunch?") != NULL);
        CHECK(app->messages[1].service && strcmp(app->messages[1].text, "Ana added Bo") == 0);
        CHECK(strcmp(app->messages[2].forward_from, "Ana") == 0);
        CHECK(app->messages[2].forward_chat_id == 44 && app->messages[2].forward_message_id == 55);
    }
    feed(app, "{\"@type\":\"updateChatLastMessage\",\"chat_id\":1,\"last_message\":{\"@type\":\"message\",\"id\":4,"
              "\"chat_id\":1,\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":8},"
              "\"content\":{\"@type\":\"messageChatDeleteMember\",\"user_id\":8}},\"positions\":[]}");
    const Chat *chat = find_chat(app, 1);
    CHECK(chat != NULL && strcmp(chat->preview, "Bo left the group") == 0);
    feed(app, "{\"@type\":\"updateChatReadOutbox\",\"chat_id\":1,\"last_read_outbox_message_id\":3}");
    CHECK(chat != NULL && chat->last_read_outbox_message_id == 3);
    free_app(app);
}

static void test_text_entities(void)
{
    App *app = new_app();
    add_chat(app, 1, "chat", private_type, 100);
    open_chat_by_id(app, 1);
    char json[2048];
    snprintf(json, sizeof(json), "{\"@type\":\"messages\",\"@extra\":%lld,\"messages\":["
        "{\"@type\":\"message\",\"id\":9,\"chat_id\":1,\"date\":3,\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":7},"
        "\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"\xF0\x9F\x98\x80 bold see t.me/x and @bob \xC3\xA9" "code secret\","
        "\"entities\":[{\"offset\":3,\"length\":4,\"type\":{\"@type\":\"textEntityTypeBold\"}},"
        "{\"offset\":12,\"length\":6,\"type\":{\"@type\":\"textEntityTypeUrl\"}},"
        "{\"offset\":23,\"length\":4,\"type\":{\"@type\":\"textEntityTypeMention\"}},"
        "{\"offset\":28,\"length\":5,\"type\":{\"@type\":\"textEntityTypeCode\"}},"
        "{\"offset\":34,\"length\":6,\"type\":{\"@type\":\"textEntityTypeSpoiler\"}},"
        "{\"offset\":0,\"length\":2,\"type\":{\"@type\":\"textEntityTypeMentionName\",\"user_id\":5}}]}}}]}",
        (long long)app->history_generation);
    feed(app, json);
    CHECK(app->message_count == 1U);
    if (app->message_count == 1U) {
        const Message *message = &app->messages[0];
        CHECK(message->span_count == 6U);
        if (message->span_count == 6U) {
            CHECK(message->spans[0].style == STYLE_BOLD && message->spans[0].start == 5U && message->spans[0].end == 9U);
            CHECK(message->spans[1].style == STYLE_LINK && message->spans[1].link == 0);
            CHECK(strncmp(message->text + message->spans[3].start, "\xC3\xA9" "code", 6U) == 0);
            CHECK(message->spans[4].style == STYLE_SPOILER);
            CHECK(message->spans[5].start == 0U && message->spans[5].end == 4U);
        }
        CHECK(message->link_count == 3U);
        CHECK(strcmp(message->links[0].url, "t.me/x") == 0);
        CHECK(strcmp(message->links[1].url, "@bob") == 0);
        CHECK(strcmp(message->links[2].url, "tg://user?id=5") == 0);
        const char *label = NULL;
        bool has_links = false;
        bool has_spoiler = false;
        for (size_t row = 0U; row < message_action_count(app, message); ++row) {
            const int action = message_action_at(app, message, row, &label);
            if (action == ACTION_OPEN_LINK) has_links = true;
            if (action == ACTION_SPOILER) has_spoiler = true;
        }
        CHECK(has_links && has_spoiler);
        app->action_message_id = message->id;
        app->message_action_open = true;
        execute_message_action(app, ACTION_OPEN_LINK);
        CHECK(message->link_menu && message_action_count(app, message) == 3U);
        CHECK(message_action_at(app, message, 2U, &label) == ACTION_LINK_BASE + 2 && strcmp(label, "tg://user?id=5") == 0);
        open_message_menu(app, message->id, 0.0f, 0.0f);
        CHECK(!message->link_menu);
    }
    free_app(app);
}

static const char *person_type = "{\"@type\":\"chatTypePrivate\",\"user_id\":50}";
static const char *group_type = "{\"@type\":\"chatTypeSupergroup\",\"supergroup_id\":5,\"is_channel\":false}";
static const char *channel_type = "{\"@type\":\"chatTypeSupergroup\",\"supergroup_id\":6,\"is_channel\":true}";

static size_t menu_row_for(App *app, const Chat *chat, int wanted)
{
    const char *label = NULL;
    for (size_t row = 0U; row < chat_menu_count(app, chat); ++row)
        if (chat_menu_action_at(app, chat, row, &label) == wanted) return row;
    return 99U;
}

static void test_mute_and_chat_menu(void)
{
    App *app = new_app();
    add_chat(app, 1, "alice", person_type, 30);
    add_chat(app, 2, "hackers", group_type, 20);
    add_chat(app, 3, "news", channel_type, 10);
    Chat *alice = find_chat(app, 1);
    Chat *news = find_chat(app, 3);
    CHECK(alice != NULL && news != NULL && !chat_muted(app, alice));
    feed(app, "{\"@type\":\"updateScopeNotificationSettings\",\"scope\":{\"@type\":\"notificationSettingsScopeChannelChats\"},"
              "\"notification_settings\":{\"mute_for\":100}}");
    feed(app, "{\"@type\":\"updateChatNotificationSettings\",\"chat_id\":3,\"notification_settings\":{\"use_default_mute_for\":true,\"mute_for\":0}}");
    CHECK(chat_muted(app, news));
    feed(app, "{\"@type\":\"updateChatNotificationSettings\",\"chat_id\":3,\"notification_settings\":{\"use_default_mute_for\":false,\"mute_for\":0}}");
    CHECK(!chat_muted(app, news));
    open_chat_menu(app, 1, 0.0f, 0.0f);
    CHECK(app->chat_menu_open && app->chat_menu_chat_id == 1);
    execute_chat_menu_row(app, menu_row_for(app, alice, CHAT_ACTION_MUTE));
    CHECK(!app->chat_menu_open && chat_muted(app, alice));
    CHECK(strstr(app->last_request, "setChatNotificationSettings") != NULL && strstr(app->last_request, "\"mute_for\":2147483647") != NULL);
    open_chat_menu(app, 1, 0.0f, 0.0f);
    execute_chat_menu_row(app, menu_row_for(app, alice, CHAT_ACTION_MUTE));
    CHECK(!chat_muted(app, alice) && strstr(app->last_request, "\"mute_for\":0") != NULL);
    alice->unread_count = 3;
    alice->last_message_id = 77;
    open_chat_menu(app, 1, 0.0f, 0.0f);
    execute_chat_menu_row(app, menu_row_for(app, alice, CHAT_ACTION_READ));
    CHECK(strstr(app->last_request, "viewMessages") != NULL && strstr(app->last_request, "[77]") != NULL &&
          strstr(app->last_request, "\"force_read\":true") != NULL);
    open_chat_menu(app, 2, 0.0f, 0.0f);
    execute_chat_menu_row(app, menu_row_for(app, find_chat(app, 2), CHAT_ACTION_PIN));
    CHECK(strstr(app->last_request, "toggleChatIsPinned") != NULL && strstr(app->last_request, "chatListMain") != NULL &&
          strstr(app->last_request, "\"is_pinned\":true") != NULL);
    app->my_user_id = 50;
    CHECK(menu_row_for(app, alice, CHAT_ACTION_LEAVE) == 99U && menu_row_for(app, alice, CHAT_ACTION_MUTE) == 99U);
    app->my_user_id = 0;
    free_app(app);
}

static void test_leave_chat(void)
{
    App *app = new_app();
    add_chat(app, 1, "alice", person_type, 30);
    add_chat(app, 2, "hackers", group_type, 20);
    open_chat_by_id(app, 2);
    const int64_t generation = app->history_generation;
    open_chat_menu(app, 2, 0.0f, 0.0f);
    execute_chat_menu_row(app, menu_row_for(app, find_chat(app, 2), CHAT_ACTION_LEAVE));
    CHECK(app->leave_confirmation && app->leave_chat_id == 2 && app->active_chat_id == 2);
    confirm_leave_chat(app);
    CHECK(!app->leave_confirmation && app->active_chat_id == 0 && app->history_generation > generation);
    CHECK(strstr(app->last_request, "closeChat") != NULL);
    open_chat_menu(app, 1, 0.0f, 0.0f);
    execute_chat_menu_row(app, menu_row_for(app, find_chat(app, 1), CHAT_ACTION_LEAVE));
    confirm_leave_chat(app);
    CHECK(strstr(app->last_request, "deleteChatHistory") != NULL && strstr(app->last_request, "\"remove_from_chat_list\":true") != NULL);
    free_app(app);
}

static void test_folders(void)
{
    App *app = new_app();
    add_chat(app, 1, "alice", person_type, 30);
    add_chat(app, 2, "hackers", group_type, 20);
    add_chat(app, 3, "news", channel_type, 10);
    feed(app, "{\"@type\":\"updateChatFolders\",\"chat_folders\":[{\"id\":7,\"name\":{\"text\":{\"text\":\"Work\"}}},{\"id\":8,\"title\":\"Old\"}]}");
    CHECK(app->folder_count == 2U && folder_tab_count(app) == 3U);
    CHECK(strcmp(folder_tab_name(app, 1U), "Work") == 0 && strcmp(folder_tab_name(app, 2U), "Old") == 0);
    feed(app, "{\"@type\":\"updateChatPosition\",\"chat_id\":3,\"position\":{\"list\":{\"@type\":\"chatListFolder\",\"chat_folder_id\":7},\"order\":\"50\",\"is_pinned\":false}}");
    feed(app, "{\"@type\":\"updateChatPosition\",\"chat_id\":1,\"position\":{\"list\":{\"@type\":\"chatListFolder\",\"chat_folder_id\":7},\"order\":\"40\",\"is_pinned\":true}}");
    select_folder(app, 7);
    CHECK(strstr(app->last_request, "chatListFolder") != NULL && strstr(app->last_request, "\"chat_folder_id\":7") != NULL);
    CHECK(chat_row_count(app) == 2U && row_chat(app, 0U) == 1 && row_chat(app, 1U) == 3);
    CHECK(active_folder_tab(app) == 1U);
    feed(app, "{\"@type\":\"updateChatPosition\",\"chat_id\":3,\"position\":{\"list\":{\"@type\":\"chatListFolder\",\"chat_folder_id\":7},\"order\":\"0\",\"is_pinned\":false}}");
    CHECK(chat_row_count(app) == 1U && row_chat(app, 0U) == 1);
    feed(app, "{\"@type\":\"updateChatFolders\",\"chat_folders\":[{\"id\":8,\"title\":\"Old\"}]}");
    CHECK(app->active_folder_id == 0 && chat_row_count(app) == 3U);
    free_app(app);
}

static void test_global_search(void)
{
    App *app = new_app();
    add_chat(app, 1, "patch crew", group_type, 30);
    add_chat(app, 2, "alice", person_type, 20);
    copy_text(app->search, sizeof(app->search), "patch");
    chat_search_changed(app);
    const uint64_t changed = app->search_changed_tick;
    CHECK(changed != 0U && chat_row_count(app) == 1U);
    global_search_tick(app, changed + 100U);
    CHECK(app->global_query[0] == '\0');
    global_search_tick(app, changed + 1000U);
    CHECK(strcmp(app->global_query, "patch") == 0 && app->public_pending && app->found_pending);
    CHECK(strstr(app->last_request, "searchMessages") != NULL);
    char json[1024];
    feed(app, "{\"@type\":\"updateNewChat\",\"chat\":{\"id\":9,\"title\":\"patch notes\",\"type\":{\"@type\":\"chatTypeSupergroup\",\"supergroup_id\":9,\"is_channel\":true},\"positions\":[]}}");
    snprintf(json, sizeof(json), "{\"@type\":\"chats\",\"@extra\":\"public_search:%d\",\"chat_ids\":[9,1]}", app->global_search_generation - 1);
    feed(app, json);
    CHECK(app->public_pending && app->public_count == 0U);
    snprintf(json, sizeof(json), "{\"@type\":\"chats\",\"@extra\":\"public_search:%d\",\"chat_ids\":[9,1]}", app->global_search_generation);
    feed(app, json);
    CHECK(!app->public_pending && app->public_count == 2U && chat_row_count(app) == 2U);
    snprintf(json, sizeof(json), "{\"@type\":\"foundMessages\",\"@extra\":\"global_search:%d\",\"messages\":["
        "{\"id\":55,\"chat_id\":2,\"date\":1,\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":2},"
        "\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"the patch is in\"}}}]}", app->global_search_generation);
    feed(app, json);
    CHECK(!app->found_pending && app->found_count == 1U && chat_row_count(app) == 3U);
    ChatRow row;
    CHECK(chat_row_at(app, 0U, &row) && row.kind == CHAT_ROW_LOCAL && row.chat_id == 1);
    CHECK(chat_row_at(app, 1U, &row) && row.kind == CHAT_ROW_PUBLIC && row.chat_id == 9);
    CHECK(chat_row_at(app, 2U, &row) && row.kind == CHAT_ROW_MESSAGE && row.chat_id == 2 &&
          strstr(app->found_messages[row.found_index].text, "the patch is in") != NULL);
    activate_chat_row(app, 2U);
    CHECK(app->active_chat_id == 2 && app->history_anchor_id == 55);
    app->search[0] = '\0';
    chat_search_changed(app);
    CHECK(app->found_count == 0U && app->public_count == 0U && app->search_changed_tick == 0U);
    free_app(app);
}

static size_t profile_row_for(App *app, int wanted)
{
    const char *label = NULL;
    for (size_t row = 0U; row < profile_action_count(app); ++row)
        if (profile_action_at(app, row, &label) == wanted) return row;
    return 99U;
}

static void test_profiles(void)
{
    App *app = new_app();
    add_chat(app, 1, "alice", person_type, 30);
    add_chat(app, 2, "hackers", group_type, 20);
    open_chat_profile(app, 1);
    CHECK(app->profile_open && app->profile.user_id == 50 && strstr(app->last_request, "getChatMessageCount") != NULL);
    const int generation = app->profile.generation;
    char json[768];
    snprintf(json, sizeof(json), "{\"@type\":\"user\",\"@extra\":\"profile:%d\",\"id\":50,\"first_name\":\"Alice\",\"last_name\":\"B\","
             "\"usernames\":{\"active_usernames\":[\"alice\"]},\"phone_number\":\"155501\",\"status\":{\"@type\":\"userStatusOnline\"},"
             "\"type\":{\"@type\":\"userTypeRegular\"}}", generation - 1);
    feed(app, json);
    CHECK(app->profile.username[0] == '\0');
    snprintf(json, sizeof(json), "{\"@type\":\"user\",\"@extra\":\"profile:%d\",\"id\":50,\"first_name\":\"Alice\",\"last_name\":\"B\","
             "\"usernames\":{\"active_usernames\":[\"alice\"]},\"phone_number\":\"155501\",\"status\":{\"@type\":\"userStatusOnline\"},"
             "\"type\":{\"@type\":\"userTypeRegular\"}}", generation);
    feed(app, json);
    CHECK(strcmp(app->profile.username, "@alice") == 0 && strcmp(app->profile.phone, "+155501") == 0);
    CHECK(strcmp(app->profile.status, "online") == 0 && strcmp(app->profile.title, "Alice B") == 0);
    snprintf(json, sizeof(json), "{\"@type\":\"userFullInfo\",\"@extra\":\"profile:%d\",\"bio\":{\"text\":\"hi there\"},"
             "\"block_list\":{\"@type\":\"blockListMain\"}}", generation);
    feed(app, json);
    CHECK(strcmp(app->profile.about, "hi there") == 0 && app->profile.blocked);
    snprintf(json, sizeof(json), "{\"@type\":\"count\",\"@extra\":\"profile:%d:count2\",\"count\":17}", generation);
    feed(app, json);
    CHECK(app->profile.media_counts[2] == 17 && app->profile.media_counts[0] == -1);
    profile_activate(app, profile_row_for(app, PROFILE_ACTION_BLOCK));
    CHECK(!app->profile.blocked && strstr(app->last_request, "\"block_list\":null") != NULL);
    CHECK(profile_row_for(app, PROFILE_ACTION_LEAVE) == 99U && profile_row_for(app, PROFILE_ACTION_SIGN_OUT) == 99U);
    open_chat_profile(app, 2);
    CHECK(app->profile.generation == generation + 1 && strstr(app->last_request, "getChatMessageCount") != NULL);
    snprintf(json, sizeof(json), "{\"@type\":\"supergroupFullInfo\",\"@extra\":\"profile:%d\",\"description\":\"rules\",\"member_count\":3}",
             app->profile.generation);
    feed(app, json);
    CHECK(strcmp(app->profile.about, "rules") == 0 && strcmp(app->profile.status, "3 members") == 0);
    profile_activate(app, profile_row_for(app, PROFILE_ACTION_LEAVE));
    CHECK(!app->profile_open && app->leave_confirmation && app->leave_chat_id == 2 && !app->confirm_sign_out);
    app->leave_confirmation = false;
    app->my_user_id = 77;
    open_my_profile(app);
    CHECK(app->profile.is_self && profile_row_for(app, PROFILE_ACTION_SIGN_OUT) != 99U && profile_row_for(app, PROFILE_ACTION_BLOCK) == 99U);
    snprintf(json, sizeof(json), "{\"@type\":\"user\",\"@extra\":\"profile:%d\",\"id\":77,\"first_name\":\"Me\",\"last_name\":\"\"}",
             app->profile.generation);
    feed(app, json);
    profile_activate(app, profile_row_for(app, PROFILE_ACTION_EDIT_NAME));
    CHECK(app->profile_editing && strcmp(app->profile_edit, "Me") == 0);
    profile_edit_text(app, " Too");
    profile_edit_key(app, SDLK_RETURN);
    CHECK(!app->profile_editing && strstr(app->last_request, "\"first_name\":\"Me\"") != NULL &&
          strstr(app->last_request, "\"last_name\":\"Too\"") != NULL);
    profile_activate(app, profile_row_for(app, PROFILE_ACTION_EDIT_BIO));
    profile_edit_text(app, "x");
    profile_edit_key(app, SDLK_BACKSPACE);
    profile_edit_key(app, SDLK_ESCAPE);
    CHECK(!app->profile_editing && strstr(app->last_request, "setBio") == NULL);
    profile_activate(app, profile_row_for(app, PROFILE_ACTION_SIGN_OUT));
    CHECK(app->leave_confirmation && app->confirm_sign_out);
    confirm_leave_chat(app);
    CHECK(app->signing_out && strstr(app->last_request, "logOut") != NULL);
    feed(app, "{\"@type\":\"updateAuthorizationState\",\"authorization_state\":{\"@type\":\"authorizationStateClosed\"}}");
    CHECK(app->td_restart);
    reset_account_state(app);
    CHECK(app->chat_count == 0U && app->my_user_id == 0 && !app->authenticated);
    free_app(app);
}

static void test_notifications(void)
{
    App *app = new_app();
    app->authenticated = true;
    app->notify_toasts = true;
    app->fixed_now = 1000;
    add_chat(app, 1, "alice", person_type, 30);
    add_chat(app, 2, "hackers", group_type, 20);
    add_chat(app, 3, "news", channel_type, 10);
    find_chat(app, 3)->mute_for = 100;
    char json[512];
    const int64_t chats[] = {1, 2, 1, 3};
    for (size_t i = 0U; i < 4U; ++i) {
        snprintf(json, sizeof(json), "{\"@type\":\"updateNewMessage\",\"message\":{\"id\":%zu,\"chat_id\":%lld,\"date\":1000,"
                 "\"is_outgoing\":false,\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":5},"
                 "\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"note %zu\"}}}}", i + 1U, (long long)chats[i], i);
        feed(app, json);
    }
    CHECK(app->toast_count == 2U && app->toasts[0].chat_id == 1 && app->toasts[0].count == 2);
    CHECK(strstr(app->toasts[0].text, "note 2") != NULL);
    feed(app, "{\"@type\":\"updateNewMessage\",\"message\":{\"id\":9,\"chat_id\":2,\"date\":10,\"is_outgoing\":false,"
              "\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"old\"}}}}");
    feed(app, "{\"@type\":\"updateNewMessage\",\"message\":{\"id\":10,\"chat_id\":2,\"date\":1000,\"is_outgoing\":true,"
              "\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"mine\"}}}}");
    CHECK(app->toast_count == 2U && app->toasts[1].count == 1);
    const uint64_t tick = app->toasts[1].tick;
    app->active_chat_id = 1;
    notify_frame(app, tick + 10U);
    CHECK(app->toast_count == 1U && app->toasts[0].chat_id == 2);
    notify_frame(app, tick + 7000U);
    CHECK(app->toast_count == 0U);
    app->active_chat_id = 0;
    app->notify_toasts = false;
    feed(app, json);
    CHECK(app->toast_count == 0U);
    free_app(app);
}

static void test_read_receipts(void)
{
    App *app = new_app();
    add_chat(app, 1, "alice", person_type, 30);
    add_chat(app, 2, "hackers", group_type, 20);
    Message sent;
    memset(&sent, 0, sizeof(sent));
    sent.id = 40;
    sent.outgoing = true;
    app->active_chat_id = 1;
    app->details_message_id = 40;
    request_read_receipt(app, &sent);
    CHECK(strstr(app->last_request, "getMessageReadDate") != NULL);
    feed(app, "{\"@type\":\"messageReadDateUnread\",\"@extra\":\"receipt:40\"}");
    CHECK(strcmp(app->details_receipt, "not read yet") == 0);
    feed(app, "{\"@type\":\"messageReadDateUnread\",\"@extra\":\"receipt:41\"}");
    app->active_chat_id = 2;
    request_read_receipt(app, &sent);
    CHECK(strstr(app->last_request, "getMessageViewers") != NULL);
    feed(app, "{\"@type\":\"messageViewers\",\"@extra\":\"receipt:40\",\"viewers\":[{\"user_id\":1},{\"user_id\":2}]}");
    CHECK(strcmp(app->details_receipt, "seen by 2 members") == 0);
    sent.outgoing = false;
    request_read_receipt(app, &sent);
    CHECK(app->details_receipt[0] == '\0');
    free_app(app);
}

static void test_pixel_scrolling(void)
{
    App *app = new_app();
    add_chat(app, 1, "alice", person_type, 30);
    open_chat_by_id(app, 1);
    history_page(app, app->history_generation, 50, 50);
    app->history_exhausted = true;
    app->history_at_newest = true;
    CHECK(app->message_count == 50U && messages_at_bottom(app));
    const float up = scroll_messages_by(app, 333.0f);
    CHECK(up > 332.0f && up < 334.0f && !messages_at_bottom(app));
    const float down_distance = distance_to_bottom(app);
    CHECK(down_distance > 332.0f && down_distance < 334.0f);
    const float down = scroll_messages_by(app, -333.0f);
    CHECK(down < -332.0f && messages_at_bottom(app));
    CHECK(scroll_messages_by(app, -50.0f) == 0.0f);
    const float far = scroll_messages_by(app, 1000000.0f);
    CHECK(far > 0.0f && far < 1000000.0f);
    CHECK(scroll_messages_by(app, 500.0f) < 1.0f);
    CHECK(distance_to_bottom(app) > far - 1.0f && distance_to_bottom(app) < far + 1.0f);
    set_message_scroll(app, 0U);
    app->scroll_pending = 240.0f;
    for (int frame = 0; frame < 200 && app->scroll_pending != 0.0f; ++frame) animate_message_scroll(app);
    CHECK(app->scroll_pending == 0.0f && distance_to_bottom(app) > 238.0f && distance_to_bottom(app) < 242.0f);
    scroll_to_bottom_smooth(app);
    for (int frame = 0; frame < 300 && app->scroll_pending != 0.0f; ++frame) animate_message_scroll(app);
    CHECK(messages_at_bottom(app));
    app->scroll_velocity = 40.0f;
    for (int frame = 0; frame < 400 && app->scroll_velocity != 0.0f; ++frame) animate_message_scroll(app);
    CHECK(app->scroll_velocity == 0.0f && distance_to_bottom(app) > 300.0f);
    app->reduced_motion = true;
    app->scroll_pending = -distance_to_bottom(app);
    animate_message_scroll(app);
    CHECK(messages_at_bottom(app) && app->scroll_pending == 0.0f);
    free_app(app);
}

static void test_composing(void)
{
    App *app = new_app();
    add_chat(app, 1, "alice", person_type, 30);
    add_chat(app, 2, "bob", person_type, 20);
    open_chat_by_id(app, 1);
    open_picker(app, PICKER_EMOJI);
    CHECK(app->picker_open && app->picker_tab == PICKER_EMOJI && app->picker_strip == 1U && app->picker_item_count > 40U);
    app->picker_columns = 8U;
    app->picker_rows = 4U;
    picker_key(app, SDLK_RIGHT);
    picker_key(app, SDLK_DOWN);
    CHECK(app->picker_index == 9U);
    const char *expected = app->picker_items[9].emoji;
    char wanted[32];
    copy_text(wanted, sizeof(wanted), expected);
    picker_key(app, SDLK_RETURN);
    CHECK(app->picker_open && strcmp(app->input, wanted) == 0);
    CHECK(app->recent_emoji_count == 1U && strcmp(app->recent_emoji[0], wanted) == 0);
    for (int i = 0; i < 6; ++i) picker_key(app, SDLK_DOWN);
    CHECK(app->picker_scroll > 0U && app->picker_index / 8U >= app->picker_scroll && app->picker_index / 8U < app->picker_scroll + 4U);
    picker_key(app, SDLK_PAGEUP);
    picker_key(app, SDLK_PAGEUP);
    picker_key(app, SDLK_UP);
    CHECK(app->picker_row == 1);
    picker_key(app, SDLK_LEFT);
    CHECK(app->picker_strip == 0U && app->picker_item_count == 1U);
    picker_key(app, SDLK_UP);
    picker_key(app, SDLK_RIGHT);
    CHECK(app->picker_tab == PICKER_STICKERS && app->picker_loading && strstr(app->last_request, "getInstalledStickerSets") != NULL);
    char line[1024];
    snprintf(line, sizeof(line), "{\"@type\":\"stickerSets\",\"@extra\":\"picker:%lld:sets\",\"sets\":[{\"id\":71,\"title\":\"Duck Life\",\"name\":\"ducks\"}]}",
             (long long)app->picker_generation);
    feed(app, line);
    snprintf(line, sizeof(line), "{\"@type\":\"stickers\",\"@extra\":\"picker:%lld:recent\",\"stickers\":["
             "{\"width\":512,\"height\":512,\"emoji\":\"x\",\"format\":{\"@type\":\"stickerFormatWebp\"},\"sticker\":{\"id\":501}},"
             "{\"width\":512,\"height\":400,\"emoji\":\"y\",\"format\":{\"@type\":\"stickerFormatTgs\"},"
             "\"thumbnail\":{\"format\":{\"@type\":\"thumbnailFormatWebp\"},\"file\":{\"id\":602}},\"sticker\":{\"id\":502}},"
             "{\"width\":512,\"height\":512,\"emoji\":\"z\",\"format\":{\"@type\":\"stickerFormatWebm\"},"
             "\"thumbnail\":{\"format\":{\"@type\":\"thumbnailFormatMpeg4\"},\"file\":{\"id\":603}},\"sticker\":{\"id\":503}}]}",
             (long long)app->picker_generation);
    feed(app, line);
    CHECK(!app->picker_loading && app->picker_item_count == 3U && app->sticker_pack_count == 1U);
    CHECK(app->picker_items[0].preview_file_id == 501 && app->picker_items[1].preview_file_id == 602 && app->picker_items[2].preview_file_id == 0);
    snprintf(line, sizeof(line), "{\"@type\":\"stickers\",\"@extra\":\"picker:%lld:recent\",\"stickers\":[]}", (long long)(app->picker_generation - 1));
    feed(app, line);
    CHECK(app->picker_item_count == 3U);
    app->replying_to_id = 44;
    app->picker_row = 2;
    app->picker_index = 1U;
    picker_key(app, SDLK_RETURN);
    CHECK(!app->picker_open && app->replying_to_id == 0);
    CHECK(strstr(app->last_request, "\"sticker\":{\"@type\":\"inputSticker\",\"sticker\":{\"@type\":\"inputFileId\",\"id\":502}") != NULL && strstr(app->last_request, "\"id\":502") != NULL &&
          strstr(app->last_request, "\"message_id\":44") != NULL && strstr(app->last_request, "\"height\":400") != NULL);
    open_picker(app, PICKER_GIFS);
    CHECK(strstr(app->last_request, "getSavedAnimations") != NULL);
    picker_select_strip(app, 1U);
    CHECK(app->gif_query_editing);
    picker_text(app, "cats");
    picker_key(app, SDLK_RETURN);
    CHECK(!app->gif_query_editing && strstr(app->last_request, "searchPublicChat") != NULL && strstr(app->last_request, "\"gif\"") != NULL);
    snprintf(line, sizeof(line), "{\"@type\":\"chat\",\"@extra\":\"picker:%lld:bot\",\"id\":555,\"type\":{\"@type\":\"chatTypePrivate\",\"user_id\":555}}",
             (long long)app->picker_generation);
    feed(app, line);
    CHECK(app->gif_bot_id == 555 && strstr(app->last_request, "getInlineQueryResults") != NULL && strstr(app->last_request, "\"cats\"") != NULL);
    snprintf(line, sizeof(line), "{\"@type\":\"inlineQueryResults\",\"@extra\":\"picker:%lld:query\",\"inline_query_id\":\"9001\",\"results\":["
             "{\"@type\":\"inlineQueryResultAnimation\",\"id\":\"r1\",\"animation\":{\"width\":200,\"height\":100,\"animation\":{\"id\":701},"
             "\"thumbnail\":{\"format\":{\"@type\":\"thumbnailFormatJpeg\"},\"file\":{\"id\":702}}}},"
             "{\"@type\":\"inlineQueryResultPhoto\",\"id\":\"r2\"}]}", (long long)app->picker_generation);
    feed(app, line);
    CHECK(app->picker_item_count == 1U && app->gif_query_id == 9001 && app->picker_items[0].preview_file_id == 702);
    picker_activate(app, 0U);
    CHECK(!app->picker_open && strstr(app->last_request, "sendInlineQueryResultMessage") != NULL &&
          strstr(app->last_request, "\"query_id\":9001") != NULL && strstr(app->last_request, "\"r1\"") != NULL);
    open_sticker_set_link(app, "ducks2");
    CHECK(strstr(app->last_request, "searchStickerSet") != NULL);
    snprintf(line, sizeof(line), "{\"@type\":\"stickerSet\",\"@extra\":\"picker:%lld:link\",\"id\":80,\"title\":\"New Ducks\",\"name\":\"ducks2\","
             "\"is_installed\":false,\"stickers\":[{\"width\":512,\"height\":512,\"emoji\":\"q\",\"format\":{\"@type\":\"stickerFormatWebp\"},\"sticker\":{\"id\":801}}]}",
             (long long)app->picker_generation);
    feed(app, line);
    CHECK(app->picker_open && app->picker_tab == PICKER_STICKERS && app->picker_strip == 1U && app->picker_item_count == 1U &&
          app->sticker_packs[0].id == 80 && !app->sticker_packs[0].installed);
    picker_key(app, SDLK_RETURN);
    CHECK(app->sticker_packs[0].installed && strstr(app->last_request, "changeStickerSet") != NULL && strstr(app->last_request, "\"set_id\":80") != NULL);
    close_picker(app);
    app->input[0] = '\0';
    note_typing(app);
    CHECK(app->typing_chat_id == 0);
    copy_text(app->input, sizeof(app->input), "hel");
    note_typing(app);
    CHECK(app->typing_chat_id == 1 && strstr(app->last_request, "chatActionTyping") != NULL);
    app->last_request[0] = '\0';
    note_typing(app);
    CHECK(app->last_request[0] == '\0');
    stop_typing(app, true);
    CHECK(app->typing_chat_id == 0 && strstr(app->last_request, "chatActionCancel") != NULL && strstr(app->last_request, "\"chat_id\":1") != NULL);
    note_typing(app);
    open_chat_by_id(app, 2);
    CHECK(app->typing_chat_id == 0);
    copy_text(app->input, sizeof(app->input), "yo");
    note_typing(app);
    send_text_message(app);
    CHECK(app->typing_chat_id == 0 && strstr(app->last_request, "inputMessageText") != NULL);
    free_app(app);
}

static void test_media_messages(void)
{
    App *app = new_app();
    add_chat(app, 1, "alice", person_type, 30);
    open_chat_by_id(app, 1);
    history_page(app, app->history_generation, 3, 3);
    feed(app, "{\"@type\":\"updateNewMessage\",\"message\":{\"@type\":\"message\",\"id\":10,\"chat_id\":1,\"date\":1000,\"is_outgoing\":false,"
              "\"content\":{\"@type\":\"messageSticker\",\"sticker\":{\"set_id\":\"555\",\"width\":512,\"height\":512,\"emoji\":\"x\","
              "\"format\":{\"@type\":\"stickerFormatTgs\"},\"sticker\":{\"id\":61,\"size\":3000}}}}}");
    feed(app, "{\"@type\":\"updateNewMessage\",\"message\":{\"@type\":\"message\",\"id\":11,\"chat_id\":1,\"date\":1001,\"is_outgoing\":false,"
              "\"content\":{\"@type\":\"messageVoiceNote\",\"voice_note\":{\"duration\":7,\"waveform\":\"\",\"voice\":{\"id\":62,\"size\":9000}}}}}");
    feed(app, "{\"@type\":\"updateNewMessage\",\"message\":{\"@type\":\"message\",\"id\":12,\"chat_id\":1,\"date\":1002,\"is_outgoing\":false,"
              "\"content\":{\"@type\":\"messageVoiceNote\",\"voice_note\":{\"duration\":3,\"waveform\":\"\",\"voice\":{\"id\":63,\"size\":4000}}}}}");
    feed(app, "{\"@type\":\"updateNewMessage\",\"message\":{\"@type\":\"message\",\"id\":13,\"chat_id\":1,\"date\":1003,\"is_outgoing\":false,"
              "\"content\":{\"@type\":\"messageAnimation\",\"animation\":{\"duration\":2,\"width\":320,\"height\":240,"
              "\"thumbnail\":{\"format\":{\"@type\":\"thumbnailFormatJpeg\"},\"file\":{\"id\":64}},\"animation\":{\"id\":65,\"size\":90000}},"
              "\"caption\":{\"text\":\"\"}}}}");
    Message *sticker = find_message(app, 1, 10);
    Message *voice = find_message(app, 1, 11);
    Message *gif = find_message(app, 1, 13);
    CHECK(sticker != NULL && voice != NULL && gif != NULL);
    if (sticker == NULL || voice == NULL || gif == NULL) { free_app(app); return; }
    CHECK(sticker->media_kind == MEDIA_STICKER && sticker->sticker_format == STICKER_LOTTIE && sticker->sticker_set_id == 555 &&
          sticker->full_file_id == 61 && sticker->file_id == 61 && message_animates(sticker));
    CHECK(gif->full_file_id == 65 && gif->file_id == 64 && message_animates(gif) && !message_animates(voice));
    const ChatLayout layout = current_layout(app);
    MessageGeometry geometry;
    message_geometry(app, sticker, &layout, &geometry);
    CHECK(geometry.bare && geometry.visual && geometry.height < geometry.image_height + 30.0f);
    message_geometry(app, gif, &layout, &geometry);
    CHECK(geometry.bare && !geometry.captioned && geometry.height < geometry.image_height + 30.0f);
    gif->reply_to_id = 10;
    message_geometry(app, gif, &layout, &geometry);
    CHECK(geometry.bare && geometry.captioned && geometry.height > geometry.image_height + 30.0f);
    gif->reply_to_id = 0;
    activate_message_media(app, voice);
    CHECK(app->audio_pending_message_id == 11 && app->audio_pending_file_id == 62 && strstr(app->last_request, "downloadFile") != NULL);
    activate_message_media(app, gif);
    CHECK(app->video_open && app->video_message_id == 13 && app->video_file_id == 65 && strstr(app->last_request, "\"file_id\":65") != NULL);
    video_key(app, SDLK_ESCAPE);
    CHECK(!app->video_open);
    activate_message_media(app, sticker);
    CHECK(strstr(app->last_request, "getStickerSet") != NULL && strstr(app->last_request, "555") != NULL);
    stop_audio(app);
    app->audio_pending_message_id = 0;
    CHECK(!audio_active(app));
    free_app(app);
}

static bool make_test_video(const char *path, int frames)
{
    AVFormatContext *output = NULL;
    if (avformat_alloc_output_context2(&output, NULL, NULL, path) < 0 || output == NULL) return false;
    const AVCodec *encoder = avcodec_find_encoder(AV_CODEC_ID_MPEG4);
    AVStream *stream = encoder != NULL ? avformat_new_stream(output, NULL) : NULL;
    AVCodecContext *codec = encoder != NULL ? avcodec_alloc_context3(encoder) : NULL;
    AVFrame *frame = av_frame_alloc();
    AVPacket *packet = av_packet_alloc();
    bool ok = stream != NULL && codec != NULL && frame != NULL && packet != NULL;
    if (ok) {
        codec->width = 64;
        codec->height = 48;
        codec->pix_fmt = AV_PIX_FMT_YUV420P;
        codec->time_base = (AVRational){1, 10};
        stream->time_base = codec->time_base;
        if (output->oformat->flags & AVFMT_GLOBALHEADER) codec->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        ok = avcodec_open2(codec, encoder, NULL) >= 0 && avcodec_parameters_from_context(stream->codecpar, codec) >= 0 &&
             avio_open(&output->pb, path, AVIO_FLAG_WRITE) >= 0 && avformat_write_header(output, NULL) >= 0;
    }
    if (ok) {
        frame->format = codec->pix_fmt;
        frame->width = codec->width;
        frame->height = codec->height;
        ok = av_frame_get_buffer(frame, 0) >= 0;
    }
    for (int i = 0; ok && i <= frames; ++i) {
        AVFrame *input = NULL;
        if (i < frames) {
            ok = av_frame_make_writable(frame) >= 0;
            for (int y = 0; ok && y < 48; ++y)
                for (int x = 0; x < 64; ++x) frame->data[0][y * frame->linesize[0] + x] = (uint8_t)(x * 3 + i * 20);
            for (int y = 0; ok && y < 24; ++y)
                for (int x = 0; x < 32; ++x) {
                    frame->data[1][y * frame->linesize[1] + x] = 128;
                    frame->data[2][y * frame->linesize[2] + x] = 128;
                }
            frame->pts = i;
            input = frame;
        }
        ok = ok && avcodec_send_frame(codec, input) >= 0;
        while (ok && avcodec_receive_packet(codec, packet) == 0) {
            av_packet_rescale_ts(packet, codec->time_base, stream->time_base);
            packet->stream_index = stream->index;
            ok = av_interleaved_write_frame(output, packet) >= 0;
        }
    }
    if (ok) ok = av_write_trailer(output) >= 0;
    av_packet_free(&packet);
    av_frame_free(&frame);
    avcodec_free_context(&codec);
    if (output->pb != NULL) avio_closep(&output->pb);
    avformat_free_context(output);
    return ok;
}

static void test_media_decoders(void)
{
    char lottie_path[128];
    char wave_path[128];
    snprintf(lottie_path, sizeof(lottie_path), "/tmp/tinytg-test-%llu.tgs", (unsigned long long)SDL_GetTicksNS());
    snprintf(wave_path, sizeof(wave_path), "/tmp/tinytg-test-%llu.wav", (unsigned long long)SDL_GetTicksNS());
    gzFile packed = gzopen(lottie_path, "wb");
    CHECK(packed != NULL);
    if (packed != NULL) {
        gzputs(packed, "{\"v\":\"5.5.2\",\"fr\":30,\"ip\":0,\"op\":30,\"w\":64,\"h\":48,\"layers\":[]}");
        gzclose(packed);
    }
    Clip *clip = clip_open(lottie_path, CLIP_LOTTIE, 32, true);
    CHECK(!clip_failed(clip) && clip_duration(clip) > 0.99 && clip_duration(clip) < 1.01);
    for (int i = 0; i < 200 && !clip_has_frame(clip); ++i) SDL_Delay(5);
    CHECK(clip_has_frame(clip) && !clip_ended(clip));
    clip_close(clip);
    Clip *missing = clip_open("/tmp/tinytg-missing-file.tgs", CLIP_LOTTIE, 32, true);
    CHECK(clip_failed(missing));
    clip_close(missing);
    FILE *wave = fopen(wave_path, "wb");
    CHECK(wave != NULL);
    if (wave != NULL) {
        const uint32_t rate = 8000U;
        const uint32_t samples = 4000U;
        const uint32_t data_bytes = samples * 2U;
        unsigned char header[44] = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 1, 0};
        const uint32_t riff = 36U + data_bytes;
        const uint32_t byte_rate = rate * 2U;
        memcpy(header + 4, &riff, 4U);
        memcpy(header + 24, &rate, 4U);
        memcpy(header + 28, &byte_rate, 4U);
        header[32] = 2;
        header[34] = 16;
        memcpy(header + 36, "data", 4U);
        memcpy(header + 40, &data_bytes, 4U);
        fwrite(header, 1U, sizeof(header), wave);
        for (uint32_t i = 0U; i < samples; ++i) {
            const int16_t value = (int16_t)(sinf((float)i * 0.3f) * 1000.0f);
            fwrite(&value, sizeof(value), 1U, wave);
        }
        fclose(wave);
    }
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    AudioPlayer *player = audio_open(wave_path, 0.0);
    CHECK(player != NULL && audio_duration(player) > 0.45 && audio_duration(player) < 0.55);
    audio_seek(player, 0.3);
    SDL_Delay(60);
    CHECK(audio_position(player) >= 0.25);
    audio_set_paused(player, true);
    CHECK(audio_paused(player));
    audio_set_paused(player, false);
    for (int i = 0; i < 300 && !audio_finished(player); ++i) SDL_Delay(10);
    CHECK(audio_finished(player));
    audio_close(player);
    CHECK(audio_open("/tmp/tinytg-missing-file.wav", 0.0) == NULL);
    char video_path[128];
    snprintf(video_path, sizeof(video_path), "/tmp/tinytg-test-%llu.mp4", (unsigned long long)SDL_GetTicksNS());
    CHECK(make_test_video(video_path, 10));
    Clip *video = clip_open(video_path, CLIP_VIDEO, 32, false);
    CHECK(!clip_failed(video) && !clip_has_audio(video) && clip_duration(video) > 0.8 && clip_duration(video) < 1.2);
    for (int i = 0; i < 300 && !clip_has_frame(video); ++i) SDL_Delay(5);
    CHECK(clip_has_frame(video));
    clip_seek(video, 0.5);
    for (int i = 0; i < 300 && !clip_has_frame(video); ++i) SDL_Delay(5);
    CHECK(clip_has_frame(video));
    clip_close(video);
    Clip *looping = clip_open(video_path, CLIP_VIDEO, 32, true);
    for (int i = 0; i < 100; ++i) {
        (void)clip_texture(looping, NULL, (double)i * 0.05, NULL, NULL);
        SDL_Delay(4);
    }
    CHECK(!clip_failed(looping) && !clip_ended(looping) && clip_has_frame(looping));
    clip_close(looping);
    remove(video_path);
    remove(lottie_path);
    remove(wave_path);
}

static void test_performance(void)
{
    Performance perf;
    performance_defaults(&perf);
    CHECK(perf.preset == PRESET_AUTO && perf.measured_preset == 0 && perf.drop_late && perf.animated == 3);
    CHECK(performance_classify(150, 2) == PRESET_LOW && performance_classify(1200, 4) == PRESET_BALANCED);
    CHECK(performance_classify(5000, 8) == PRESET_HIGH && performance_classify(5000, 2) == PRESET_BALANCED);
    CHECK(performance_classify(0, 8) == PRESET_BALANCED);
    performance_measured(&perf, 150, 2);
    CHECK(perf.preset == PRESET_AUTO && perf.measured_preset == PRESET_LOW && perf.animated == 1 && perf.cache_mb == 48 && perf.motion == 1);
    performance_step(&perf, PERFORMANCE_PRESET, 1);
    CHECK(perf.preset == PRESET_LOW);
    performance_step(&perf, PERFORMANCE_ANIMATED, -1);
    CHECK(perf.preset == PRESET_CUSTOM && perf.animated == 0);
    performance_measured(&perf, 9000, 16);
    CHECK(perf.preset == PRESET_CUSTOM && perf.animated == 0 && perf.measured_preset == PRESET_HIGH);
    performance_step(&perf, PERFORMANCE_CACHE, 1);
    CHECK(perf.cache_mb == 64);
    perf.cache_mb = 100;
    performance_step(&perf, PERFORMANCE_CACHE, 1);
    CHECK(perf.cache_mb == 128);
    performance_step(&perf, PERFORMANCE_PRESET, 1);
    CHECK(perf.preset == PRESET_AUTO && perf.animated == 8 && perf.video_quality == QUALITY_ORIGINAL);
    CHECK(strcmp(performance_audio_driver(AUDIO_OUTPUT_AUTO, false, false), "alsa") == 0);
    CHECK(performance_audio_driver(AUDIO_OUTPUT_AUTO, true, false) == NULL);
    CHECK(strcmp(performance_audio_driver(AUDIO_OUTPUT_AUTO, false, true), "pulseaudio,alsa") == 0);
    CHECK(strcmp(performance_audio_driver(AUDIO_OUTPUT_ALSA, true, true), "alsa") == 0);
    const int fps = performance_benchmark();
    printf("benchmark: %d frames a second\n", fps);
    CHECK(fps > 0);

    char path[128];
    snprintf(path, sizeof(path), "/tmp/tinytg-settings-%llu.dat", (unsigned long long)SDL_GetTicksNS());
    App *app = new_app();
    copy_text(app->settings_path, sizeof(app->settings_path), path);
    FILE *file = fopen(path, "wb");
    if (file != NULL) { fputs("1 2 1 0 0 64\n", file); fclose(file); }
    load_settings(app);
    CHECK(app->compact_rows && app->font_scale_index == 2 && app->reduced_motion && !app->notify_toasts);
    CHECK(app->notify_sound); /* off was the old default, not a choice */
    CHECK(app->performance.cache_mb == 64 && app->performance.preset == PRESET_CUSTOM);
    app->notify_sound = false;
    app->performance.hardware = HARDWARE_OFF;
    app->performance.drop_late = false;
    app->performance.audio_buffer_ms = 300;
    save_settings(app);
    free_app(app);
    app = new_app();
    copy_text(app->settings_path, sizeof(app->settings_path), path);
    load_settings(app);
    CHECK(!app->notify_sound && app->performance.hardware == HARDWARE_OFF && !app->performance.drop_late);
    CHECK(app->performance.audio_buffer_ms == 300 && app->performance.cache_mb == 64 && app->font_scale_index == 2);
    file = fopen(path, "ab");
    if (file != NULL) { fputs("decoder_threads=99\nfrom_the_future=1\n", file); fclose(file); }
    load_settings(app);
    CHECK(app->performance.threads == 0);
    remove(path);
    free_app(app);
}

static void test_video_quality(void)
{
    App *app = new_app();
    add_chat(app, 1, "a", "{\"@type\":\"chatTypePrivate\",\"user_id\":7}", 9);
    open_chat_by_id(app, 1);
    history_page(app, app->history_generation, 0, 0);
    feed(app, "{\"@type\":\"updateNewMessage\",\"message\":{\"id\":5,\"chat_id\":1,\"date\":1,\"content\":{\"@type\":\"messageVideo\","
              "\"video\":{\"width\":1920,\"height\":1080,\"duration\":9,\"video\":{\"id\":50,\"size\":9000}},"
              "\"alternative_videos\":["
              "{\"id\":\"1\",\"width\":1280,\"height\":720,\"codec\":\"h264\",\"video\":{\"id\":52,\"size\":700}},"
              "{\"id\":\"2\",\"width\":640,\"height\":360,\"codec\":\"av01\",\"video\":{\"id\":53,\"size\":300}},"
              "{\"id\":\"3\",\"width\":854,\"height\":480,\"codec\":\"h264\",\"video\":{\"id\":54,\"size\":500}}]}}}");
    const Message *video = find_message(app, 1, 5);
    CHECK(video != NULL && video->full_file_id == 50);
    CHECK(video_file_for(video, QUALITY_ORIGINAL) == 50);
    CHECK(video_file_for(video, 3) == 52);
    CHECK(video_file_for(video, 2) == 54);
    CHECK(video_file_for(video, 1) == 54); /* nothing that small in a codec every machine decodes: take the smallest */
    CHECK(video_file_for(video, QUALITY_LOWEST) == 54);
    free_app(app);
}

static void test_storage(void)
{
    App *app = new_app();
    app->authenticated = true;
    app->storage_limit_mb = 512;
    app->active_chat_id = 77;
    static const char *stats = "{\"@type\":\"storageStatistics\",\"@extra\":\"storage:stats\",\"size\":1,\"by_chat\":["
        "{\"chat_id\":1,\"by_file_type\":[{\"file_type\":{\"@type\":\"fileTypeVideo\"},\"size\":%lld},{\"file_type\":{\"@type\":\"fileTypePhoto\"},\"size\":1048576}]},"
        "{\"chat_id\":2,\"by_file_type\":[{\"file_type\":{\"@type\":\"fileTypeVideoNote\"},\"size\":1048576},{\"file_type\":{\"@type\":\"fileTypeThumbnail\"},\"size\":2097152}]}]}";
    char json[1024];
    storage_frame(app);
    CHECK(strstr(app->last_request, "getStorageStatistics") != NULL);
    app->last_request[0] = '\0';
    app->storage_age_due = false;
    snprintf(json, sizeof(json), stats, 100LL * 1048576LL);
    feed(app, json);
    CHECK(app->storage_bytes[STORAGE_VIDEOS] == 101LL * 1048576LL && app->storage_bytes[STORAGE_PHOTOS] == 1048576LL);
    CHECK(app->storage_bytes[STORAGE_OTHER] == 2097152LL && storage_total(app) == 104LL * 1048576LL);
    CHECK(app->last_request[0] == '\0'); /* under the limit: nothing is deleted */
    snprintf(json, sizeof(json), stats, 700LL * 1048576LL);
    feed(app, json);
    CHECK(strstr(app->last_request, "optimizeStorage") != NULL && strstr(app->last_request, "\"exclude_chat_ids\":[77]") != NULL);
    CHECK(strstr(app->last_request, "\"size\":481") != NULL && strstr(app->last_request, "\"immunity_delay\":3600") != NULL);
    CHECK(strstr(app->last_request, "\"ttl\":2000000000") != NULL && strstr(app->last_request, "fileTypeThumbnail") == NULL);
    feed(app, "{\"@type\":\"storageStatistics\",\"@extra\":\"storage:auto\"}");
    CHECK(strstr(app->last_request, "getStorageStatistics") != NULL);
    feed(app, json); /* still over because the files are in use: must not loop */
    CHECK(strstr(app->last_request, "getStorageStatistics") != NULL);
    app->storage_limit_mb = 0;
    app->last_request[0] = '\0';
    feed(app, json);
    CHECK(app->last_request[0] == '\0');
    app->storage_max_age_days = 7;
    app->storage_age_due = true;
    feed(app, json);
    CHECK(strstr(app->last_request, "\"ttl\":604800") != NULL);
    app->storage_pending = false;

    app->settings_open = true;
    settings_open_page(app, 6);
    feed(app, json);
    app->storage_max_age_days = 0;
    static const SDL_Keycode typed[] = {SDLK_3, SDLK_0, SDLK_0, SDLK_0};
    for (size_t i = 0U; i < SDL_arraysize(typed); ++i) settings_key(app, typed[i]);
    app->storage_free = 100000;
    settings_key(app, SDLK_RETURN);
    CHECK(app->storage_limit_mb == 3000);
    settings_key(app, SDLK_RIGHT);
    CHECK(app->storage_limit_mb == 5120);
    settings_key(app, SDLK_LEFT);
    CHECK(app->storage_limit_mb == 2048);
    app->last_request[0] = '\0';
    for (int i = 0; i < 4; ++i) settings_key(app, SDLK_DOWN);
    settings_key(app, SDLK_RETURN);
    CHECK(app->last_request[0] == '\0'); /* the first Enter only asks */
    settings_key(app, SDLK_UP);
    settings_key(app, SDLK_DOWN);
    settings_key(app, SDLK_RETURN);
    CHECK(app->last_request[0] == '\0');
    settings_key(app, SDLK_RETURN);
    CHECK(strstr(app->last_request, "optimizeStorage") != NULL && strstr(app->last_request, "fileTypeVideoNote") != NULL &&
          strstr(app->last_request, "fileTypePhoto\"") == NULL && strstr(app->last_request, "\"ttl\":0") != NULL);
    free_app(app);
}

static void test_review_findings(void)
{
    App *app = new_app();
    app->authenticated = true;
    app->my_user_id = 1;
    add_chat(app, 2, "hackers", group_type, 20);
    add_chat(app, 3, "news", channel_type, 10);
    find_chat(app, 2)->last_message_date = 50;
    find_chat(app, 3)->last_message_date = 90;
    app->active_chat_id = 2;
    app->message_count = 3U;
    for (size_t i = 0U; i < 3U; ++i) app->messages[i].id = 10 + (int64_t)i;

    /* The list stays as it was when a chat gets a message while the window is open. */
    selection_start(app, &app->messages[0]);
    selection_toggle(app, &app->messages[1]);
    selection_toggle(app, &app->messages[2]);
    forward_open_selection(app);
    forward_key(app, SDLK_DOWN); /* news */
    find_chat(app, 2)->last_message_date = 200;
    forward_key(app, SDLK_SPACE);
    CHECK(app->forward_ticked_count == 1U && forward_ticked(app, 3));

    /* A message deleted meanwhile isn't counted or sent; one only dropped from the cache still is. */
    feed(app, "{\"@type\":\"updateDeleteMessages\",\"chat_id\":2,\"message_ids\":[11],\"is_permanent\":true,\"from_cache\":false}");
    CHECK(app->forward_count == 2U && app->selection_count == 2U);
    feed(app, "{\"@type\":\"updateDeleteMessages\",\"chat_id\":2,\"message_ids\":[12],\"is_permanent\":false,\"from_cache\":true}");
    CHECK(app->forward_count == 2U);
    forward_close(app);
    selection_stop(app);

    /* Settings doesn't open over a window that would keep taking the keys. */
    app->picker_open = true;
    handle_key(app, SDLK_F1);
    CHECK(!app->settings_open);
    app->picker_open = false;
    selection_start(app, &app->messages[0]);
    activate_header(app, 0U); /* FORWARD… in the bar, for the mouse */
    CHECK(app->forward_open && app->forward_count == 1U);
    forward_close(app);
    activate_header(app, 1U);
    CHECK(!selecting(app));
    handle_key(app, SDLK_F1);
    CHECK(app->settings_open);

    /* Passing 256 MB on the way to another limit deletes nothing. */
    app->storage_limit_mb = 0;
    app->storage_known = true;
    app->storage_bytes[STORAGE_VIDEOS] = INT64_C(4) << 30;
    settings_open_page(app, 6);
    app->storage_checked_tick = 1U;
    app->storage_pending = false;
    app->last_request[0] = '\0';
    storage_step_limit(app, 1);
    CHECK(app->storage_limit_mb == 256);
    storage_frame(app);
    CHECK(app->last_request[0] == '\0');
    app->settings_open = false;
    storage_frame(app);
    CHECK(strstr(app->last_request, "getStorageStatistics") != NULL);

    /* Saving takes the original, not the smaller copy that's playing. */
    Message *video = &app->messages[0];
    video->media_kind = MEDIA_VIDEO;
    video->full_file_id = 70;
    app->video_open = true;
    app->video_message_id = video->id;
    app->video_file_id = 71;
    app->last_request[0] = '\0';
    viewer_save(app);
    CHECK(strstr(app->last_request, "downloadFile") != NULL && strstr(app->last_request, "\"file_id\":70") != NULL);
    app->video_open = false;
    free_app(app);
}

/* A looping file in which nothing can be decoded must fail, not spin for ever. */
static void test_undecodable_loop(void)
{
    char path[128];
    snprintf(path, sizeof(path), "/tmp/tinytg-broken-%llu.mp4", (unsigned long long)SDL_GetTicksNS());
    if (!make_test_video(path, 10)) { CHECK(false); return; }
    AVFormatContext *input = NULL;
    AVPacket *packet = av_packet_alloc();
    FILE *file = fopen(path, "r+b");
    CHECK(file != NULL && packet != NULL && avformat_open_input(&input, path, NULL, NULL) >= 0);
    while (file != NULL && input != NULL && av_read_frame(input, packet) >= 0) {
        if (packet->pos >= 0 && fseek(file, (long)packet->pos, SEEK_SET) == 0)
            for (int i = 0; i < packet->size; ++i) (void)fputc(0, file);
        av_packet_unref(packet);
    }
    if (file != NULL) fclose(file);
    avformat_close_input(&input);
    av_packet_free(&packet);
    Clip *clip = clip_open(path, CLIP_VIDEO, 32, true);
    for (int i = 0; i < 200 && !clip_failed(clip) && !clip_ended(clip); ++i) SDL_Delay(10);
    CHECK(clip_failed(clip) || clip_ended(clip));
    clip_close(clip);
    (void)remove(path);
}

static void test_motion(void)
{
    App *app = new_app();
    app->performance.motion = 2;
    app->my_user_id = 9;
    add_chat(app, 1, "Ana", "{\"@type\":\"chatTypePrivate\",\"user_id\":1}", 10);
    app->active_chat_id = 1;
    app->history_at_newest = true;

    const char *incoming = "{\"@type\":\"updateNewMessage\",\"message\":{\"@type\":\"message\",\"id\":%d,\"chat_id\":1,\"date\":3,"
        "\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":1},\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"hi\"}}}}";
    char json[512];
    const char *typing = "{\"@type\":\"updateChatAction\",\"chat_id\":1,\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":%d},"
        "\"action\":{\"@type\":\"%s\"}}";
    snprintf(json, sizeof(json), typing, 9, "chatActionTyping");
    feed(app, json);
    CHECK(!typing_in(app, 1)); /* that's you, on another device */
    snprintf(json, sizeof(json), typing, 1, "chatActionTyping");
    feed(app, json);
    CHECK(typing_in(app, 1) && !typing_in(app, 2));
    snprintf(json, sizeof(json), incoming, 20);
    feed(app, json);
    CHECK(!typing_in(app, 1)); /* the message is there, so the writing is over */
    app->motion_now = app_ticks();
    CHECK(motion_item(app, MOTION_ARRIVE, 20, 0U) < 1.0f);
    motion_message_renamed(app, 20, 21);
    CHECK(motion_item(app, MOTION_ARRIVE, 21, 0U) < 1.0f);
    app->motion_now += 1000U;
    CHECK(motion_item(app, MOTION_ARRIVE, 21, 0U) >= 1.0f);
    feed(app, "{\"@type\":\"updateChatReadInbox\",\"chat_id\":1,\"unread_count\":3}");
    app->motion_now = app_ticks();
    CHECK(motion_item(app, MOTION_BADGE, 1, 0U) < 1.0f);

    /* A highlight starts in place, glides to a new row and gets there. */
    app->frame_counter = 5U;
    CHECK(motion_slide(app, SLIDE_CHATS, 0, 2.0f) == 2.0f);
    ++app->frame_counter;
    CHECK(motion_slide(app, SLIDE_CHATS, 0, 6.0f) == 2.0f);
    ++app->frame_counter;
    app->motion_now += 60U;
    const float between = motion_slide(app, SLIDE_CHATS, 0, 6.0f);
    CHECK(between > 2.0f && between < 6.0f);
    ++app->frame_counter;
    app->motion_now += 200U;
    CHECK(motion_slide(app, SLIDE_CHATS, 0, 6.0f) == 6.0f);
    app->frame_counter += 9U;
    CHECK(motion_slide(app, SLIDE_CHATS, 0, 1.0f) == 1.0f);

    Message before = {.id = 21};
    Message after = {.id = 21, .reaction_count = 1U, .reaction_total = {1}, .reaction_chosen = {true}};
    copy_text(after.reaction_emoji[0], sizeof(after.reaction_emoji[0]), "x");
    app->performance.motion = 1;
    motion_reactions(app, &before, &after);
    app->motion_now = app_ticks();
    CHECK(motion_item(app, MOTION_REACTION, 21, 0U) < 1.0f && motion_find(app, MOTION_BURST, 21, 0U) == NULL);
    app->performance.motion = 2;
    app->reduced_motion = true;
    motion_reactions(app, &before, &after);
    CHECK(motion_item(app, MOTION_REACTION, 21, 0U) >= 1.0f && motion_find(app, MOTION_BURST, 21, 0U) == NULL);
    free_app(app);
}

static void test_forwarding(void)
{
    App *app = new_app();
    app->authenticated = true;
    app->my_user_id = 1;
    add_chat(app, 2, "hackers", group_type, 20);
    add_chat(app, 3, "news", channel_type, 10);
    find_chat(app, 2)->last_message_date = 50;
    find_chat(app, 3)->last_message_date = 90;
    app->active_chat_id = 2;
    app->message_count = 4U;
    for (size_t i = 0U; i < 4U; ++i) app->messages[i].id = 10 + (int64_t)i;
    app->messages[1].album_id = app->messages[2].album_id = 5;

    /* Picked newest first, sent in rising order; an album goes as a whole. */
    selection_start(app, &app->messages[3]);
    selection_toggle(app, &app->messages[2]);
    selection_toggle(app, &app->messages[0]);
    CHECK(selecting(app) && app->selection_count == 4U && app->selection_ids[0] == 10 && app->selection_ids[3] == 13);
    selection_toggle(app, &app->messages[2]);
    CHECK(app->selection_count == 2U);
    forward_open_selection(app);
    int64_t ids[8];
    CHECK(forward_chats(app, ids, 8U) == 3U && ids[0] == 1 && ids[1] == 3 && ids[2] == 2);
    forward_text(app, "HACK");
    CHECK(forward_chats(app, ids, 8U) == 1U && ids[0] == 2);
    forward_key(app, SDLK_SPACE);
    forward_text(app, " "); /* the same key press arrives as text too */
    CHECK(app->forward_ticked_count == 1U && strcmp(app->forward_query, "HACK") == 0);
    for (int i = 0; i < 4; ++i) forward_key(app, SDLK_BACKSPACE);
    forward_tick(app, 3);
    forward_toggle(app, FORWARD_CAPTIONS);
    CHECK(app->forward_hide_sender);
    forward_send(app); /* waits until Telegram says the messages may leave the chat */
    CHECK(app->forward_open && app->forward_queued && app->forward_pending == 0);
    char json[256];
    const char *check = "{\"@type\":\"messageProperties\",\"@extra\":\"fwdcheck:%u:%d\",\"can_be_forwarded\":%s}";
    snprintf(json, sizeof(json), check, app->forward_session, 10, "true");
    feed(app, json);
    snprintf(json, sizeof(json), check, app->forward_session, 13, "true");
    feed(app, json);
    CHECK(!app->forward_open && !selecting(app) && app->forward_pending == 2);
    CHECK(strstr(app->last_request, "\"message_ids\":[10,13]") != NULL && strstr(app->last_request, "\"send_copy\":true,\"remove_caption\":true") != NULL);
    feed(app, "{\"@type\":\"messages\",\"@extra\":\"forward:2:2\",\"messages\":[{\"id\":90},{\"id\":91}]}");
    CHECK(app->toast_count == 0U);
    feed(app, "{\"@type\":\"error\",\"@extra\":\"forward:3:2\",\"code\":400,\"message\":\"no rights\"}");
    CHECK(app->toast_count == 2U && strstr(app->toasts[0].text, "Forwarded to hackers") != NULL &&
          app->toasts[1].kind == TOAST_ERROR && strstr(app->toasts[1].text, "news: no rights") != NULL);

    /* A protected chat: nothing goes out, the comment included. */
    app->toast_count = 0U;
    forward_open_message(app, &app->messages[0]);
    copy_text(app->forward_comment, sizeof(app->forward_comment), "look");
    app->last_request[0] = '\0';
    forward_send(app);
    snprintf(json, sizeof(json), check, app->forward_session, 10, "false");
    feed(app, json);
    CHECK(!app->forward_open && app->last_request[0] == '\0' && app->toast_count == 1U && app->toasts[0].kind == TOAST_ERROR);

    /* The digit that chose FORWARD in the menu isn't also typed into the search. */
    app->messages[0].can_forward = true;
    app->message_action_open = true;
    app->action_message_id = 10;
    const char *label = "";
    size_t row = 0U;
    while (message_action_at(app, &app->messages[0], row, &label) != ACTION_FORWARD && row < 9U) ++row;
    handle_key(app, SDLK_1 + (SDL_Keycode)row);
    CHECK(app->forward_open && app->ignore_digit_text);
    free_app(app);
}

static void test_picker_preview(void)
{
    App *app = new_app();
    app->authenticated = true;
    app->active_chat_id = 1;
    app->picker_open = true;
    app->picker_tab = PICKER_STICKERS;
    app->picker_row = 2;
    app->picker_item_count = 3U;
    for (int i = 0; i < 3; ++i) app->picker_items[i].file_id = 70 + i;
    app->preview_before_send = 1;
    app->picker_index = 1U;
    picker_key(app, SDLK_RETURN);
    CHECK(app->picker_preview && app->picker_open && app->last_request[0] == '\0');
    picker_key(app, SDLK_ESCAPE);
    CHECK(!app->picker_preview && app->picker_open && app->picker_index == 1U);
    picker_key(app, SDLK_RETURN);
    picker_key(app, SDLK_RETURN);
    CHECK(!app->picker_open && strstr(app->last_request, "\"id\":71") != NULL);

    /* The number of moving items follows the setting; Reduced motion stops all of them. */
    app->performance.animated = 2;
    picker_animation_budget(app);
    CHECK(app->picker_animations_left == 2U);
    app->reduced_motion = true;
    picker_animation_budget(app);
    CHECK(app->picker_animations_left == 0U);
    free_app(app);
}

static void test_event_popups(void)
{
    App *app = new_app();
    app->authenticated = true;
    app->my_user_id = 1;
    app->fixed_now = 1000;
    for (size_t i = 0U; i < NOTIFY_EVENTS; ++i) app->notify_events[i] = 1;
    add_chat(app, 2, "hackers", group_type, 20);
    find_chat(app, 2)->mute_for = 100;
    /* Muted: only a mention gets through, even with message popups off. */
    feed(app, "{\"@type\":\"updateNewMessage\",\"message\":{\"id\":5,\"chat_id\":2,\"date\":1000,\"contains_unread_mention\":true,"
              "\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":5},\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"hey\"}}}}");
    CHECK(app->toast_count == 1U && app->toasts[0].event == NOTIFY_MENTIONS && app->toasts[0].message_id == 5);
    feed(app, "{\"@type\":\"updateNewMessage\",\"message\":{\"id\":6,\"chat_id\":2,\"date\":1000,"
              "\"content\":{\"@type\":\"messagePinMessage\",\"message_id\":3}}}");
    CHECK(app->toast_count == 1U);
    find_chat(app, 2)->mute_for = 0;
    feed(app, "{\"@type\":\"updateNewMessage\",\"message\":{\"id\":7,\"chat_id\":2,\"date\":1000,"
              "\"content\":{\"@type\":\"messagePinMessage\",\"message_id\":3}}}");
    CHECK(app->toast_count == 2U && app->toasts[0].event == NOTIFY_PINS && app->toasts[0].message_id == 3);
    app->toast_count = 0U;
    const char *reaction = "{\"@type\":\"updateMessageUnreadReactions\",\"chat_id\":2,\"message_id\":9,\"unread_reactions\":["
                           "{\"type\":{\"@type\":\"reactionTypeEmoji\",\"emoji\":\"X\"},\"sender_id\":{\"user_id\":5}}]}";
    feed(app, reaction);
    CHECK(app->toast_count == 1U && strstr(app->toasts[0].text, "Reacted X") != NULL);
    app->toast_count = 0U;
    app->notify_events[NOTIFY_REACTIONS] = 0;
    feed(app, reaction);
    CHECK(app->toast_count == 0U);
    feed(app, "{\"@type\":\"updateCall\",\"call\":{\"id\":1,\"user_id\":5,\"is_outgoing\":false,\"state\":{\"@type\":\"callStatePending\"}}}");
    CHECK(app->toast_count == 1U && strstr(app->toasts[0].text, "Incoming call") != NULL);
    feed(app, "{\"@type\":\"updateCall\",\"call\":{\"id\":1,\"user_id\":5,\"is_outgoing\":false,\"state\":{\"@type\":\"callStateDiscarded\","
              "\"reason\":{\"@type\":\"callDiscardReasonMissed\"}}}}");
    CHECK(app->toast_count == 1U && strcmp(app->toasts[0].text, "Missed call") == 0);
    app->toast_count = 0U;

    /* A failed message in any chat raises one popup that resends all of them. */
    for (int id = 41; id <= 42; ++id) {
        char json[400];
        snprintf(json, sizeof(json), "{\"@type\":\"updateMessageSendFailed\",\"old_message_id\":%d,\"message\":{\"id\":%d,\"chat_id\":2,"
                 "\"sending_state\":{\"@type\":\"messageSendingStateFailed\",\"can_retry\":true}},\"error\":{\"message\":\"no network\"}}", id - 30, id);
        feed(app, json);
    }
    CHECK(app->toast_count == 1U && app->toasts[0].count == 2 && app->toasts[0].retry_count == 2U && app->toasts[0].kind == TOAST_ERROR);
    notify_retry(app, 0U);
    CHECK(app->toast_count == 0U && strstr(app->last_request, "resendMessages") != NULL && strstr(app->last_request, "[42]") != NULL);

    notify_error(app, "one");
    notify_error(app, "two");
    CHECK(app->toast_count == 2U && app->status[0] == '\0');
    notify_frame(app, app->toasts[0].tick + 60000U);
    CHECK(app->toast_count == 0U);
    app->authenticated = false;
    notify_error(app, "bad code");
    CHECK(app->toast_count == 0U && strcmp(app->status, "bad code") == 0);
    free_app(app);
}

static void test_viewer_controls(void)
{
    char name[64];
    safe_file_name(name, sizeof(name), "../../.bashrc", "/x/file_1.txt");
    CHECK(strchr(name, '/') == NULL && name[0] != '.');
    safe_file_name(name, sizeof(name), NULL, "/x/photo_5.jpg");
    CHECK(strcmp(name, "photo_5.jpg") == 0);
    safe_file_name(name, sizeof(name), "clip", "/x/video.mp4");
    CHECK(strcmp(name, "clip.mp4") == 0);

    App *app = new_app();
    app->demo_mode = true;
    app->video_volume = 100;
    app->authenticated = true;
    app->video_open = true;
    video_key(app, SDLK_F);
    CHECK(app->viewer_fullscreen);
    video_key(app, SDLK_ESCAPE);
    CHECK(!app->viewer_fullscreen && app->video_open); /* the first Escape only leaves fullscreen */
    video_key(app, SDLK_DOWN);
    CHECK(app->video_volume == 90);
    video_key(app, SDLK_M);
    CHECK(app->video_muted);
    video_key(app, SDLK_UP);
    CHECK(!app->video_muted && app->video_volume == 100);
    CHECK(viewer_controls_visible(app, true));
    app->controls_tick = 0U;
    CHECK(viewer_controls_visible(app, false));
    app->video_seek_box = (Box){100.0f, 50.0f, 200.0f, 20.0f};
    app->mouse_press_pending = app->mouse_left_down = true;
    app->mouse_press_x = 110.0f;
    app->mouse_press_y = 60.0f;
    update_mouse_drag(app, 250.0f, 300.0f); /* off the bar vertically, still following */
    CHECK(app->video_dragging && app->video_drag_fraction > 0.74 && app->video_drag_fraction < 0.76);
    video_key(app, SDLK_ESCAPE);
    CHECK(!app->video_open);

    app->photo_viewer_open = true;
    app->viewer_zoom = 1.0f;
    app->viewer_fit = 0.25f;
    handle_key(app, SDLK_1);
    CHECK(app->viewer_zoom > 3.99f && app->viewer_zoom < 4.01f);
    handle_key(app, SDLK_R);
    CHECK(app->viewer_rotation == 1);
    handle_key(app, SDLK_0);
    CHECK(app->viewer_rotation == 0 && app->viewer_zoom < 1.01f);
    free_app(app);
}

static void test_thumbnails(void)
{
    App *app = new_app();
    add_chat(app, 1, "a", "{\"@type\":\"chatTypePrivate\",\"user_id\":7}", 9);
    open_chat_by_id(app, 1);
    history_page(app, app->history_generation, 0, 0);
    feed(app, "{\"@type\":\"updateNewMessage\",\"message\":{\"id\":5,\"chat_id\":1,\"date\":1,\"content\":{\"@type\":\"messageVideo\","
              "\"video\":{\"width\":640,\"height\":360,\"duration\":9,\"minithumbnail\":{\"width\":4,\"height\":4,\"data\":\"SGVsbG8gd29ybGQ=\"},"
              "\"thumbnail\":{\"format\":{\"@type\":\"thumbnailFormatMpeg4\"},\"file\":{\"id\":49}},\"video\":{\"id\":50,\"size\":9000}}}}}");
    const Message *video = find_message(app, 1, 5);
    CHECK(video != NULL && video->mini_size == 11U && memcmp(video->mini, "Hello world", 11U) == 0);
    CHECK(video != NULL && video->file_id == 0 && video->full_file_id == 50);

    SDL_Surface *surface = SDL_CreateSurface(64, 64, SDL_PIXELFORMAT_RGBA32);
    app->renderer = SDL_CreateSoftwareRenderer(surface);
    bool sharp = true;
    CHECK(media_card_texture(app, video, MEDIA_EDGE_CARD, &sharp) == NULL && !sharp); /* not a picture, and nothing downloaded */
    char path[128];
    snprintf(path, sizeof(path), "/tmp/tinytg-frame-%llu.mp4", (unsigned long long)SDL_GetTicksNS());
    snprintf(app->frames_path, sizeof(app->frames_path), "/tmp/tinytg-frames-%llu/", (unsigned long long)SDL_GetTicksNS());
    CHECK(make_test_video(path, 5));
    char json[512];
    snprintf(json, sizeof(json), "{\"@type\":\"updateFile\",\"file\":{\"id\":50,\"size\":9000,\"local\":{\"path\":\"%s\",\"is_downloading_completed\":true}}}", path);
    feed(app, json);
    SDL_Texture *frame = NULL;
    for (int i = 0; i < 400 && frame == NULL; ++i) {
        app->media_decodes = 0U;
        frame = media_card_texture(app, video, MEDIA_EDGE_CARD, &sharp);
        SDL_Delay(5);
    }
    CHECK(frame != NULL && sharp);
    int count = 0;
    char **saved = SDL_GlobDirectory(app->frames_path, "*.png", 0, &count);
    CHECK(count == 1);
    SDL_free(saved);
    media_clear_frames(app);
    saved = SDL_GlobDirectory(app->frames_path, "*.png", 0, &count);
    CHECK(count == 0);
    SDL_free(saved);
    (void)SDL_RemovePath(app->frames_path);
    remove(path);
    free_app(app);
    SDL_DestroySurface(surface);
}

static bool wait_frame(Clip *clip)
{
    for (int i = 0; i < 400 && !clip_has_frame(clip); ++i) SDL_Delay(5);
    return clip_has_frame(clip);
}

static void test_decoder_settings(void)
{
    char path[128];
    snprintf(path, sizeof(path), "/tmp/tinytg-perf-%llu.mp4", (unsigned long long)SDL_GetTicksNS());
    CHECK(make_test_video(path, 40));
    static const ClipSettings variants[] = {
        {HARDWARE_OFF, SHORTCUTS_ALWAYS, true, 1}, {HARDWARE_AUTO, SHORTCUTS_OFF, false, 0},
        {HARDWARE_VAAPI, SHORTCUTS_WHEN_BEHIND, true, 8}, {HARDWARE_VDPAU, SHORTCUTS_WHEN_BEHIND, true, 2}
    };
    for (size_t i = 0U; i < SDL_arraysize(variants); ++i) {
        clip_configure(&variants[i]);
        Clip *clip = clip_open(path, CLIP_VIDEO, 640, false);
        CHECK(!clip_failed(clip) && wait_frame(clip)); /* no usable device must fall back to software */
        clip_close(clip);
    }
    /* A clock far ahead: with dropping on, the decoder skips to it instead of showing every frame. */
    for (int drop = 0; drop < 2; ++drop) {
        const ClipSettings settings = {HARDWARE_OFF, SHORTCUTS_OFF, drop == 1, 1};
        clip_configure(&settings);
        Clip *clip = clip_open(path, CLIP_VIDEO, 640, false);
        for (int i = 0; i < 400 && !clip_ended(clip); ++i) {
            (void)clip_texture(clip, NULL, 100.0, NULL, NULL);
            SDL_Delay(2);
        }
        CHECK(clip_ended(clip));
        CHECK(drop == 1 ? clip_dropped(clip) > 20U : clip_dropped(clip) == 0U);
        clip_close(clip);
    }
    remove(path);
    /* Colours survive the trip through a YUV texture. */
    CHECK(make_test_video(path, 3));
    SDL_Surface *surface = SDL_CreateSurface(64, 64, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer *renderer = SDL_CreateSoftwareRenderer(surface);
    Clip *clip = clip_open(path, CLIP_VIDEO, 640, false);
    CHECK(wait_frame(clip));
    SDL_Texture *texture = clip_texture(clip, renderer, 0.0, NULL, NULL);
    CHECK(texture != NULL && texture->format == SDL_PIXELFORMAT_IYUV);
    SDL_Texture *again = clip_texture(clip, renderer, 0.2, NULL, NULL);
    CHECK(again == texture);
    clip_close(clip);
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
    remove(path);
    performance_configure(&(Performance){.hardware = HARDWARE_AUTO, .drop_late = true, .audio_buffer_ms = 100});
}

static void feed_message(App *app, int64_t chat, int64_t id, int64_t sender, const char *extra)
{
    char json[1024];
    snprintf(json, sizeof(json),
             "{\"@type\":\"updateNewMessage\",\"message\":{\"@type\":\"message\",\"id\":%lld,\"chat_id\":%lld,\"date\":1000,"
             "\"is_outgoing\":false,\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":%lld},"
             "\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"t%lld\"}}%s}}",
             (long long)id, (long long)chat, (long long)sender, (long long)id, extra ? extra : "");
    feed(app, json);
}

static void test_forum_topics(void)
{
    App *app = new_app();
    add_chat(app, 10, "forum", "{\"@type\":\"chatTypeSupergroup\",\"supergroup_id\":11,\"is_channel\":false}", 50);
    CHECK(!chat_is_forum(app, find_chat(app, 10)));
    feed(app, "{\"@type\":\"updateSupergroup\",\"supergroup\":{\"id\":11,\"is_forum\":true,\"status\":{\"@type\":\"chatMemberStatusMember\"}}}");
    CHECK(chat_is_forum(app, find_chat(app, 10)));
    open_chat_by_id(app, 10);
    CHECK(app->topics_open && app->topics_loading && strstr(app->last_request, "getForumTopics") != NULL &&
          strstr(app->last_request, "\"chat_id\":10") != NULL);
    char json[2048];
    snprintf(json, sizeof(json),
             "{\"@type\":\"forumTopics\",\"@extra\":\"topics:%d\",\"topics\":["
             "{\"info\":{\"forum_topic_id\":1,\"name\":\"General\",\"is_general\":true},\"unread_count\":0},"
             "{\"info\":{\"forum_topic_id\":20,\"name\":\"hardware\",\"icon\":{\"color\":16766590}},\"unread_count\":4,"
             "\"last_message\":{\"id\":90,\"date\":500,\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"a 486\"}}}}],"
             "\"next_offset_date\":500,\"next_offset_message_id\":90,\"next_offset_forum_topic_id\":20}", app->topics_generation);
    feed(app, json);
    CHECK(app->topic_count == 2U && !app->topics_loading && !app->topics_exhausted);
    CHECK(app->topics[0].general && app->topics[1].id == 20 && app->topics[1].unread == 4 &&
          app->topics[1].color == 16766590U && strcmp(app->topics[1].preview, "a 486") == 0);
    feed(app, "{\"@type\":\"forumTopics\",\"@extra\":\"topics:999\",\"topics\":[{\"info\":{\"forum_topic_id\":30,\"name\":\"stale\"}}]}");
    CHECK(app->topic_count == 2U);
    topics_key(app, SDLK_DOWN);
    CHECK(app->topic_selected == 1U && app->topics_loading && strstr(app->last_request, "\"offset_forum_topic_id\":20") != NULL);
    snprintf(json, sizeof(json), "{\"@type\":\"forumTopics\",\"@extra\":\"topics:%d\",\"topics\":[{\"info\":{\"forum_topic_id\":21,\"name\":\"releases\",\"is_closed\":true}}],"
             "\"next_offset_date\":0,\"next_offset_message_id\":0,\"next_offset_forum_topic_id\":0}", app->topics_generation);
    feed(app, json);
    CHECK(app->topic_count == 3U && app->topics[2].closed && app->topics_exhausted);
    topics_key(app, SDLK_RETURN);
    CHECK(app->thread_kind == THREAD_TOPIC && app->thread_id == 20 && !app->topics_open && app->topics[1].unread == 0);
    CHECK(strstr(app->last_request, "getForumTopicHistory") != NULL && strstr(app->last_request, "\"forum_topic_id\":20") != NULL);
    CHECK(strstr(thread_topic_json(app, 10), "messageTopicForum") != NULL && strstr(thread_topic_json(app, 10), "20") != NULL);
    CHECK(strcmp(thread_topic_json(app, 99), "\"topic_id\":null") == 0);
    history_page(app, app->history_generation, 0, 0);
    feed_message(app, 10, 101, 7, ",\"topic_id\":{\"@type\":\"messageTopicForum\",\"forum_topic_id\":20}");
    feed_message(app, 10, 102, 7, ",\"topic_id\":{\"@type\":\"messageTopicForum\",\"forum_topic_id\":22}");
    CHECK(find_message(app, 10, 101) != NULL && find_message(app, 10, 102) == NULL);
    copy_text(app->input, sizeof(app->input), "half a reply");
    send_text_message(app);
    CHECK(strstr(app->last_request, "sendMessage") != NULL && strstr(app->last_request, "\"forum_topic_id\":20") != NULL);
    copy_text(app->input, sizeof(app->input), "topic draft");
    CHECK(leave_thread(app));
    CHECK(app->topics_open && app->thread_kind == THREAD_NONE && app->input[0] == '\0' && app->topic_count == 3U);
    open_topic_row(app, 1U);
    CHECK(strcmp(app->input, "topic draft") == 0);
    app->input[0] = '\0';
    CHECK(leave_thread(app) && app->thread_draft_count == 0U);
    open_topic_row(app, 0U);
    feed_message(app, 10, 103, 7, NULL);
    CHECK(app->thread_general && find_message(app, 10, 103) != NULL);
    free_app(app);
}

static void test_comment_threads(void)
{
    App *app = new_app();
    add_chat(app, 11, "the wire", "{\"@type\":\"chatTypeSupergroup\",\"supergroup_id\":12,\"is_channel\":true}", 50);
    add_chat(app, 12, "the wire chat", "{\"@type\":\"chatTypeSupergroup\",\"supergroup_id\":13,\"is_channel\":false}", 40);
    open_chat_by_id(app, 11);
    CHECK(!app->topics_open && strstr(app->last_request, "getChatHistory") != NULL);
    char json[2048];
    snprintf(json, sizeof(json), "{\"@type\":\"messages\",\"@extra\":%lld,\"messages\":["
             "{\"@type\":\"message\",\"id\":702,\"chat_id\":11,\"date\":900,\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"post\"}},"
             "\"interaction_info\":{\"reply_info\":{\"reply_count\":3}}},"
             "{\"@type\":\"message\",\"id\":701,\"chat_id\":11,\"date\":800,\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"old\"}}}]}",
             (long long)app->history_generation);
    feed(app, json);
    Message *post = find_message(app, 11, 702);
    Message *plain = find_message(app, 11, 701);
    CHECK(post != NULL && plain != NULL && post->has_comments && post->reply_count == 3 && !plain->has_comments);
    if (post == NULL) { free_app(app); return; }
    const ChatLayout layout = current_layout(app);
    MessageGeometry with_comments;
    message_geometry(app, post, &layout, &with_comments);
    CHECK(with_comments.comments_height > 0.0f);
    bool listed = false;
    const char *label = "";
    for (size_t row = 0U; row < message_action_count(app, post); ++row)
        if (message_action_at(app, post, row, &label) == ACTION_COMMENTS) listed = true;
    CHECK(listed);
    feed(app, "{\"@type\":\"updateMessageInteractionInfo\",\"chat_id\":11,\"message_id\":702,\"interaction_info\":{\"reply_info\":{\"reply_count\":5}}}");
    CHECK(post->reply_count == 5);
    open_comments(app, post);
    CHECK(strstr(app->last_request, "getMessageThread") != NULL && strstr(app->last_request, "\"message_id\":702") != NULL);
    feed(app, "{\"@type\":\"error\",\"@extra\":\"thread:999\",\"code\":400,\"message\":\"stale\"}");
    CHECK(app->active_chat_id == 11);
    snprintf(json, sizeof(json), "{\"@type\":\"messageThreadInfo\",\"@extra\":\"thread:%d\",\"chat_id\":12,\"message_thread_id\":600,"
             "\"messages\":[{\"@type\":\"message\",\"id\":600,\"chat_id\":12,\"date\":900,\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"post\"}}}]}",
             app->thread_generation);
    feed(app, json);
    CHECK(app->active_chat_id == 12 && app->thread_kind == THREAD_COMMENTS && app->thread_id == 600 && app->message_count == 1U);
    CHECK(strcmp(app->thread_title, "the wire") == 0);
    CHECK(strstr(app->last_request, "getMessageThreadHistory") != NULL && strstr(app->last_request, "\"message_id\":600") != NULL);
    history_page(app, app->history_generation, 0, 0);
    feed_message(app, 12, 601, 7, ",\"topic_id\":{\"@type\":\"messageTopicThread\",\"message_thread_id\":600}");
    feed_message(app, 12, 650, 7, NULL);
    CHECK(find_message(app, 12, 601) != NULL && find_message(app, 12, 650) == NULL);
    Message *reply_target = find_message(app, 12, 601);
    CHECK(reply_target != NULL && !reply_target->has_comments);
    copy_text(app->input, sizeof(app->input), "nice");
    send_text_message(app);
    CHECK(strstr(app->last_request, "messageTopicThread") != NULL && strstr(app->last_request, "\"message_thread_id\":600") != NULL);
    char chat_draft_before[64];
    copy_text(chat_draft_before, sizeof(chat_draft_before), find_chat(app, 12)->draft);
    copy_text(app->input, sizeof(app->input), "thread only");
    CHECK(leave_thread(app));
    CHECK(app->active_chat_id == 11 && app->thread_kind == THREAD_NONE);
    CHECK(strcmp(find_chat(app, 12)->draft, chat_draft_before) == 0);
    free_app(app);
}

static void test_moderation(void)
{
    App *app = new_app();
    app->authenticated = true;
    app->my_user_id = 1;
    add_chat(app, 2, "hackers", "{\"@type\":\"chatTypeSupergroup\",\"supergroup_id\":5,\"is_channel\":false}", 50);
    open_chat_by_id(app, 2);
    char json[1024];
    snprintf(json, sizeof(json), "{\"@type\":\"messages\",\"@extra\":%lld,\"messages\":["
             "{\"@type\":\"message\",\"id\":31,\"chat_id\":2,\"date\":900,\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":7},"
             "\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"spam\"}}},"
             "{\"@type\":\"message\",\"id\":30,\"chat_id\":2,\"date\":800,\"is_outgoing\":true,\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":1},"
             "\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"mine\"}}}]}", (long long)app->history_generation);
    feed(app, json);
    Message *spam = find_message(app, 2, 31);
    Message *mine = find_message(app, 2, 30);
    CHECK(spam != NULL && mine != NULL && !can_moderate(app, spam));
    feed(app, "{\"@type\":\"updateSupergroup\",\"supergroup\":{\"id\":5,\"status\":{\"@type\":\"chatMemberStatusAdministrator\","
              "\"rights\":{\"can_restrict_members\":true,\"can_delete_messages\":false}}}}");
    CHECK(can_moderate(app, spam) && !can_moderate(app, mine));
    open_moderation_menu(app, spam, 10.0f, 10.0f);
    CHECK(app->chat_menu_open && app->chat_menu_mode == 1 && app->moderation_user_id == 7);
    Chat *chat = find_chat(app, 2);
    CHECK(chat_menu_count(app, chat) == 5U);
    const char *label = "";
    CHECK(chat_menu_action_at(app, chat, 0U, &label) == MOD_MUTE_HOUR && strcmp(label, "MUTE FOR 1 HOUR") == 0);
    execute_chat_menu_row(app, 0U);
    CHECK(!app->chat_menu_open && strstr(app->last_request, "setChatMemberStatus") != NULL &&
          strstr(app->last_request, "chatMemberStatusRestricted") != NULL && strstr(app->last_request, "\"user_id\":7") != NULL);
    open_moderation_menu(app, spam, 10.0f, 10.0f);
    size_t ban_row = 0U;
    for (size_t row = 0U; row < chat_menu_count(app, chat); ++row)
        if (chat_menu_action_at(app, chat, row, &label) == MOD_BAN) ban_row = row;
    const size_t requests_before = strlen(app->last_request);
    execute_chat_menu_row(app, ban_row);
    CHECK(app->leave_confirmation && app->confirm_moderation == MOD_BAN && strlen(app->last_request) == requests_before);
    confirm_leave_chat(app);
    CHECK(!app->leave_confirmation && strstr(app->last_request, "chatMemberStatusBanned") != NULL && app->active_chat_id == 2);
    feed(app, "{\"@type\":\"error\",\"@extra\":\"moderation\",\"code\":400,\"message\":\"CHAT_ADMIN_REQUIRED\"}");
    CHECK(app->toast_count == 1U && strstr(app->toasts[0].text, "CHAT_ADMIN_REQUIRED") != NULL);
    open_chat_menu(app, 2, 0.0f, 0.0f);
    CHECK(app->chat_menu_mode == 0 && chat_menu_action_at(app, chat, 0U, &label) != MOD_MUTE_HOUR);
    app->chat_menu_open = false;
    feed(app, "{\"@type\":\"updateBasicGroup\",\"basic_group\":{\"id\":8,\"status\":{\"@type\":\"chatMemberStatusCreator\"}}}");
    add_chat(app, 4, "tiny", "{\"@type\":\"chatTypeBasicGroup\",\"basic_group_id\":8}", 10);
    app->chat_menu_chat_id = 4;
    app->chat_menu_mode = 1;
    CHECK(chat_menu_count(app, find_chat(app, 4)) == 1U && chat_menu_action_at(app, find_chat(app, 4), 0U, &label) == MOD_REMOVE);
    free_app(app);
}

static void test_album_grouping(void)
{
    App *app = new_app();
    app->message_count = 6U;
    const int64_t albums[6] = {0, 9, 9, 9, 0, 4};
    for (size_t i = 0U; i < 6U; ++i) {
        app->messages[i].id = (int64_t)i + 1;
        app->messages[i].album_id = albums[i];
    }
    CHECK(!album_hidden(app, 0U) && album_hidden(app, 1U) && album_hidden(app, 2U) && !album_hidden(app, 3U));
    CHECK(album_lead(app, 1U) == 3U && album_first(app, 3U) == 1U && album_first(app, 0U) == 0U);
    CHECK(!album_hidden(app, 5U) && album_lead(app, 5U) == 5U);
    app->focused_message_id = 2;
    CHECK(focused_message_index(app) == 3U && app->focused_message_id == 4);
    app->message_count = 0U;
    free_app(app);
}

static Download *download_for(App *app, int file_id)
{
    for (size_t i = 0U; i < app->download_count; ++i)
        if (app->downloads[i].file_id == file_id) return &app->downloads[i];
    return NULL;
}

static void next_frame(App *app)
{
    media_frame_end(app);
    ++app->frame_counter;
}

static void test_download_states(void)
{
    App *app = new_app();
    app->frame_counter = 1000U;
    media_want(app, 5, MEDIA_PRIORITY_CARD);
    next_frame(app);
    CHECK(media_state(app, 5) == DOWNLOAD_ACTIVE);
    for (int i = 0; i < 200; ++i) next_frame(app);
    CHECK(media_state(app, 5) == DOWNLOAD_IDLE);
    for (int i = 0; i < 10; ++i) {
        media_want(app, 100 + i, MEDIA_PRIORITY_AVATAR);
    }
    next_frame(app);
    size_t active = 0U;
    for (int i = 0; i < 10; ++i) if (media_state(app, 100 + i) == DOWNLOAD_ACTIVE) ++active;
    CHECK(active == 4U);
    for (int i = 0; i < 200; ++i) next_frame(app);
    active = 0U;
    for (int i = 0; i < 10; ++i) if (media_state(app, 100 + i) == DOWNLOAD_ACTIVE) ++active;
    CHECK(active == 0U);
    media_want(app, 6, MEDIA_PRIORITY_CARD);
    next_frame(app);
    CHECK(media_state(app, 6) == DOWNLOAD_ACTIVE);
    media_download_error(app, 6);
    CHECK(media_state(app, 6) == DOWNLOAD_IDLE);
    Download *download = download_for(app, 6);
    CHECK(download != NULL && download->attempts == 1U && download->retry_tick > SDL_GetTicks());
    media_want(app, 6, MEDIA_PRIORITY_CARD);
    next_frame(app);
    CHECK(media_state(app, 6) == DOWNLOAD_IDLE);
    for (int attempt = 0; attempt < 2 && download != NULL; ++attempt) {
        download->retry_tick = 0U;
        media_want(app, 6, MEDIA_PRIORITY_CARD);
        next_frame(app);
        CHECK(media_state(app, 6) == DOWNLOAD_ACTIVE);
        media_download_error(app, 6);
    }
    CHECK(media_state(app, 6) == DOWNLOAD_FAILED);
    media_want(app, 6, MEDIA_PRIORITY_CARD);
    next_frame(app);
    CHECK(media_state(app, 6) == DOWNLOAD_FAILED);
    media_retry(app, 6);
    CHECK(media_state(app, 6) == DOWNLOAD_ACTIVE);
    for (int i = 0; i < 300; ++i) next_frame(app);
    CHECK(media_state(app, 6) == DOWNLOAD_ACTIVE);
    feed(app, "{\"@type\":\"updateFile\",\"file\":{\"id\":6,\"size\":100,\"local\":{\"path\":\"/tmp/x.jpg\","
              "\"is_downloading_completed\":true,\"is_downloading_active\":false,\"downloaded_prefix_size\":100}}}");
    CHECK(media_state(app, 6) == DOWNLOAD_DONE);
    CHECK(media_path(app, 6) != NULL && strcmp(media_path(app, 6), "/tmp/x.jpg") == 0);
    CHECK(media_progress(app, 6) == 1.0f);
    free_app(app);
}

static bool write_image(const char *path, int size)
{
    SDL_Surface *surface = SDL_CreateSurface(size, size, SDL_PIXELFORMAT_XRGB8888);
    if (surface == NULL) return false;
    (void)SDL_FillSurfaceRect(surface, NULL, SDL_MapSurfaceRGB(surface, 200, 120, 40));
    const bool saved = SDL_SaveBMP(surface, path);
    SDL_DestroySurface(surface);
    return saved;
}

static void test_texture_budget(void)
{
    App *app = new_app();
    SDL_Surface *target = SDL_CreateSurface(64, 64, SDL_PIXELFORMAT_XRGB8888);
    app->renderer = target != NULL ? SDL_CreateSoftwareRenderer(target) : NULL;
    CHECK(app->renderer != NULL);
    if (app->renderer == NULL) {
        SDL_DestroySurface(target);
        free_app(app);
        return;
    }
    const char *temp = getenv("TMPDIR");
    char path[512];
    snprintf(path, sizeof(path), "%s/tinytg-test-image.bmp", temp != NULL && temp[0] ? temp : "/tmp");
    CHECK(write_image(path, 800));
    app->media_budget = 4U * 1024U * 1024U;
    char json[768];
    for (int i = 0; i < 12; ++i) {
        snprintf(json, sizeof(json),
                 "{\"@type\":\"updateFile\",\"file\":{\"id\":%d,\"size\":1,\"local\":{\"path\":\"%s\","
                 "\"is_downloading_completed\":true,\"downloaded_prefix_size\":1}}}", 300 + i, path);
        feed(app, json);
    }
    float width = 0.0f;
    float height = 0.0f;
    SDL_Texture *avatar = media_texture(app, 300, MEDIA_EDGE_AVATAR, MEDIA_PRIORITY_AVATAR, &width, &height);
    CHECK(avatar != NULL);
    if (avatar != NULL) {
        float texture_w = 0.0f;
        float texture_h = 0.0f;
        (void)SDL_GetTextureSize(avatar, &texture_w, &texture_h);
        CHECK(texture_w == (float)MEDIA_EDGE_AVATAR && texture_h == (float)MEDIA_EDGE_AVATAR);
        CHECK(width == 800.0f && height == 800.0f);
    }
    next_frame(app);
    size_t peak = 0U;
    for (int frame = 0; frame < 60; ++frame) {
        const int first = 300 + frame % 12;
        const int second = 300 + (frame + 1) % 12;
        (void)media_texture(app, first, MEDIA_EDGE_CARD, MEDIA_PRIORITY_CARD, NULL, NULL);
        (void)media_texture(app, second, MEDIA_EDGE_CARD, MEDIA_PRIORITY_CARD, NULL, NULL);
        next_frame(app);
        if (app->media_bytes > peak) peak = app->media_bytes;
    }
    CHECK(peak <= app->media_budget);
    CHECK(app->media_count > 0U);
    SDL_Texture *card = media_texture(app, 305, MEDIA_EDGE_CARD, MEDIA_PRIORITY_CARD, NULL, NULL);
    CHECK(card != NULL);
    if (card != NULL) {
        float texture_w = 0.0f;
        (void)SDL_GetTextureSize(card, &texture_w, NULL);
        CHECK(texture_w == (float)MEDIA_EDGE_CARD);
    }
    feed(app, "{\"@type\":\"updateFile\",\"file\":{\"id\":399,\"size\":1,\"local\":{\"path\":\"/nonexistent/x.jpg\","
              "\"is_downloading_completed\":true,\"downloaded_prefix_size\":1}}}");
    CHECK(media_texture(app, 399, MEDIA_EDGE_CARD, MEDIA_PRIORITY_CARD, NULL, NULL) == NULL);
    CHECK(media_state(app, 399) != DOWNLOAD_DONE);
    (void)remove(path);
    free_app(app);
    SDL_DestroySurface(target);
}

static void test_send_formats(void)
{
    App *app = new_app();
    add_chat(app, 1, "chat", private_type, 100);
    open_chat_by_id(app, 1);
    send_media_file(app, "/tmp/a.jpg", 1, 1, "hi");
    CHECK(strstr(app->last_request, "\"photo\":{\"@type\":\"inputPhoto\",\"photo\":{\"@type\":\"inputFileLocal\"") != NULL);
    JsonValue *photo = json_parse(app->last_request);
    CHECK(photo != NULL);
    if (photo != NULL) json_destroy(photo);
    send_media_file(app, "/tmp/a.txt", 2, 1, "hi");
    CHECK(strstr(app->last_request, "\"document\":{\"@type\":\"inputDocument\",\"document\":{\"@type\":\"inputFileLocal\"") != NULL);
    JsonValue *file = json_parse(app->last_request);
    CHECK(file != NULL);
    if (file != NULL) json_destroy(file);
    free_app(app);
}

static void test_message_permissions(void)
{
    App *app = new_app();
    add_chat(app, 1, "chat", private_type, 100);
    open_chat_by_id(app, 1);
    history_page(app, app->history_generation, 50, 3);
    Message *message = find_message(app, 1, 50);
    CHECK(message != NULL && !message->can_reply && !message->can_forward);
    open_message_menu(app, 50, 0.0f, 0.0f);
    CHECK(strstr(app->last_request, "getMessageProperties") != NULL && strstr(app->last_request, "\"message_id\":50") != NULL);
    const char *label = "";
    app->menu_selection = 1U;
    const int chosen = message_action_at(app, message, 1U, &label);
    feed(app, "{\"@type\":\"messageProperties\",\"@extra\":\"props:1:50\",\"can_be_replied\":true,\"can_be_forwarded\":true,"
              "\"can_be_edited\":true,\"can_be_pinned\":true,\"can_be_deleted_only_for_self\":true,\"can_be_deleted_for_all_users\":true}");
    CHECK(message->can_reply && message->can_forward && message->can_edit && message->can_pin && message->can_delete && message->can_delete_all);
    CHECK(message_action_at(app, message, app->menu_selection, &label) == chosen);
    free_app(app);
}

static void test_history_fills(void)
{
    App *app = new_app();
    add_chat(app, 1, "saved", private_type, 100);
    open_chat_by_id(app, 1);
    history_page(app, app->history_generation, 0, 0);
    CHECK(!app->history_exhausted && app->history_loading);
    history_page(app, app->history_generation, 50, 1);
    CHECK(app->message_count == 1U && !app->history_exhausted && !app->history_loading);
    request_older_history(app);
    history_page(app, app->history_generation, 0, 0);
    CHECK(!app->history_exhausted && app->history_loading && app->history_older);
    CHECK(strstr(app->last_request, "\"from_message_id\":50") != NULL);
    history_page(app, app->history_generation, 49, 20);
    CHECK(app->message_count == 21U && !app->history_exhausted);
    for (int i = 0; i < 6 && !app->history_exhausted; ++i) {
        request_older_history(app);
        history_page(app, app->history_generation, 0, 0);
    }
    CHECK(app->history_exhausted && !app->history_loading);
    free_app(app);
}

static void test_reply_quotes(void)
{
    App *app = new_app();
    add_chat(app, 1, "chat", private_type, 100);
    add_chat(app, 9, "Elsewhere", private_type, 90);
    feed(app, "{\"@type\":\"updateUser\",\"user\":{\"id\":7,\"first_name\":\"Ann\",\"last_name\":\"\"}}");
    open_chat_by_id(app, 1);
    char line[1200];
    snprintf(line, sizeof(line), "{\"@type\":\"messages\",\"@extra\":%lld,\"messages\":["
             "{\"id\":62,\"chat_id\":1,\"date\":5,\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"c\"}},"
             "\"reply_to\":{\"@type\":\"messageReplyToMessage\",\"chat_id\":1,\"message_id\":5,\"quote\":{\"text\":{\"text\":\"picked words\"}}}},"
             "{\"id\":61,\"chat_id\":1,\"date\":5,\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"b\"}},"
             "\"reply_to\":{\"@type\":\"messageReplyToMessage\",\"chat_id\":1,\"message_id\":4}}]}",
             (long long)app->history_generation);
    feed(app, line);
    const Message *plain = find_message(app, 1, 61);
    const Message *quoted = find_message(app, 1, 62);
    CHECK(plain != NULL && strstr(plain->reply_text, "[message]") == NULL);
    CHECK(quoted != NULL && strcmp(quoted->reply_text, "picked words") == 0);
    CHECK(strstr(app->last_request, "getRepliedMessage") != NULL);
    feed(app, "{\"@type\":\"message\",\"@extra\":\"quote:1:61\",\"id\":4,\"chat_id\":1,\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":7},"
              "\"content\":{\"@type\":\"messageVoiceNote\",\"voice_note\":{\"duration\":3}}}");
    CHECK(strcmp(plain->reply_text, "Voice message") == 0 && strcmp(plain->reply_sender, "Ann") == 0);
    feed(app, "{\"@type\":\"error\",\"@extra\":\"quote:1:62\",\"code\":404,\"message\":\"Not Found\"}");
    CHECK(strcmp(quoted->reply_text, "picked words") == 0 && app->status[0] == '\0');
    free_app(app);
}

int main(void)
{
    if (!SDL_Init(0)) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 2;
    }
    test_chat_order();
    test_saved_messages();
    test_stale_history();
    test_unread_anchor();
    test_reading_position_restore();
    test_reply_jump_and_back();
    test_history_watchdog();
    test_send_formats();
    test_message_permissions();
    test_history_fills();
    test_reply_quotes();
    test_service_and_forward();
    test_text_entities();
    test_album_grouping();
    test_mute_and_chat_menu();
    test_leave_chat();
    test_folders();
    test_global_search();
    test_profiles();
    test_notifications();
    test_read_receipts();
    test_pixel_scrolling();
    test_composing();
    test_forum_topics();
    test_comment_threads();
    test_moderation();
    test_media_messages();
    test_media_decoders();
    test_performance();
    test_video_quality();
    test_storage();
    test_decoder_settings();
    test_thumbnails();
    test_viewer_controls();
    test_event_popups();
    test_picker_preview();
    test_forwarding();
    test_motion();
    test_review_findings();
    test_undecodable_loop();
    test_download_states();
    test_texture_budget();
    SDL_Quit();
    printf("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
