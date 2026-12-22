#ifndef TINYTG_FILE_PICKER_H
#define TINYTG_FILE_PICKER_H

#include "app.h"

void open_parent_folder(App *app);
void activate_file_choice(App *app);
void open_file_dialog(App *app, int kind);
size_t file_picker_visible(float height);
void reveal_file_choice(App *app, float height);
void draw_file_picker(App *app, float width, float height);

#endif
