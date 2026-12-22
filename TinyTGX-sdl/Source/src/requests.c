#include "requests.h"
#include "notify.h"
#include "state.h"
#include "threads.h"

void send_request(App *app, const char *request)
{
    copy_text(app->last_request, sizeof(app->last_request), request);
    if (app->td == NULL) return;
    if (!td_client_send(app->td, request)) {
        notify_error(app, "Could not queue the Telegram request.");
    }
}

void view_message(App *app, int64_t chat_id, int64_t message_id, bool force_read)
{
    if (chat_id == 0 || message_id == 0) return;
    char request[192];
    snprintf(request, sizeof(request),
             "{\"@type\":\"viewMessages\",\"chat_id\":%lld,\"message_ids\":[%lld],\"source\":null,\"force_read\":%s}",
             (long long)chat_id, (long long)message_id, force_read ? "true" : "false");
    send_request(app, request);
}

void mark_message_viewed(App *app, int64_t chat_id, int64_t message_id)
{
    view_message(app, chat_id, message_id, false);
}

void request_more_chats(App *app, bool archive)
{
    if (archive) {
        if (app->archive_loading || app->archive_exhausted || app->chat_count >= MAX_CHATS) return;
        app->archive_loading = true;
    } else {
        if (app->chat_list_loading || app->chat_list_exhausted || app->chat_count >= MAX_CHATS) return;
        app->chat_list_loading = true;
    }
    char request[192];
    snprintf(request, sizeof(request),
        "{\"@type\":\"loadChats\",\"chat_list\":{\"@type\":\"chatList%s\"},\"limit\":100,\"@extra\":\"%s\"}",
        archive ? "Archive" : "Main", archive ? "chat_list_archive_load" : "chat_list_load");
    send_request(app, request);
}

void request_chat_list(App *app, bool archive)
{
    char request[160];
    snprintf(request, sizeof(request),
        "{\"@type\":\"getChats\",\"chat_list\":{\"@type\":\"chatList%s\"},\"limit\":100,\"@extra\":\"%s\"}",
        archive ? "Archive" : "Main", archive ? "chat_list_archive" : "chat_list_main");
    send_request(app, request);
}

void toggle_active_chat_pin(App *app)
{
    Chat *chat = find_chat(app, app->active_chat_id);
    if (chat == NULL || chat->archive_member) return;
    char request[192];
    snprintf(request, sizeof(request),
        "{\"@type\":\"toggleChatIsPinned\",\"chat_list\":{\"@type\":\"chatListMain\"},\"chat_id\":%lld,\"is_pinned\":%s}",
        (long long)chat->id, chat->main_pinned ? "false" : "true");
    send_request(app, request);
}

void move_active_chat_archive(App *app)
{
    if (app->active_chat_id == 0) return;
    remember_active_draft(app, true);
    Chat *chat = find_chat(app, app->active_chat_id);
    const bool archived = chat != NULL && chat->archive_member;
    char request[192];
    snprintf(request, sizeof(request),
        "{\"@type\":\"addChatToList\",\"chat_id\":%lld,\"chat_list\":{\"@type\":\"chatList%s\"}}",
        (long long)app->active_chat_id, archived ? "Main" : "Archive");
    send_request(app, request);
    char close_request[128];
    snprintf(close_request, sizeof(close_request), "{\"@type\":\"closeChat\",\"chat_id\":%lld}",
             (long long)app->active_chat_id);
    send_request(app, close_request);
    copy_text(app->status, sizeof(app->status), archived ? "Moving chat to Main…" : "Archiving chat…");
    app->active_chat_id = 0;
    ++app->history_generation;
}

void request_qr_login(App *app)
{
    if (app->qr_requested) return;
    app->qr_requested = true;
    send_request(app, "{\"@type\":\"requestQrCodeAuthentication\",\"other_user_ids\":[]}");
    app->input[0] = '\0';
    copy_text(app->status, sizeof(app->status), "Requesting Telegram QR code...");
}

static void send_history_request(App *app, const char *request)
{
    copy_text(app->history_request, sizeof(app->history_request), request);
    if (!app->history_repeating) app->history_empty_pages = 0U;
    app->history_loading = true;
    app->history_failed = false;
    app->history_attempts = 0U;
    app->history_request_tick = SDL_GetTicks();
    send_request(app, request);
}

void history_watchdog(App *app, Uint64 now)
{
    if (!app->history_loading || app->history_request[0] == '\0' || now - app->history_request_tick < 8000U) return;
    if (app->history_attempts == 0U) {
        app->history_attempts = 1U;
        app->history_request_tick = now;
        send_request(app, app->history_request);
        return;
    }
    app->history_loading = false;
    app->history_failed = true;
}

