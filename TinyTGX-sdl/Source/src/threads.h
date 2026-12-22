#ifndef TINYTG_THREADS_H
#define TINYTG_THREADS_H

#include "app.h"

enum {
    MOD_MUTE_HOUR = 40,
    MOD_UNRESTRICT,
    MOD_UNBAN,
    MOD_REMOVE,
    MOD_BAN,
    MOD_DELETE_ALL
};

bool threads_handle_update(App *app, const JsonValue *root, const char *type);
const GroupInfo *chat_group(const App *app, const Chat *chat);
bool chat_is_forum(const App *app, const Chat *chat);
const char *thread_topic_json(const App *app, int64_t chat_id);
void format_history_request(const App *app, char *out, size_t capacity, int64_t from_message_id, int offset);
bool message_in_view(const App *app, const JsonValue *message);
void set_message_replies(App *app, Message *message, const JsonValue *interaction);
void open_comments(App *app, const Message *post);
void enter_thread(App *app, int64_t chat_id, ThreadKind kind, int64_t thread_id, const char *title, bool general);
bool leave_thread(App *app);
void reset_thread(App *app);
void show_topics(App *app);
void request_topics(App *app, bool more);
void open_topic_row(App *app, size_t row);
void topics_key(App *app, SDL_Keycode key);
void scroll_topics(App *app, float pixels);
void remember_thread_draft(App *app);
bool can_moderate(const App *app, const Message *message);
void open_moderation_menu(App *app, const Message *message, float x, float y);
int moderation_action_at(const App *app, size_t row, const char **label);
void execute_moderation(App *app, int action);
void confirm_moderation(App *app);
const char *moderation_question(const App *app);
const char *moderation_confirm_label(const App *app);

#endif
