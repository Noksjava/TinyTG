#ifndef TINYTG_FORWARD_H
#define TINYTG_FORWARD_H

#include "app.h"

enum {
    FORWARD_LIST,
    FORWARD_SENDER,
    FORWARD_CAPTIONS,
    FORWARD_COMMENT,
    FORWARD_SEND,
    FORWARD_FOCUS_COUNT
};

/* Selecting several messages in the open chat. */
bool selecting(const App *app);
void selection_start(App *app, const Message *message);
void selection_toggle(App *app, const Message *message);
bool selection_has(const App *app, int64_t message_id);
void selection_stop(App *app);

/* The Forward window. */
void forward_open_message(App *app, const Message *message);
void forward_open_selection(App *app);
void forward_messages_deleted(App *app, int64_t chat_id, const JsonValue *ids);
void forward_close(App *app);
size_t forward_chats(const App *app, int64_t *ids, size_t capacity);
const char *forward_chat_name(const App *app, int64_t chat_id);
bool forward_ticked(const App *app, int64_t chat_id);
void forward_tick(App *app, int64_t chat_id);
void forward_toggle(App *app, int option);
void forward_send(App *app);
void forward_key(App *app, SDL_Keycode key);
void forward_text(App *app, const char *text);
bool forward_response(App *app, const JsonValue *root, const char *type);
void draw_forward(App *app, float width, float height);

#endif
