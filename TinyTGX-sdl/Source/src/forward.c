#include "forward.h"
#include "layout.h"
#include "media.h"
#include "notify.h"
#include "requests.h"
#include "state.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Recent {
    int64_t id;
    int64_t date;
} Recent;

bool selecting(const App *app)
{
    return app->selection_chat_id != 0 && app->selection_chat_id == app->active_chat_id;
}

bool selection_has(const App *app, int64_t message_id)
{
    for (size_t i = 0U; i < app->selection_count; ++i) if (app->selection_ids[i] == message_id) return true;
    return false;
}

/* An album counts as one thing on screen, so all of it goes along. */
static size_t whole_message(const App *app, const Message *message, int64_t *ids, size_t capacity)
{
    size_t first = 0U;
    size_t last = 0U;
    for (size_t i = 0U; i < app->message_count; ++i) if (&app->messages[i] == message) { first = last = i; break; }
    if (message->album_id != 0 && !album_hidden(app, last)) first = album_first(app, last);
    size_t count = 0U;
    for (size_t i = first; i <= last && count < capacity; ++i) ids[count++] = app->messages[i].id;
    return count;
}

void selection_toggle(App *app, const Message *message)
{
    if (message == NULL || message->service || message->send_pending || message->send_failed) return;
    int64_t ids[16];
    const size_t count = whole_message(app, message, ids, SDL_arraysize(ids));
    const bool remove = selection_has(app, message->id);
    for (size_t k = 0U; k < count; ++k) {
        size_t place = 0U;
        while (place < app->selection_count && app->selection_ids[place] < ids[k]) ++place;
        const bool present = place < app->selection_count && app->selection_ids[place] == ids[k];
        if (remove && present) {
            memmove(&app->selection_ids[place], &app->selection_ids[place + 1U],
                    (app->selection_count - place - 1U) * sizeof(app->selection_ids[0]));
            --app->selection_count;
        } else if (!remove && !present && app->selection_count < MAX_FORWARD_MESSAGES) {
            /* Kept in order: Telegram only accepts ids that go up. */
            memmove(&app->selection_ids[place + 1U], &app->selection_ids[place],
                    (app->selection_count - place) * sizeof(app->selection_ids[0]));
            app->selection_ids[place] = ids[k];
            ++app->selection_count;
        }
    }
}

void selection_start(App *app, const Message *message)
{
    app->selection_chat_id = app->active_chat_id;
    app->selection_count = 0U;
    selection_toggle(app, message);
}

void selection_stop(App *app)
{
    app->selection_chat_id = 0;
    app->selection_count = 0U;
}

static int newest_first(const void *left, const void *right)
{
    const Recent *a = left;
    const Recent *b = right;
    if (a->date != b->date) return a->date < b->date ? 1 : -1;
    return a->id < b->id ? 1 : (a->id > b->id ? -1 : 0);
}

static void remove_id(int64_t *ids, size_t *count, int64_t id)
{
    for (size_t i = 0U; i < *count; ++i) {
        if (ids[i] != id) continue;
        memmove(&ids[i], &ids[i + 1U], (*count - i - 1U) * sizeof(ids[0]));
        --*count;
        return;
    }
}

static void fix_order(App *app)
{
    static Recent found[MAX_CHATS];
    size_t total = 0U;
    app->forward_order_count = 0U;
    /* The chat with yourself has your own user id, whether or not it's loaded yet. */
    if (app->my_user_id != 0) app->forward_order[app->forward_order_count++] = app->my_user_id;
    for (size_t i = 0U; i < app->chat_count; ++i) {
        const Chat *chat = &app->chats[i];
        const bool listed = chat->main_member || chat->archive_member || chat->main_order != 0 || chat->archive_order != 0;
        if (!listed || chat->title[0] == '\0' || (app->my_user_id != 0 && chat->private_user_id == app->my_user_id)) continue;
        found[total++] = (Recent){chat->id, chat->last_message_date};
    }
    qsort(found, total, sizeof(found[0]), newest_first);
    for (size_t i = 0U; i < total; ++i) app->forward_order[app->forward_order_count++] = found[i].id;
}

/* Asked before anything is sent: a comment must not go out alone when the messages may not leave the chat. */
static void check_messages(App *app)
{
    app->forward_total = app->forward_unchecked = app->forward_count;
    app->forward_queued = false;
    ++app->forward_session;
    for (size_t i = 0U; i < app->forward_count; ++i) {
        char request[224];
        snprintf(request, sizeof(request), "{\"@type\":\"getMessageProperties\",\"chat_id\":%lld,\"message_id\":%lld,\"@extra\":\"fwdcheck:%u:%lld\"}",
                 (long long)app->forward_from_chat, (long long)app->forward_ids[i], app->forward_session, (long long)app->forward_ids[i]);
        send_request(app, request);
    }
}

