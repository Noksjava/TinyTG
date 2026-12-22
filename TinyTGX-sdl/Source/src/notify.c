#include "notify.h"
#include "actions.h"
#include "media.h"
#include "playback.h"
#include "requests.h"
#include "state.h"

#include <math.h>
#include <string.h>

enum { TOAST_LIFETIME_MS = 6000, ERROR_LIFETIME_MS = 12000, CALL_LIFETIME_MS = 25000, TONE_RATE = 22050 };

static void play_tone(App *app, uint64_t now)
{
    if (app->demo_mode || now - app->tone_tick < 1500U) return;
    app->tone_tick = now;
    if (app->tone_stream == NULL) {
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) return;
        const SDL_AudioSpec spec = {SDL_AUDIO_F32, 1, TONE_RATE};
        app->tone_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
        if (app->tone_stream == NULL) return;
        (void)SDL_ResumeAudioStreamDevice(app->tone_stream);
    }
    float samples[TONE_RATE / 10];
    const size_t count = sizeof(samples) / sizeof(samples[0]);
    for (size_t i = 0U; i < count; ++i) {
        const float t = (float)i / (float)TONE_RATE;
        const float pitch = i < count / 2U ? 880.0f : 1320.0f;
        samples[i] = 0.18f * sinf(6.2831853f * pitch * t) * (1.0f - (float)i / (float)count);
    }
    (void)SDL_PutAudioStreamData(app->tone_stream, samples, (int)sizeof(samples));
}

/* Newest first. A popup with the same key replaces the old one. */
static void push_toast(App *app, const Toast *incoming)
{
    if (app->toast_count == MAX_TOASTS) --app->toast_count;
    memmove(&app->toasts[1], &app->toasts[0], app->toast_count * sizeof(app->toasts[0]));
    app->toasts[0] = *incoming;
    app->toasts[0].shown = app_ticks();
    ++app->toast_count;
}

static bool set_sender(App *app, Toast *toast, const JsonValue *sender)
{
    toast->sender_user_id = json_integer(json_get(sender, "user_id"), 0);
    toast->sender_chat_id = json_integer(json_get(sender, "chat_id"), 0);
    if (toast->sender_user_id == 0) return false;
    copy_text(toast->sender, sizeof(toast->sender), user_display_name(app, toast->sender_user_id));
    return true;
}

static void push_event(App *app, Toast *toast, uint64_t now)
{
    toast->kind = TOAST_EVENT;
    toast->count = 1;
    toast->tick = now;
    if (toast->lifetime == 0U) toast->lifetime = TOAST_LIFETIME_MS;
    for (size_t i = 0U; i < app->toast_count; ++i) {
        if (app->toasts[i].kind != TOAST_EVENT || app->toasts[i].event != toast->event ||
            app->toasts[i].chat_id != toast->chat_id) continue;
        notify_dismiss(app, i);
        break;
    }
    push_toast(app, toast);
    if (app->notify_sound) play_tone(app, now);
}

static bool includes_me(const App *app, const JsonValue *ids)
{
    for (size_t i = 0U; i < json_count(ids); ++i)
        if (app->my_user_id != 0 && json_integer(json_at(ids, i), 0) == app->my_user_id) return true;
    return false;
}

