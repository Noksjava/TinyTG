#ifndef TINYTG_PROFILE_H
#define TINYTG_PROFILE_H

#include "app.h"

enum {
    PROFILE_ACTION_OPEN,
    PROFILE_ACTION_MUTE,
    PROFILE_ACTION_BLOCK,
    PROFILE_ACTION_LEAVE,
    PROFILE_ACTION_EDIT_NAME,
    PROFILE_ACTION_EDIT_BIO,
    PROFILE_ACTION_SIGN_OUT,
    PROFILE_ACTION_CLOSE
};

void open_chat_profile(App *app, int64_t chat_id);
void open_my_profile(App *app);
void close_profile(App *app);
bool profile_handle_response(App *app, const JsonValue *root, const char *type);
size_t profile_action_count(App *app);
int profile_action_at(App *app, size_t index, const char **label);
void profile_activate(App *app, size_t index);
void profile_edit_key(App *app, SDL_Keycode key);
void profile_edit_text(App *app, const char *text);
void request_sign_out(App *app);
void reset_account_state(App *app);
void request_read_receipt(App *app, const Message *message);
bool read_receipt_response(App *app, const JsonValue *root, const char *type);

#endif