static void open_window(App *app)
{
    app->forward_from_chat = app->active_chat_id;
    app->forward_query[0] = '\0';
    app->forward_comment[0] = '\0';
    app->forward_focus = FORWARD_LIST;
    app->forward_selected = 0U;
    app->forward_scroll = 0U;
    app->forward_ticked_count = 0U;
    app->forward_hide_sender = false;
    app->forward_hide_captions = false;
    app->forward_open = true;
    fix_order(app);
    check_messages(app);
}

void forward_open_message(App *app, const Message *message)
{
    app->forward_count = whole_message(app, message, app->forward_ids, MAX_FORWARD_MESSAGES);
    app->forward_from_selection = false;
    if (app->forward_count > 0U) open_window(app);
}

void forward_open_selection(App *app)
{
    if (app->selection_count == 0U) return;
    memcpy(app->forward_ids, app->selection_ids, app->selection_count * sizeof(app->forward_ids[0]));
    app->forward_count = app->selection_count;
    app->forward_from_selection = true;
    open_window(app);
}

void forward_close(App *app)
{
    app->forward_open = false;
    app->forward_queued = false;
}

size_t forward_chats(const App *app, int64_t *ids, size_t capacity)
{
    size_t count = 0U;
    for (size_t i = 0U; i < app->forward_order_count && count < capacity; ++i)
        if (contains_casefold(forward_chat_name(app, app->forward_order[i]), app->forward_query)) ids[count++] = app->forward_order[i];
    return count;
}

const char *forward_chat_name(const App *app, int64_t chat_id)
{
    if (app->my_user_id != 0 && chat_id == app->my_user_id) return "Saved Messages";
    for (size_t i = 0U; i < app->chat_count; ++i)
        if (app->chats[i].id == chat_id && app->chats[i].title[0] != '\0') return app->chats[i].title;
    return "a chat";
}

bool forward_ticked(const App *app, int64_t chat_id)
{
    for (size_t i = 0U; i < app->forward_ticked_count; ++i) if (app->forward_targets[i] == chat_id) return true;
    return false;
}

void forward_tick(App *app, int64_t chat_id)
{
    for (size_t i = 0U; i < app->forward_ticked_count; ++i) {
        if (app->forward_targets[i] != chat_id) continue;
        app->forward_targets[i] = app->forward_targets[--app->forward_ticked_count];
        return;
    }
    if (app->forward_ticked_count < MAX_FORWARD_CHATS) app->forward_targets[app->forward_ticked_count++] = chat_id;
    else notify_info(app, "That's the limit", "You can forward to 20 chats at once.");
}

void forward_toggle(App *app, int option)
{
    if (option == FORWARD_SENDER) {
        app->forward_hide_sender = !app->forward_hide_sender;
        if (!app->forward_hide_sender) app->forward_hide_captions = false;
    } else if (option == FORWARD_CAPTIONS) {
        app->forward_hide_captions = !app->forward_hide_captions;
        /* Telegram can only drop captions from copies, and copies don't name the sender. */
        if (app->forward_hide_captions) app->forward_hide_sender = true;
    }
}

static void forward_to(App *app, int64_t chat_id, const char *comment)
{
    char request[MAX_FORWARD_MESSAGES * 22 + 400];
    if (chat_id == app->my_user_id && find_chat(app, chat_id) == NULL) {
        snprintf(request, sizeof(request), "{\"@type\":\"createPrivateChat\",\"user_id\":%lld,\"force\":false}", (long long)chat_id);
        send_request(app, request);
    }
    if (comment != NULL) {
        const size_t capacity = strlen(comment) + 320U;
        char *message = malloc(capacity);
        if (message != NULL) {
            snprintf(message, capacity, "{\"@type\":\"sendMessage\",\"chat_id\":%lld,\"input_message_content\":{\"@type\":\"inputMessageText\","
                     "\"text\":{\"@type\":\"formattedText\",\"text\":%s,\"entities\":[]}}}", (long long)chat_id, comment);
            send_request(app, message);
            free(message);
        }
    }
    size_t used = (size_t)snprintf(request, sizeof(request),
        "{\"@type\":\"forwardMessages\",\"@extra\":\"forward:%lld:%zu\",\"chat_id\":%lld,\"topic_id\":null,\"from_chat_id\":%lld,\"message_ids\":[",
        (long long)chat_id, app->forward_count, (long long)chat_id, (long long)app->forward_from_chat);
    for (size_t i = 0U; i < app->forward_count; ++i)
        used += (size_t)snprintf(request + used, sizeof(request) - used, "%s%lld", i > 0U ? "," : "", (long long)app->forward_ids[i]);
    snprintf(request + used, sizeof(request) - used, "],\"options\":null,\"send_copy\":%s,\"remove_caption\":%s}",
             app->forward_hide_sender ? "true" : "false", app->forward_hide_captions ? "true" : "false");
    send_request(app, request);
}