void notify_new_message(App *app, const JsonValue *message, uint64_t now)
{
    if (!app->authenticated || json_true(json_get(message, "is_outgoing"))) return;
    const int64_t chat_id = json_integer(json_get(message, "chat_id"), 0);
    if (chat_id == 0 || chat_id == app->active_chat_id) return;
    const Chat *chat = find_chat(app, chat_id);
    if (chat == NULL || (app->my_user_id != 0 && chat->private_user_id == app->my_user_id)) return;
    if (json_integer(json_get(message, "date"), 0) < app_now(app) - 120) return;
    const JsonValue *content = json_get(message, "content");
    const char *type = json_string(json_get(content, "@type"));
    if (type == NULL) type = "";
    Toast incoming;
    memset(&incoming, 0, sizeof(incoming));
    incoming.chat_id = chat_id;
    incoming.message_id = json_integer(json_get(message, "id"), 0);
    copy_text(incoming.title, sizeof(incoming.title), chat->title);
    (void)set_sender(app, &incoming, json_get(message, "sender_id"));

    const bool added = (strcmp(type, "messageChatAddMembers") == 0 && includes_me(app, json_get(content, "member_user_ids"))) ||
                       strcmp(type, "messageBasicGroupChatCreate") == 0;
    if (added) {
        if (!app->notify_events[NOTIFY_ADDED]) return;
        incoming.event = NOTIFY_ADDED;
        copy_text(incoming.text, sizeof(incoming.text), "Added you to this group");
        push_event(app, &incoming, now);
        return;
    }
    if (json_true(json_get(message, "contains_unread_mention")) && app->notify_events[NOTIFY_MENTIONS]) {
        /* Someone asked for you by name, so this shows in muted chats too. */
        char text[160];
        message_preview_text(app, message, text, sizeof(text));
        incoming.event = NOTIFY_MENTIONS;
        snprintf(incoming.text, sizeof(incoming.text), "Mentioned you: %.140s", text);
        push_event(app, &incoming, now);
        return;
    }
    if (chat_muted(app, chat)) return;
    if (strcmp(type, "messagePinMessage") == 0) {
        if (!app->notify_events[NOTIFY_PINS]) return;
        incoming.event = NOTIFY_PINS;
        incoming.message_id = json_integer(json_get(content, "message_id"), incoming.message_id);
        copy_text(incoming.text, sizeof(incoming.text), "Pinned a message");
        push_event(app, &incoming, now);
        return;
    }
    if (chat->private_user_id != 0 && chat->last_message_id == 0 && app->notify_events[NOTIFY_NEW_CHATS]) {
        char text[160];
        message_preview_text(app, message, text, sizeof(text));
        incoming.event = NOTIFY_NEW_CHATS;
        snprintf(incoming.text, sizeof(incoming.text), "New chat: %.145s", text);
        push_event(app, &incoming, now);
        return;
    }
    if (!app->notify_toasts) return;
    incoming.kind = TOAST_MESSAGE;
    incoming.count = 1;
    incoming.lifetime = TOAST_LIFETIME_MS;
    for (size_t i = 0U; i < app->toast_count; ++i) {
        if (app->toasts[i].kind != TOAST_MESSAGE || app->toasts[i].chat_id != chat_id) continue;
        incoming.count = app->toasts[i].count + 1;
        notify_dismiss(app, i);
        break;
    }
    message_preview_text(app, message, incoming.text, sizeof(incoming.text));
    incoming.tick = now;
    push_toast(app, &incoming);
    if (app->notify_sound) play_tone(app, now);
}

void notify_reactions(App *app, const JsonValue *update, uint64_t now)
{
    const JsonValue *reactions = json_get(update, "unread_reactions");
    const size_t count = json_count(reactions);
    const int64_t chat_id = json_integer(json_get(update, "chat_id"), 0);
    const Chat *chat = find_chat(app, chat_id);
    if (count == 0U || !app->authenticated || !app->notify_events[NOTIFY_REACTIONS] || chat == NULL ||
        chat_id == app->active_chat_id || chat_muted(app, chat)) return;
    const JsonValue *latest = json_at(reactions, count - 1U);
    Toast toast;
    memset(&toast, 0, sizeof(toast));
    toast.event = NOTIFY_REACTIONS;
    toast.chat_id = chat_id;
    toast.message_id = json_integer(json_get(update, "message_id"), 0);
    copy_text(toast.title, sizeof(toast.title), chat->title);
    (void)set_sender(app, &toast, json_get(latest, "sender_id"));
    const char *emoji = json_string(json_get(json_get(latest, "type"), "emoji"));
    if (emoji != NULL) snprintf(toast.text, sizeof(toast.text), "Reacted %s to your message", emoji);
    else copy_text(toast.text, sizeof(toast.text), "Reacted to your message");
    push_event(app, &toast, now);
}

void notify_call(App *app, const JsonValue *call, uint64_t now)
{
    if (!app->authenticated || !app->notify_events[NOTIFY_CALLS] || json_true(json_get(call, "is_outgoing"))) return;
    const JsonValue *state = json_get(call, "state");
    const char *type = json_string(json_get(state, "@type"));
    const char *reason = json_string(json_get(json_get(state, "reason"), "@type"));
    const bool ringing = type != NULL && strcmp(type, "callStatePending") == 0;
    const bool missed = type != NULL && strcmp(type, "callStateDiscarded") == 0 && reason != NULL &&
                        strcmp(reason, "callDiscardReasonMissed") == 0;
    const int64_t user_id = json_integer(json_get(call, "user_id"), 0);
    if (!ringing) {
        for (size_t i = 0U; i < app->toast_count; ++i) {
            if (app->toasts[i].kind != TOAST_EVENT || app->toasts[i].event != NOTIFY_CALLS || app->toasts[i].chat_id != user_id) continue;
            notify_dismiss(app, i);
            break;
        }
        if (!missed) return;
    }
    Toast toast;
    memset(&toast, 0, sizeof(toast));
    toast.event = NOTIFY_CALLS;
    toast.chat_id = user_id; /* a private chat has the id of its user */
    toast.sender_user_id = user_id;
    toast.lifetime = ringing ? CALL_LIFETIME_MS : ERROR_LIFETIME_MS;
    copy_text(toast.title, sizeof(toast.title), user_display_name(app, user_id));
    copy_text(toast.sender, sizeof(toast.sender), toast.title);
    const bool video = json_true(json_get(call, "is_video"));
    if (ringing) snprintf(toast.text, sizeof(toast.text), "%s. Answer it on your phone; TinyTG can't take calls.",
                          video ? "Incoming video call" : "Incoming call");
    else copy_text(toast.text, sizeof(toast.text), video ? "Missed video call" : "Missed call");
    push_event(app, &toast, now);
}

