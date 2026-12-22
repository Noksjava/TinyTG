#ifndef TINYTG_NOTIFY_H
#define TINYTG_NOTIFY_H

#include "app.h"

void notify_new_message(App *app, const JsonValue *message, uint64_t now);
void notify_reactions(App *app, const JsonValue *update, uint64_t now);
void notify_call(App *app, const JsonValue *call, uint64_t now);
/* Errors appear as popups; the same error again raises its count instead of adding another. */
void notify_error(App *app, const char *text);
void notify_error_retry(App *app, const char *text, RetryKind retry, int64_t chat_id, int64_t id);
void notify_info(App *app, const char *title, const char *text);
void notify_open(App *app, size_t index);
void notify_retry(App *app, size_t index);
void notify_frame(App *app, uint64_t now);
void notify_dismiss(App *app, size_t index);
void notify_shutdown(App *app);

#endif