void forward_send(App *app)
{
    if (app->forward_ticked_count == 0U) {
        int64_t ids[MAX_CHATS + 1];
        const size_t count = forward_chats(app, ids, SDL_arraysize(ids));
        if (app->forward_selected >= count) return;
        forward_tick(app, ids[app->forward_selected]);
    }
    if (app->forward_unchecked > 0U) {
        app->forward_queued = true;
        return;
    }
    if (app->forward_count == 0U) return;
    char *comment = app->forward_comment[0] != '\0' ? quote_json_text(app->forward_comment) : NULL;
    if (app->forward_pending == 0) {
        app->forward_done = 0;
        app->forward_partial = false;
    }
    if (app->forward_count < app->forward_total) app->forward_partial = true;
    app->forward_pending += (int)app->forward_ticked_count;
    app->forward_last_chat = app->forward_targets[0];
    for (size_t i = 0U; i < app->forward_ticked_count; ++i) forward_to(app, app->forward_targets[i], comment);
    free(comment);
    forward_close(app);
    if (app->forward_from_selection) selection_stop(app);
}

static void message_checked(App *app, int64_t message_id, bool allowed)
{
    if (app->forward_unchecked > 0U) --app->forward_unchecked;
    if (!allowed) remove_id(app->forward_ids, &app->forward_count, message_id);
    if (app->forward_unchecked > 0U) return;
    if (app->forward_count == 0U) {
        forward_close(app);
        notify_error(app, "This can't be forwarded. The chat may not allow it, or the message is gone.");
    } else if (app->forward_queued) {
        forward_send(app);
    } else if (app->forward_count < app->forward_total) {
        char text[120];
        snprintf(text, sizeof(text), "%zu of %zu messages can't be forwarded and are left out.",
                 app->forward_total - app->forward_count, app->forward_total);
        notify_info(app, "Not all of them", text);
    }
}

void forward_messages_deleted(App *app, int64_t chat_id, const JsonValue *ids)
{
    for (size_t i = 0U; i < json_count(ids); ++i) {
        const int64_t id = json_integer(json_at(ids, i), 0);
        if (chat_id == app->selection_chat_id) remove_id(app->selection_ids, &app->selection_count, id);
        if (chat_id == app->forward_from_chat) remove_id(app->forward_ids, &app->forward_count, id);
    }
    if (chat_id == app->selection_chat_id && app->selection_count == 0U) selection_stop(app);
    if (app->forward_open && app->forward_count == 0U) {
        forward_close(app);
        notify_error(app, "The message was deleted, so there is nothing to forward.");
    }
}

bool forward_response(App *app, const JsonValue *root, const char *type)
{
    const char *extra = json_string(json_get(root, "@extra"));
    if (extra != NULL && strncmp(extra, "fwdcheck:", 9U) == 0) {
        char *end = NULL;
        const unsigned long session = strtoul(extra + 9, &end, 10);
        if (app->forward_open && session == app->forward_session && *end == ':')
            message_checked(app, strtoll(end + 1, NULL, 10), json_true(json_get(root, "can_be_forwarded")));
        return true;
    }
    if (extra == NULL || strncmp(extra, "forward:", 8U) != 0) return false;
    char *rest = NULL;
    const int64_t chat_id = strtoll(extra + 8, &rest, 10);
    const size_t wanted = *rest == ':' ? (size_t)strtoul(rest + 1, NULL, 10) : 0U;
    const JsonValue *messages = json_get(root, "messages");
    size_t arrived = 0U;
    for (size_t i = 0U; i < json_count(messages); ++i) if (json_integer(json_get(json_at(messages, i), "id"), 0) != 0) ++arrived;
    if (app->forward_pending > 0) --app->forward_pending;
    if (strcmp(type, "messages") == 0 && arrived > 0U) {
        ++app->forward_done;
        if (arrived < wanted) app->forward_partial = true;
        app->forward_last_chat = chat_id;
    } else {
        const char *reason = json_string(json_get(root, "message"));
        char text[220];
        snprintf(text, sizeof(text), "Couldn't forward to %.80s%s%.110s", forward_chat_name(app, chat_id), reason != NULL ? ": " : ".",
                 reason != NULL ? reason : "");
        notify_error(app, text);
    }
    if (app->forward_pending == 0 && app->forward_done > 0) {
        char text[200];
        if (app->forward_done == 1) snprintf(text, sizeof(text), "Forwarded to %.120s.", forward_chat_name(app, app->forward_last_chat));
        else snprintf(text, sizeof(text), "Forwarded to %d chats.", app->forward_done);
        if (app->forward_partial) {
            const size_t used = strlen(text);
            snprintf(text + used, sizeof(text) - used, " Some messages were left out.");
        }
        notify_info(app, app->forward_partial ? "Partly done" : "Done", text);
        app->forward_done = 0;
    }
    return true;
}

