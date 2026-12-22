#ifndef TINYTG_COMPOSE_H
#define TINYTG_COMPOSE_H

#include "app.h"
#include "json.h"

size_t picker_strip_count(const App *app);
const char *picker_strip_label(const App *app, size_t index, char *out, size_t capacity);
size_t emoji_category_count(void);
size_t emoji_in_category(size_t category, const char **out, size_t capacity);
void open_picker(App *app, int tab);
void close_picker(App *app);
void toggle_picker(App *app);
void picker_select_tab(App *app, int tab);
void picker_select_strip(App *app, size_t index);
void picker_key(App *app, SDL_Keycode key);
void picker_text(App *app, const char *text);
void picker_activate(App *app, size_t index);
void picker_scroll_rows(App *app, int rows);
bool picker_handle_response(App *app, const JsonValue *root, const char *type);
void open_sticker_set_link(App *app, const char *name);
void open_sticker_set_id(App *app, int64_t set_id);
void note_typing(App *app);
void stop_typing(App *app, bool send_cancel);
void load_recent_emoji(App *app);
void save_recent_emoji(App *app);

#endif
