#ifndef TINYTG_STATE_H
#define TINYTG_STATE_H

#include "app.h"

int64_t app_now(const App *app);
void set_message_scroll(App *app, size_t scroll);
bool messages_at_bottom(const App *app);
bool contains_casefold(const char *text, const char *query);
const char *user_display_name(App *app, int64_t user_id);
bool chat_row_at(const App *app, size_t row, ChatRow *out);
size_t chat_row_count(const App *app);
void apply_notification_settings(Chat *chat, const JsonValue *settings);
bool chat_muted(const App *app, const Chat *chat);
bool chat_in_current_list(const App *app, const Chat *chat, int64_t *order, bool *pinned);
uint64_t app_ticks(void);

void copy_text(char *destination, size_t capacity, const char *source);
bool json_true(const JsonValue *value);
void sort_chats(App *app);
void load_drafts(App *app);
void save_drafts(App *app);
void remember_reading_position(App *app);
void save_reading_positions(App *app);
void load_reading_positions(App *app);
void store_reading_position(App *app, int64_t chat_id, int64_t message_id);
int64_t stored_reading_position(const App *app, int64_t chat_id);
void load_settings(App *app);
void save_settings(App *app);
void remember_active_draft(App *app, bool flush);
Chat *find_chat(App *app, int64_t id);
Chat *ensure_chat(App *app, int64_t id);
void apply_membership(Chat *chat, const JsonValue *list, bool member);
void apply_position(Chat *chat, const JsonValue *position);
void replace_positions(Chat *chat, const JsonValue *positions);
void replace_memberships(Chat *chat, const JsonValue *lists);
Chat *upsert_chat(App *app, const JsonValue *object);
size_t filtered_chat_count(const App *app);
size_t filtered_chat_index(const App *app, size_t filtered_index);
User *find_user(App *app, int64_t id);
User *upsert_user(App *app, const JsonValue *object);
void request_user_profile(App *app, int64_t id);
void resolve_reply_quotes(App *app);
bool reply_quote_response(App *app, const JsonValue *root, const char *type);
const char *media_kind_label(int kind);
void refresh_message_senders(App *app, int64_t user_id, const char *name);
void set_message_reactions(Message *message, const JsonValue *reactions);
Message *find_message(App *app, int64_t chat_id, int64_t message_id);
const char *message_content_text(const JsonValue *content);
void apply_text_entities(Message *message, const JsonValue *content);
void message_preview_text(App *app, const JsonValue *message, char *out, size_t capacity);
bool content_summary(const JsonValue *content, char *out, size_t capacity);
bool service_text(App *app, const JsonValue *content, const char *sender, bool outgoing, char *out, size_t capacity);
const char *message_caption(const JsonValue *content);
void add_message(App *app, const JsonValue *object, bool older);

#endif