static void erase_last(char *text)
{
    size_t length = strlen(text);
    if (length == 0U) return;
    do --length; while (length > 0U && ((unsigned char)text[length] & 0xC0U) == 0x80U);
    text[length] = '\0';
}

void forward_text(App *app, const char *text)
{
    const bool comment = app->forward_focus == FORWARD_COMMENT;
    if (!comment && (app->forward_focus != FORWARD_LIST || strcmp(text, " ") == 0)) return;
    char *field = comment ? app->forward_comment : app->forward_query;
    const size_t capacity = comment ? sizeof(app->forward_comment) : sizeof(app->forward_query);
    if (strlen(field) + strlen(text) >= capacity) return;
    memcpy(field + strlen(field), text, strlen(text) + 1U);
    if (!comment) app->forward_selected = app->forward_scroll = 0U;
}

void forward_key(App *app, SDL_Keycode key)
{
    const bool enter = key == SDLK_RETURN || key == SDLK_KP_ENTER;
    if (key == SDLK_ESCAPE) { forward_close(app); return; }
    if (key == SDLK_TAB) { app->forward_focus = (app->forward_focus + 1) % FORWARD_FOCUS_COUNT; return; }
    if (app->forward_focus == FORWARD_LIST) {
        int64_t ids[MAX_CHATS + 1];
        const size_t count = forward_chats(app, ids, SDL_arraysize(ids));
        const size_t page = SDL_max(app->forward_rows, 1U);
        if (app->forward_selected >= count) app->forward_selected = count > 0U ? count - 1U : 0U;
        if (enter) forward_send(app);
        else if (key == SDLK_SPACE && count > 0U) forward_tick(app, ids[app->forward_selected]);
        else if (key == SDLK_BACKSPACE) { erase_last(app->forward_query); app->forward_selected = 0U; }
        else if (key == SDLK_UP && app->forward_selected > 0U) --app->forward_selected;
        else if (key == SDLK_DOWN && app->forward_selected + 1U < count) ++app->forward_selected;
        else if (key == SDLK_PAGEUP) app->forward_selected = app->forward_selected > page ? app->forward_selected - page : 0U;
        else if (key == SDLK_PAGEDOWN && count > 0U) app->forward_selected = SDL_min(count - 1U, app->forward_selected + page);
        else if (key == SDLK_HOME) app->forward_selected = 0U;
        else if (key == SDLK_END && count > 0U) app->forward_selected = count - 1U;
        return;
    }
    const bool option = app->forward_focus == FORWARD_SENDER || app->forward_focus == FORWARD_CAPTIONS;
    if (option && (enter || key == SDLK_SPACE)) forward_toggle(app, app->forward_focus);
    else if (enter) forward_send(app);
    else if (option && (key == SDLK_LEFT || key == SDLK_RIGHT)) app->forward_focus = key == SDLK_LEFT ? FORWARD_SENDER : FORWARD_CAPTIONS;
    else if (key == SDLK_BACKSPACE && app->forward_focus == FORWARD_COMMENT) erase_last(app->forward_comment);
    else if (key == SDLK_UP) app->forward_focus = option ? FORWARD_LIST : (app->forward_focus == FORWARD_COMMENT ? FORWARD_SENDER : FORWARD_COMMENT);
    else if (key == SDLK_DOWN) app->forward_focus = option ? FORWARD_COMMENT : FORWARD_SEND;
}