bool repeat_empty_history(App *app)
{
    const Chat *chat = find_chat(app, app->active_chat_id);
    const unsigned limit = chat != NULL && chat->last_message_id != 0 && app->message_count == 0U ? 4U : 2U;
    if (++app->history_empty_pages >= limit || app->message_count >= MAX_MESSAGES) return false;
    app->history_repeating = true;
    if (app->history_older) {
        app->history_older = false;
        request_older_history(app);
    } else request_chat_history(app, app->active_chat_id);
    app->history_repeating = false;
    return true;
}

void fill_history(App *app)
{
    if (app->demo_mode || app->history_failed || app->history_jump_pending || app->message_count >= MAX_MESSAGES) return;
    request_older_history(app);
}

void request_message_properties(App *app, int64_t message_id)
{
    char request[224];
    snprintf(request, sizeof(request), "{\"@type\":\"getMessageProperties\",\"chat_id\":%lld,\"message_id\":%lld,\"@extra\":\"props:%lld:%lld\"}",
             (long long)app->active_chat_id, (long long)message_id, (long long)app->active_chat_id, (long long)message_id);
    send_request(app, request);
}

void retry_history(App *app)
{
    if (app->active_chat_id == 0 || app->history_request[0] == '\0' || app->history_loading) return;
    char request[sizeof(app->history_request)];
    copy_text(request, sizeof(request), app->history_request);
    send_history_request(app, request);
}

void request_chat_history(App *app, int64_t chat_id)
{
    ++app->history_generation;
    app->history_older = false;
    app->history_newer = false;
    app->history_jump_pending = false;
    app->history_at_newest = true;
    app->history_anchor_id = 0;
    (void)chat_id;
    char request[320];
    format_history_request(app, request, sizeof(request), 0, 0);
    send_history_request(app, request);
}

void request_older_history(App *app)
{
    if (app->active_chat_id == 0 || app->oldest_message_id == 0 ||
        app->history_loading || app->history_exhausted) return;
    char request[320];
    ++app->history_generation;
    format_history_request(app, request, sizeof(request), app->oldest_message_id, 0);
    app->history_older = true;
    app->history_newer = false;
    app->history_jump_pending = false;
    send_history_request(app, request);
}

char *quote_json_text(const char *text)
{
    const size_t length = strlen(text);
    char *quoted = malloc(length * 6U + 3U);
    if (quoted == NULL) return NULL;
    size_t out = 0U;
    quoted[out++] = '"';
    for (size_t i = 0U; i < length; ++i) {
        const unsigned char c = (unsigned char)text[i];
        if (c == '"' || c == '\\') {
            quoted[out++] = '\\';
            quoted[out++] = (char)c;
        } else if (c == '\n') {
            quoted[out++] = '\\';
            quoted[out++] = 'n';
        } else if (c == '\r') {
            quoted[out++] = '\\';
            quoted[out++] = 'r';
        } else if (c == '\t') {
            quoted[out++] = '\\';
            quoted[out++] = 't';
        } else if (c < 0x20U) {
            const int written = snprintf(quoted + out, 7U, "\\u%04x", (unsigned)c);
            if (written < 0) { free(quoted); return NULL; }
            out += (size_t)written;
        } else quoted[out++] = (char)c;
    }
    quoted[out++] = '"';
    quoted[out] = '\0';
    return quoted;
}

void send_media_file(App *app, const char *path, int kind, int64_t chat_id,
                            const char *caption_text)
{
    if (chat_id == 0 || path == NULL || path[0] == '\0') return;
    char *file = quote_json_text(path);
    char *caption = quote_json_text(caption_text != NULL ? caption_text : "");
    if (file == NULL || caption == NULL) {
        free(file);
        free(caption);
        return;
    }
    const size_t capacity = strlen(file) + strlen(caption) + 512U;
    char *request = malloc(capacity);
    if (request == NULL) {
        free(file);
        free(caption);
        return;
    }
    if (kind == 1) {
        snprintf(request, capacity,
            "{\"@type\":\"sendMessage\",\"chat_id\":%lld,%s,\"input_message_content\":{"
            "\"@type\":\"inputMessagePhoto\",\"photo\":{\"@type\":\"inputPhoto\",\"photo\":{\"@type\":\"inputFileLocal\",\"path\":%s},"
            "\"thumbnail\":null,\"video\":null,\"added_sticker_file_ids\":[],\"width\":0,\"height\":0},"
            "\"caption\":{\"@type\":\"formattedText\",\"text\":%s,\"entities\":[]},"
            "\"show_caption_above_media\":false,\"self_destruct_type\":null,\"has_spoiler\":false}}",
            (long long)chat_id, thread_topic_json(app, chat_id), file, caption);
    } else {
        snprintf(request, capacity,
            "{\"@type\":\"sendMessage\",\"chat_id\":%lld,%s,\"input_message_content\":{"
            "\"@type\":\"inputMessageDocument\",\"document\":{\"@type\":\"inputDocument\",\"document\":{\"@type\":\"inputFileLocal\",\"path\":%s},"
            "\"thumbnail\":null,\"disable_content_type_detection\":false},"
            "\"caption\":{\"@type\":\"formattedText\",\"text\":%s,\"entities\":[]}}}",
            (long long)chat_id, thread_topic_json(app, chat_id), file, caption);
    }
    send_request(app, request);
    if (app->active_chat_id == chat_id) {
        app->input[0] = '\0';
        remember_active_draft(app, true);
    }
    free(request);
    free(file);
    free(caption);
}

