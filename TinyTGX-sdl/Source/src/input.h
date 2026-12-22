#ifndef TINYTG_INPUT_H
#define TINYTG_INPUT_H

#include "app.h"

void append_input(App *app, const char *text);
void set_keyboard_focus(App *app, KeyboardFocus area, size_t index);
void activate_header(App *app, size_t index);
void start_composer_edit(App *app);
void handle_key(App *app, SDL_Keycode key);
/* Opens Settings, unless another window is open: that one would keep taking the keys. */
void open_settings(App *app);
bool window_to_render_coordinates(App *app, float window_x, float window_y,
                                         float *render_x, float *render_y);
void handle_mouse_button(App *app, const SDL_MouseButtonEvent *button);
void update_mouse_drag(App *app, float x, float y);
void begin_mouse_press(App *app, float window_x, float window_y);
void finish_mouse_press(App *app, const SDL_MouseButtonEvent *button);

#endif
