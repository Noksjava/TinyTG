#ifndef TINYTG_CHAT_ACTIONS_H
#define TINYTG_CHAT_ACTIONS_H

#include "app.h"

enum {
    CHAT_ACTION_OPEN,
    CHAT_ACTION_READ,
    CHAT_ACTION_MUTE,
    CHAT_ACTION_PIN,
    CHAT_ACTION_ARCHIVE,
    CHAT_ACTION_LEAVE,
    CHAT_ACTION_INFO
};

void open_chat_menu(App *app, int64_t chat_id, float x, float y);
size_t chat_menu_count(App *app, const Chat *chat);
int chat_menu_action_at(App *app, const Chat *chat, size_t row, const char **label);
void execute_chat_menu_row(App *app, size_t row);
const char *leave_chat_question(App *app, const Chat *chat);
const char *leave_chat_label(App *app, const Chat *chat);
void confirm_leave_chat(App *app);
void set_chat_muted(App *app, int64_t chat_id, bool muted);
void handle_chat_folders(App *app, const JsonValue *folders);
size_t folder_tab_count(const App *app);
int folder_tab_id(const App *app, size_t index);
const char *folder_tab_name(const App *app, size_t index);
size_t active_folder_tab(const App *app);
void select_folder(App *app, int folder_id);
void chat_search_changed(App *app);
void global_search_tick(App *app, uint64_t now);
void handle_public_search(App *app, const JsonValue *root);
void handle_found_messages(App *app, const JsonValue *root);
void activate_chat_row(App *app, size_t row);

#endif