void open_media_path(const char *path)
{
    if (path == NULL || path[0] != '/') return;
    const size_t capacity = strlen(path) * 3U + 8U;
    char *uri = malloc(capacity);
    if (uri == NULL) return;
    size_t out = 0U;
    memcpy(uri, "file://", 7U);
    out = 7U;
    static const char hex[] = "0123456789ABCDEF";
    for (const unsigned char *p = (const unsigned char *)path; *p != 0U; ++p) {
        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
            (*p >= '0' && *p <= '9') || *p == '/' || *p == '-' || *p == '_' || *p == '.') {
            uri[out++] = (char)*p;
        } else {
            uri[out++] = '%';
            uri[out++] = hex[*p >> 4U];
            uri[out++] = hex[*p & 15U];
        }
    }
    uri[out] = '\0';
    (void)SDL_OpenURL(uri);
    free(uri);
}

void request_message_search(App *app, bool append)
{
    if (app->active_chat_id == 0 || app->message_query[0] == '\0' || app->message_search_loading) return;
    char *query = quote_json_text(app->message_query);
    if (query == NULL) return;
    if (!append) {
        app->search_result_count = 0U;
        app->search_result_offset = 0U;
        app->search_total_count = -1;
        app->search_next_from_id = 0;
    } else if (app->search_next_from_id == 0) {
        free(query);
        return;
    } else app->search_result_offset = app->search_result_count;
    char request[2048];
    snprintf(request, sizeof(request),
             "{\"@type\":\"searchChatMessages\",\"chat_id\":%lld,\"query\":%s,\"from_message_id\":%lld,\"offset\":0,\"limit\":40,\"filter\":null,\"@extra\":%lld}",
             (long long)app->active_chat_id, query,
             (long long)(append ? app->search_next_from_id : 0), (long long)-(++app->search_generation));
    free(query);
    app->message_search_loading = true;
    send_request(app, request);
}

void request_history_around(App *app, int64_t message_id, int64_t focus_id)
{
    if (app->active_chat_id == 0 || message_id == 0) return;
    app->message_count = 0U;
    set_message_scroll(app, 0U);
    app->oldest_message_id = 0;
    app->history_loading = true;
    app->history_older = false;
    app->history_newer = false;
    app->history_exhausted = false;
    app->history_jump_pending = true;
    app->history_at_newest = false;
    app->history_anchor_id = focus_id;
    char request[320];
    ++app->history_generation;
    format_history_request(app, request, sizeof(request), message_id, -20);
    send_history_request(app, request);
}

void reload_latest_history(App *app)
{
    if (app->active_chat_id == 0) return;
    app->message_count = 0U;
    set_message_scroll(app, 0U);
    app->oldest_message_id = 0;
    app->history_exhausted = false;
    app->focused_message_id = 0;
    request_chat_history(app, app->active_chat_id);
}

void request_newer_history(App *app)
{
    if (app->active_chat_id == 0 || app->message_count == 0U || app->history_at_newest || app->history_loading) return;
    char request[320];
    ++app->history_generation;
    format_history_request(app, request, sizeof(request), app->messages[app->message_count - 1U].id, -40);
    app->history_newer = true;
    app->history_older = false;
    app->history_jump_pending = false;
    send_history_request(app, request);
}

void jump_to_search_result(App *app, int64_t message_id)
{
    if (app->active_chat_id == 0) return;
    app->message_search_open = false;
    app->message_search_focused = false;
    app->message_query[0] = '\0';
    app->search_result_count = 0U;
    app->search_result_offset = 0U;
    request_history_around(app, message_id, message_id);
}
