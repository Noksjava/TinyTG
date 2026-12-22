#include "updates.h"
#include "compose.h"
#include "layout.h"
#include "media.h"
#include "actions.h"
#include "chat_actions.h"
#include "notify.h"
#include "forward.h"
#include "motion.h"
#include "profile.h"
#include "requests.h"
#include "storage.h"
#include "state.h"
#include "threads.h"

static void handle_chat_object(App *app, const JsonValue *object);
static void apply_chat_position(App *app, int64_t chat_id, const JsonValue *position);
static void remove_message(App *app, int64_t chat_id, int64_t message_id);
static void reconcile_send_update(App *app, const JsonValue *object,
                                  int64_t old_message_id, bool failed,
                                  const JsonValue *error);

static void handle_chat_object(App *app, const JsonValue *object)
{
    Chat *chat = upsert_chat(app, object);
    if (chat == NULL) return;
    for (size_t i = 0U; i < app->message_count; ++i) {
        if (app->messages[i].sender_chat_id == chat->id)
            copy_text(app->messages[i].sender, sizeof(app->messages[i].sender), chat->title);
    }
    const JsonValue *last = json_get(object, "last_message");
    if (last != NULL) {
        chat->last_message_id = json_integer(json_get(last, "id"), 0);
        chat->last_message_date = json_integer(json_get(last, "date"), 0);
        message_preview_text(app, last, chat->preview, sizeof(chat->preview));
    }
    sort_chats(app);
}

static void apply_chat_position(App *app, int64_t chat_id, const JsonValue *position)
{
    Chat *chat = ensure_chat(app, chat_id);
    if (chat == NULL) return;
    apply_position(chat, position);
    sort_chats(app);
}

static void remove_message(App *app, int64_t chat_id, int64_t message_id)
{
    if (chat_id != app->active_chat_id) return;
    for (size_t i = 0U; i < app->message_count; ++i) {
        if (app->messages[i].id != message_id) continue;
        motion_message_removed(app, i);
        memmove(&app->messages[i], &app->messages[i + 1U],
                (app->message_count - i - 1U) * sizeof(app->messages[0]));
        --app->message_count;
        if (app->message_scroll > app->message_count) set_message_scroll(app, app->message_count);
        return;
    }
}

static void reconcile_send_update(App *app, const JsonValue *object,
                                  int64_t old_message_id, bool failed,
                                  const JsonValue *error)
{
    const int64_t chat_id = json_integer(json_get(object, "chat_id"), 0);
    const int64_t new_message_id = json_integer(json_get(object, "id"), 0);
    if (failed && new_message_id != 0) {
        const char *reason = json_string(json_get(error, "message"));
        const bool retryable = json_true(json_get(json_get(object, "sending_state"), "can_retry"));
        char text[200];
        snprintf(text, sizeof(text), "Couldn't send your message%s%.150s", reason != NULL ? ": " : ".", reason != NULL ? reason : "");
        notify_error_retry(app, text, retryable ? RETRY_SEND : RETRY_NONE, chat_id, new_message_id);
    }
    if (chat_id != app->active_chat_id || new_message_id == 0) return;
    Message *message = find_message(app, chat_id, old_message_id);
    if (message == NULL) message = find_message(app, chat_id, new_message_id);
    motion_message_renamed(app, old_message_id, new_message_id);
    if (message == NULL) {
        add_message(app, object, false);
        message = find_message(app, chat_id, new_message_id);
    }
    if (message == NULL) return;
    message->id = new_message_id;
    message->date = json_integer(json_get(object, "date"), message->date);
    message->outgoing = true;
    const JsonValue *sending = json_get(object, "sending_state");
    message->send_failed = failed;
    message->send_pending = !failed &&
        strcmp(json_string(json_get(sending, "@type")) != NULL
            ? json_string(json_get(sending, "@type")) : "", "messageSendingStatePending") == 0;
    message->retryable = failed && json_true(json_get(sending, "can_retry"));
    if (error != NULL) {
        const char *error_text = json_string(json_get(error, "message"));
        copy_text(message->error_text, sizeof(message->error_text), error_text);
    } else message->error_text[0] = '\0';
}