void notify_error_retry(App *app, const char *text, RetryKind retry, int64_t chat_id, int64_t id)
{
    if (text == NULL || text[0] == '\0') text = "Something went wrong.";
    /* The sign-in screen has no popups; it shows the status line under the field. */
    if (!app->authenticated) { copy_text(app->status, sizeof(app->status), text); return; }
    Toast toast;
    memset(&toast, 0, sizeof(toast));
    copy_text(toast.text, sizeof(toast.text), text);
    for (size_t i = 0U; i < app->toast_count; ++i) {
        const Toast *old = &app->toasts[i];
        if (old->kind != TOAST_ERROR || strcmp(old->text, toast.text) != 0 || old->retry != retry || old->chat_id != chat_id) continue;
        toast = *old;
        notify_dismiss(app, i);
        break;
    }
    toast.kind = TOAST_ERROR;
    toast.chat_id = chat_id;
    toast.retry = retry;
    toast.lifetime = ERROR_LIFETIME_MS;
    toast.tick = app_ticks();
    ++toast.count;
    bool known = false;
    for (size_t i = 0U; i < toast.retry_count; ++i) known = known || toast.retry_ids[i] == id;
    if (retry != RETRY_NONE && !known && toast.retry_count < MAX_RETRY_IDS) toast.retry_ids[toast.retry_count++] = id;
    copy_text(toast.title, sizeof(toast.title), "Something didn't work");
    push_toast(app, &toast);
}

void notify_error(App *app, const char *text)
{
    notify_error_retry(app, text, RETRY_NONE, 0, 0);
}

void notify_info(App *app, const char *title, const char *text)
{
    if (!app->authenticated) return;
    Toast toast;
    memset(&toast, 0, sizeof(toast));
    toast.kind = TOAST_INFO;
    toast.count = 1;
    toast.lifetime = TOAST_LIFETIME_MS;
    toast.tick = app_ticks();
    copy_text(toast.title, sizeof(toast.title), title);
    copy_text(toast.text, sizeof(toast.text), text);
    push_toast(app, &toast);
}

void notify_retry(App *app, size_t index)
{
    if (index >= app->toast_count) return;
    const Toast toast = app->toasts[index];
    notify_dismiss(app, index);
    if (toast.retry == RETRY_HISTORY) {
        if (toast.chat_id == app->active_chat_id) retry_history(app);
        return;
    }
    for (size_t i = 0U; i < toast.retry_count; ++i) {
        if (toast.retry == RETRY_DOWNLOAD) media_retry(app, (int)toast.retry_ids[i]);
        else if (toast.retry == RETRY_SEND) resend_message(app, toast.chat_id, toast.retry_ids[i]);
    }
}

void notify_open(App *app, size_t index)
{
    if (index >= app->toast_count) return;
    const Toast toast = app->toasts[index];
    if (toast.kind == TOAST_ERROR || toast.kind == TOAST_INFO) {
        if (toast.retry != RETRY_NONE) notify_retry(app, index);
        else notify_dismiss(app, index);
        return;
    }
    notify_dismiss(app, index);
    if (app->photo_viewer_open) close_photo_viewer(app);
    if (app->video_open) close_video_player(app);
    app->reader_message_id = 0;
    app->settings_open = false;
    app->message_action_open = false;
    (void)open_message_in_chat(app, toast.chat_id, toast.message_id);
}

void notify_frame(App *app, uint64_t now)
{
    size_t i = 0U;
    while (i < app->toast_count) {
        const Toast *toast = &app->toasts[i];
        const bool about_chat = toast->kind == TOAST_MESSAGE || toast->kind == TOAST_EVENT;
        if (now - toast->tick >= toast->lifetime || (about_chat && toast->chat_id == app->active_chat_id)) notify_dismiss(app, i);
        else ++i;
    }
}

void notify_dismiss(App *app, size_t index)
{
    if (index >= app->toast_count) return;
    memmove(&app->toasts[index], &app->toasts[index + 1U], (app->toast_count - index - 1U) * sizeof(app->toasts[0]));
    --app->toast_count;
}

void notify_shutdown(App *app)
{
    if (app->tone_stream != NULL) SDL_DestroyAudioStream(app->tone_stream);
    app->tone_stream = NULL;
}
