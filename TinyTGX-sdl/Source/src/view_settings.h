#ifndef TINYTG_VIEW_SETTINGS_H
#define TINYTG_VIEW_SETTINGS_H

#include "app.h"

size_t settings_row_count(const App *app);
void settings_activate(App *app, int direction);
void draw_settings(App *app, float width, float height);

void settings_open_page(App *app, int page);
bool settings_adjustable(const App *app);
void settings_key(App *app, SDL_Keycode key);
/* Finishes a measurement started from the page or at the first start. */
void settings_frame(App *app);
void settings_measure(App *app);

#endif