void handle_update(App *app, const JsonValue *root)
{
    const char *type = json_string(json_get(root, "@type"));
    if (type == NULL) return;
    if (forward_response(app, root, type)) return;
    if (profile_handle_response(app, root, type) || read_receipt_response(app, root, type) ||
        picker_handle_response(app, root, type) || threads_handle_update(app, root, type) ||
        reply_quote_response(app, root, type) || storage_response(app, root, json_string(json_get(root, "@extra"))) || message_properties_response(app, root, type)) return;
    if (strcmp(type, "tinyError") == 0) {
        notify_error(app, json_string(json_get(root, "message")));
        return;
    }
    if (strcmp(type, "error") == 0) {
        const char *message = json_string(json_get(root, "message"));
        const char *extra = json_string(json_get(root, "@extra"));
        const int64_t history_token = json_integer(json_get(root, "@extra"), 0);
        if (history_token > 0) {
            if (history_token != app->history_generation) return;
            app->history_loading = false;
            app->history_failed = true;
            notify_error_retry(app, "Couldn't load the messages.", RETRY_HISTORY, app->active_chat_id, 0);
            return;
        } else if (history_token < 0) {
            if (history_token != -app->search_generation) return;
            app->message_search_loading = false;
        }
        if (extra != NULL && strncmp(extra, "public_search:", 14U) == 0) { app->public_pending = false; return; }
        if (extra != NULL && strncmp(extra, "global_search:", 14U) == 0) { app->found_pending = false; return; }
        if (extra != NULL && strcmp(extra, "chat_list_folder") == 0) return;
        if (extra != NULL && strncmp(extra, "link:", 5U) == 0) {
            open_external_link(app, extra + 5);
            return;
        }
        if (extra != NULL && strcmp(extra, "open_link_chat") == 0) {
            app->link_message_id = 0;
            notify_error(app, "Couldn't open that chat.");
            return;
        }
        if (extra != NULL && strncmp(extra, "media:", 6U) == 0) {
            media_download_error(app, (int)strtol(extra + 6, NULL, 10));
            return;
        }
        if (extra != NULL && strcmp(extra, "chat_list_load") == 0) {
            app->chat_list_loading = false;
            if (json_integer(json_get(root, "code"), 0) == 404) {
                app->chat_list_exhausted = true;
                return;
            }
        } else if (extra != NULL && strcmp(extra, "chat_list_archive_load") == 0) {
            app->archive_loading = false;
            if (json_integer(json_get(root, "code"), 0) == 404) {
                app->archive_exhausted = true;
                return;
            }
        }
        notify_error(app, message != NULL ? message : "Telegram request failed.");
        return;
    }
    if (strcmp(type, "ok") == 0) {
        const char *extra = json_string(json_get(root, "@extra"));
        if (extra != NULL && strcmp(extra, "chat_list_load") == 0) app->chat_list_loading = false;
        if (extra != NULL && strcmp(extra, "chat_list_archive_load") == 0) app->archive_loading = false;
        return;
    }
    if (strcmp(type, "updateMessageUnreadReactions") == 0) {
        notify_reactions(app, root, app_ticks());
        return;
    }
    if (strcmp(type, "updateCall") == 0) {
        notify_call(app, json_get(root, "call"), app_ticks());
        return;
    }
    if (strcmp(type, "updateConnectionState") == 0) {
        copy_text(app->connection_state, sizeof(app->connection_state),
                  json_string(json_get(json_get(root, "state"), "@type")));
        return;
    }
    if (strcmp(type, "updateAuthorizationState") == 0) {
        const JsonValue *authorization = json_get(root, "authorization_state");
        const char *state = json_string(json_get(authorization, "@type"));
        if (state != NULL) {
            copy_text(app->auth_state, sizeof(app->auth_state), state);
            if (strcmp(state, "authorizationStateWaitOtherDeviceConfirmation") == 0) {
                app->input[0] = '\0';
                const char *link = json_string(json_get(authorization, "link"));
                if (link != NULL && strcmp(link, app->qr_link) != 0) {
                    copy_text(app->qr_link, sizeof(app->qr_link), link);
                    if (app->qr_code != NULL) QRcode_free(app->qr_code);
                    app->qr_code = QRcode_encodeString8bit(link, 0, QR_ECLEVEL_M);
                    if (app->qr_code == NULL) {
                        copy_text(app->status, sizeof(app->status), "Could not generate the Telegram QR code.");
                        app->qr_link[0] = '\0';
                    } else {
                        app->status[0] = '\0';
                    }
                }
            } else if (app->qr_code != NULL) {
                QRcode_free(app->qr_code);
                app->qr_code = NULL;
                app->qr_link[0] = '\0';
            }
            if (strcmp(state, "authorizationStateClosed") == 0 && app->signing_out) app->td_restart = true;
            if (strcmp(state, "authorizationStateReady") == 0) {
                app->authenticated = true;
                if (app->qr_code != NULL) {
                    QRcode_free(app->qr_code);
                    app->qr_code = NULL;
                }
                app->qr_link[0] = '\0';
                copy_text(app->status, sizeof(app->status), "Connected to Telegram.");
                send_request(app, "{\"@type\":\"getMe\",\"@extra\":\"get_my_profile\"}");
                request_chat_list(app, false);
                request_chat_list(app, true);
            } else if (strcmp(state, "authorizationStateWaitPhoneNumber") == 0) {
                const char *qr_login = getenv("TINYTG_QR_LOGIN");
                if (!app->qr_requested && qr_login != NULL && strcmp(qr_login, "0") != 0) {
                    request_qr_login(app);
                }
            }
        }
    } else if (strcmp(type, "updateNewChat") == 0) {
        handle_chat_object(app, json_get(root, "chat"));
    } else if (strcmp(type, "updateChatTitle") == 0) {
        const int64_t id = json_integer(json_get(root, "chat_id"), 0);
        Chat *chat = find_chat(app, id);
        const char *title = json_string(json_get(root, "title"));
        if (chat != NULL && title != NULL) {
            if (chat->private_user_id != 0 && chat->private_user_id == app->my_user_id)
                copy_text(chat->title, sizeof(chat->title), "Saved Messages");
            else copy_text(chat->title, sizeof(chat->title), title);
            for (size_t i = 0U; i < app->message_count; ++i) {
                if (app->messages[i].sender_chat_id == id)
                    copy_text(app->messages[i].sender, sizeof(app->messages[i].sender), title);
            }
        }
    } else if (strcmp(type, "updateChatPosition") == 0) {
        apply_chat_position(app, json_integer(json_get(root, "chat_id"), 0),
                            json_get(root, "position"));
    } else if (strcmp(type, "updateChatAddedToList") == 0 || strcmp(type, "updateChatRemovedFromList") == 0) {
        Chat *chat = ensure_chat(app, json_integer(json_get(root, "chat_id"), 0));
        if (chat != NULL) {
            chat->membership_explicit = chat->membership_known = true;
            apply_membership(chat, json_get(root, "chat_list"), strcmp(type, "updateChatAddedToList") == 0);
            sort_chats(app);
        }
    } else if (strcmp(type, "updateChatPhoto") == 0) {
        char request[96];
        snprintf(request, sizeof(request), "{\"@type\":\"getChat\",\"chat_id\":%lld}",
                 (long long)json_integer(json_get(root, "chat_id"), 0));
        send_request(app, request);
    } else if (strcmp(type, "updateChatLastMessage") == 0 || strcmp(type, "updateChatDraftMessage") == 0) {
        const int64_t id = json_integer(json_get(root, "chat_id"), 0);
        Chat *chat = ensure_chat(app, id);
        if (chat != NULL) {
            if (strcmp(type, "updateChatLastMessage") == 0) {
                message_preview_text(app, json_get(root, "last_message"), chat->preview, sizeof(chat->preview));
                chat->last_message_id = json_integer(json_get(json_get(root, "last_message"), "id"), 0);
                chat->last_message_date = json_integer(json_get(json_get(root, "last_message"), "date"), 0);
            }
            replace_memberships(chat, json_get(root, "chat_lists"));
            replace_positions(chat, json_get(root, "positions"));
            sort_chats(app);
        }
    } else if (strcmp(type, "updateChatReadOutbox") == 0) {
        Chat *chat = find_chat(app, json_integer(json_get(root, "chat_id"), 0));
        if (chat != NULL) chat->last_read_outbox_message_id = json_integer(json_get(root, "last_read_outbox_message_id"),
                                                                           chat->last_read_outbox_message_id);
    } else if (strcmp(type, "updateChatUnreadCount") == 0 ||
               strcmp(type, "updateChatReadInbox") == 0) {
        const int64_t id = json_integer(json_get(root, "chat_id"), 0);
        Chat *chat = find_chat(app, id);
        if (chat != NULL) {
            const int unread = chat->unread_count;
            chat->unread_count = (int)json_integer(json_get(root, "unread_count"), 0);
            if (chat->unread_count > unread) motion_add(app, MOTION_BADGE, id, 0U);
            if (strcmp(type, "updateChatReadInbox") == 0)
                chat->last_read_inbox_message_id = json_integer(json_get(root, "last_read_inbox_message_id"),
                                                                chat->last_read_inbox_message_id);
        }
    } else if (strcmp(type, "updateNewMessage") == 0) {
        const JsonValue *message = json_get(root, "message");
        const int64_t chat_id = json_integer(json_get(message, "chat_id"), 0);
        notify_new_message(app, message, app_ticks());
        const JsonValue *sender = json_get(message, "sender_id");
        typing_stopped(app, chat_id, json_integer(json_get(sender, "user_id"), json_integer(json_get(sender, "chat_id"), 0)));
        const bool in_view = chat_id != app->active_chat_id || message_in_view(app, message);
        if (in_view && (chat_id != app->active_chat_id || app->history_at_newest)) add_message(app, message, false);
        else if (in_view && json_true(json_get(message, "is_outgoing"))) reload_latest_history(app);
        if (chat_id == app->active_chat_id) {
            resolve_reply_quotes(app);
            if (in_view) motion_new_message(app, json_integer(json_get(message, "id"), 0));
        }
        Chat *chat = find_chat(app, chat_id);
        if (chat != NULL) message_preview_text(app, message, chat->preview, sizeof(chat->preview));
        const JsonValue *outgoing = json_get(message, "is_outgoing");
        if (chat_id == app->active_chat_id && in_view && messages_at_bottom(app) &&
            outgoing != NULL && outgoing->type == JSON_BOOL &&
            outgoing->text != NULL && strcmp(outgoing->text, "true") != 0)
            mark_message_viewed(app, chat_id, json_integer(json_get(message, "id"), 0));
    } else if (strcmp(type, "updateMessageSendSucceeded") == 0) {
        reconcile_send_update(app, json_get(root, "message"),
            json_integer(json_get(root, "old_message_id"), 0), false, NULL);
    } else if (strcmp(type, "updateMessageSendFailed") == 0) {
        reconcile_send_update(app, json_get(root, "message"),
            json_integer(json_get(root, "old_message_id"), 0), true, json_get(root, "error"));
    } else if (strcmp(type, "updateMessageContent") == 0) {
        const int64_t chat_id = json_integer(json_get(root, "chat_id"), 0);
        Message *message = find_message(app, chat_id, json_integer(json_get(root, "message_id"), 0));
        const JsonValue *content = json_get(root, "new_content");
        if (message != NULL) {
            copy_text(message->text, sizeof(message->text), message_content_text(content));
            const char *caption = message_caption(content);
            message->media_caption = caption != NULL;
            if (caption != NULL) copy_text(message->text, sizeof(message->text), caption);
            else if (strcmp(json_string(json_get(content, "@type")) != NULL
                         ? json_string(json_get(content, "@type")) : "", "messagePhoto") == 0)
                message->text[0] = '\0';
            apply_text_entities(message, content);
            message->layout_generation = 0U;
        }
    } else if (strcmp(type, "updateDeleteMessages") == 0) {
        const int64_t chat_id = json_integer(json_get(root, "chat_id"), 0);
        const JsonValue *ids = json_get(root, "message_ids");
        if (!json_true(json_get(root, "from_cache"))) forward_messages_deleted(app, chat_id, ids);
        for (size_t i = 0U; i < json_count(ids); ++i)
            remove_message(app, chat_id, json_integer(json_at(ids, i), 0));
    } else if (strcmp(type, "updateMessageIsPinned") == 0) {
        const int64_t chat_id = json_integer(json_get(root, "chat_id"), 0);
        Message *message = find_message(app, chat_id, json_integer(json_get(root, "message_id"), 0));
        if (message != NULL) message->is_pinned = json_true(json_get(root, "is_pinned"));
    } else if (strcmp(type, "chats") == 0 && json_string(json_get(root, "@extra")) != NULL &&
               strncmp(json_string(json_get(root, "@extra")), "public_search:", 14U) == 0) {
        handle_public_search(app, root);
    } else if (strcmp(type, "foundMessages") == 0) {
        handle_found_messages(app, root);
    } else if (strcmp(type, "updateChatFolders") == 0) {
        handle_chat_folders(app, json_get(root, "chat_folders"));
    } else if (strcmp(type, "updateChatNotificationSettings") == 0) {
        Chat *chat = find_chat(app, json_integer(json_get(root, "chat_id"), 0));
        if (chat != NULL) apply_notification_settings(chat, json_get(root, "notification_settings"));
    } else if (strcmp(type, "updateScopeNotificationSettings") == 0) {
        const char *scope = json_string(json_get(json_get(root, "scope"), "@type"));
        const int mute_for = (int)json_integer(json_get(json_get(root, "notification_settings"), "mute_for"), 0);
        if (scope != NULL && strcmp(scope, "notificationSettingsScopePrivateChats") == 0) app->scope_mute_for[0] = mute_for;
        else if (scope != NULL && strcmp(scope, "notificationSettingsScopeGroupChats") == 0) app->scope_mute_for[1] = mute_for;
        else if (scope != NULL && strcmp(scope, "notificationSettingsScopeChannelChats") == 0) app->scope_mute_for[2] = mute_for;
    } else if (strcmp(type, "chats") == 0) {
        const char *extra = json_string(json_get(root, "@extra"));
        if (extra == NULL || (strcmp(extra, "chat_list_main") != 0 && strcmp(extra, "chat_list_archive") != 0)) return;
        const bool archive = extra != NULL && strcmp(extra, "chat_list_archive") == 0;
        if (archive) app->archive_loading = false;
        else app->chat_list_loading = false;
        const JsonValue *ids = json_get(root, "chat_ids");
        for (size_t i = 0U; i < json_count(ids); ++i) {
            const int64_t id = json_integer(json_at(ids, i), 0);
            Chat *chat = ensure_chat(app, id);
            if (!chat) continue;
            if (!chat->membership_known) {
                if (archive) chat->archive_member = true;
                else chat->main_member = true;
            }
            char request[128];
            snprintf(request, sizeof(request), "{\"@type\":\"getChat\",\"chat_id\":%lld}", (long long)id);
            send_request(app, request);
        }
        sort_chats(app);
        request_more_chats(app, archive);
    } else if (strcmp(type, "chat") == 0) {
        handle_chat_object(app, root);
        const char *extra = json_string(json_get(root, "@extra"));
        if (extra && strcmp(extra, "open_link_chat") == 0) {
            open_chat_by_id(app, json_integer(json_get(root, "id"), 0));
            if (app->link_message_id != 0) {
                request_history_around(app, app->link_message_id, app->link_message_id);
                app->link_message_id = 0;
            }
        } else if (extra && strcmp(extra, "open_saved_messages") == 0) {
            const int64_t id = json_integer(json_get(root, "id"), 0);
            open_chat_by_id(app, id);
        }
    } else if (strncmp(type, "internalLinkType", 16U) == 0 || strcmp(type, "messageLinkInfo") == 0 ||
               strcmp(type, "chatInviteLinkInfo") == 0) {
        handle_link_response(app, root, type);
    } else if (strcmp(type, "user") == 0) {
        User *user = upsert_user(app, root);
        if (user != NULL) refresh_message_senders(app, user->id, user->name);
        const char *extra = json_string(json_get(root, "@extra"));
        if (extra != NULL && strcmp(extra, "get_my_profile") == 0) {
            app->my_user_id = json_integer(json_get(root, "id"), 0);
            for (size_t i = 0U; i < app->chat_count; ++i) {
                if (app->chats[i].private_user_id == app->my_user_id)
                    copy_text(app->chats[i].title, sizeof(app->chats[i].title), "Saved Messages");
            }
        }
    } else if (strcmp(type, "updateUser") == 0) {
        const JsonValue *user_object = json_get(root, "user");
        User *user = upsert_user(app, user_object);
        if (user != NULL) refresh_message_senders(app, user->id, user->name);
    } else if (strcmp(type, "messages") == 0) {
        if (app->active_chat_id == 0 || json_integer(json_get(root, "@extra"), 0) != app->history_generation) return;
        const JsonValue *messages = json_get(root, "messages");
        const size_t amount = json_count(messages);
        const bool older = app->history_older;
        const bool newer = app->history_newer;
        const bool jumped = app->history_jump_pending;
        const int64_t anchor = app->history_anchor_id;
        app->history_loading = false;
        app->history_failed = false;
        app->history_older = false;
        app->history_newer = false;
        app->history_jump_pending = false;
        app->history_anchor_id = 0;
        if (amount == 0U && !newer) {
            app->history_older = older;
            if (repeat_empty_history(app)) return;
            app->history_older = false;
        } else app->history_empty_pages = 0U;
        const size_t previous_count = app->message_count;
        const int64_t newest_before = previous_count > 0U ? app->messages[previous_count - 1U].id : 0;
        if (amount == 0U && !newer) app->history_exhausted = true;
        if (older) {
            for (size_t i = 0U; i < amount; ++i) add_message(app, json_at(messages, i), true);
        } else {
            for (size_t i = amount; i > 0U; --i) add_message(app, json_at(messages, i - 1U), false);
        }
        if (older) {
            if (app->message_scroll >= app->message_count && app->message_count > 0U)
                set_message_scroll(app, app->message_count - 1U);
        } else if (newer) {
            size_t added = 0U;
            for (size_t i = 0U; i < app->message_count; ++i) if (app->messages[i].id > newest_before) ++added;
            app->message_scroll += added;
            if (app->message_count > 0U) app->oldest_message_id = app->messages[0].id;
            if (app->message_count >= MAX_MESSAGES) app->history_exhausted = false;
            if (added == 0U) app->history_at_newest = true;
        } else if (jumped) {
            size_t target = app->message_count > 0U ? app->message_count - 1U : 0U;
            for (size_t i = 0U; i < app->message_count; ++i) {
                const Message *message = &app->messages[i];
                if (anchor != 0 ? message->id >= anchor : message->id > app->unread_after_id) {
                    target = i;
                    break;
                }
            }
            if (app->message_count > 0U) {
                app->focused_message_id = app->messages[target].id;
                reveal_message_near_top(app, target);
            }
        } else {
            set_message_scroll(app, 0U);
            Chat *active_chat = find_chat(app, app->active_chat_id);
            if (amount > 0U && (active_chat == NULL || active_chat->unread_count == 0)) {
                const JsonValue *latest = json_at(messages, 0U);
                mark_message_viewed(app, app->active_chat_id,
                                    json_integer(json_get(latest, "id"), 0));
            }
        }
        resolve_reply_quotes(app);
        const Chat *history_chat = find_chat(app, app->active_chat_id);
        if (!app->history_at_newest && history_chat != NULL && history_chat->last_message_id != 0 &&
            app->message_count > 0U && app->messages[app->message_count - 1U].id >= history_chat->last_message_id)
            app->history_at_newest = true;
    } else if (strcmp(type, "foundChatMessages") == 0) {
        if (app->active_chat_id == 0 || json_integer(json_get(root, "@extra"), 0) != -app->search_generation) return;
        const JsonValue *results = json_get(root, "messages");
        app->search_total_count = (int)json_integer(json_get(root, "total_count"), -1);
        for (size_t i = 0U; i < json_count(results) &&
             app->search_result_count < MAX_SEARCH_RESULTS; ++i) {
            const JsonValue *message = json_at(results, i);
            SearchResult *result = &app->search_results[app->search_result_count++];
            result->message_id = json_integer(json_get(message, "id"), 0);
            const JsonValue *sender = json_get(message, "sender_id");
            const char *sender_type = json_string(json_get(sender, "@type"));
            if (sender_type != NULL && strcmp(sender_type, "messageSenderUser") == 0) {
                const int64_t user_id = json_integer(json_get(sender, "user_id"), 0);
                User *user = find_user(app, user_id);
                if (user != NULL) copy_text(result->sender, sizeof(result->sender), user->name);
                else snprintf(result->sender, sizeof(result->sender), "User %lld", (long long)user_id);
                request_user_profile(app, user_id);
            } else copy_text(result->sender, sizeof(result->sender), "Telegram");
            message_preview_text(app, message, result->text, sizeof(result->text));
        }
        app->search_next_from_id = json_integer(json_get(root, "next_from_message_id"), 0);
        app->message_search_loading = false;
    } else if (strcmp(type, "updateFile") == 0 || strcmp(type, "file") == 0) {
        media_file_update(app, strcmp(type, "file") == 0 ? root : json_get(root, "file"));
    } else if (strcmp(type, "updateMessageInteractionInfo") == 0) {
        const int64_t chat_id = json_integer(json_get(root, "chat_id"), 0);
        const int64_t message_id = json_integer(json_get(root, "message_id"), 0);
        Message *message = find_message(app, chat_id, message_id);
        const JsonValue *interaction = json_get(root, "interaction_info");
        if (message != NULL) {
            const Message before = *message;
            set_message_reactions(message,
                json_get(json_get(interaction, "reactions"), "reactions"));
            motion_reactions(app, &before, message);
            set_message_replies(app, message, interaction);
        }
    } else if (strcmp(type, "updateChatAction") == 0) {
        typing_update(app, root);
    } else if (strcmp(type, "updateMessageReactions") == 0) {
        const int64_t chat_id = json_integer(json_get(root, "chat_id"), 0);
        const int64_t message_id = json_integer(json_get(root, "message_id"), 0);
        Message *message = find_message(app, chat_id, message_id);
        if (message != NULL) set_message_reactions(message, json_get(root, "reactions"));
    }
}

