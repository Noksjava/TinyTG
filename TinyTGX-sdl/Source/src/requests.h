#ifndef TINYTG_REQUESTS_H
#define TINYTG_REQUESTS_H

#include "app.h"

void send_request(App *app, const char *request);
void view_message(App *app, int64_t chat_id, int64_t message_id, bool force_read);
void mark_message_viewed(App *app, int64_t chat_id, int64_t message_id);
void request_more_chats(App *app, bool archive);
void request_chat_list(App *app, bool archive);
void toggle_active_chat_pin(App *app);
void move_active_chat_archive(App *app);
void request_qr_login(App *app);
void request_chat_history(App *app, int64_t chat_id);
void request_older_history(App *app);
void request_newer_history(App *app);
void retry_history(App *app);
bool repeat_empty_history(App *app);
void fill_history(App *app);
void request_message_properties(App *app, int64_t message_id);
void history_watchdog(App *app, Uint64 now);
void reload_latest_history(App *app);
void request_history_around(App *app, int64_t message_id, int64_t focus_id);
char *quote_json_text(const char *text);
void send_media_file(App *app, const char *path, int kind, int64_t chat_id,
                            const char *caption_text);
void open_media_path(const char *path);
void request_message_search(App *app, bool append);
void jump_to_search_result(App *app, int64_t message_id);

#endif