bool process_td_events(App *app, Uint64 budget_ns)
{
    if (app->td == NULL) return false;
    const Uint64 deadline = SDL_GetTicksNS() + budget_ns;
    bool handled = false;
    JsonValue *root = NULL;
    do {
        root = td_client_pop_update(app->td);
        if (root == NULL) break;
        handle_update(app, root);
        json_destroy(root);
        ++app->frames.current_updates;
        handled = true;
    } while (SDL_GetTicksNS() < deadline);
    return handled;
}

void send_auth_input(App *app)
{
    char *escaped = malloc(strlen(app->input) * 6U + 3U);
    if (escaped == NULL) return;
    size_t out = 0U;
    escaped[out++] = '"';
    for (size_t i = 0U; app->input[i] != '\0'; ++i) {
        const char c = app->input[i];
        if (c == '"' || c == '\\') escaped[out++] = '\\';
        escaped[out++] = c;
    }
    escaped[out++] = '"';
    escaped[out] = '\0';
    char request[TEXT_CAPACITY + 160];
    if (strcmp(app->auth_state, "authorizationStateWaitPhoneNumber") == 0) {
        snprintf(request, sizeof(request), "{\"@type\":\"setAuthenticationPhoneNumber\",\"phone_number\":%s}", escaped);
    } else if (strcmp(app->auth_state, "authorizationStateWaitCode") == 0) {
        snprintf(request, sizeof(request), "{\"@type\":\"checkAuthenticationCode\",\"code\":%s}", escaped);
    } else if (strcmp(app->auth_state, "authorizationStateWaitPassword") == 0) {
        snprintf(request, sizeof(request), "{\"@type\":\"checkAuthenticationPassword\",\"password\":%s}", escaped);
    } else {
        free(escaped);
        return;
    }
    send_request(app, request);
    app->input[0] = '\0';
    free(escaped);
}
