#ifndef TINYTG_VIEWER_H
#define TINYTG_VIEWER_H

#include "app.h"

/* What the photo viewer and the video player share: fullscreen, fading controls, saving and opening elsewhere. */
void viewer_toggle_fullscreen(App *app);
void viewer_leave_fullscreen(App *app);
/* Someone moved the mouse or pressed a key: show the controls again. */
void viewer_touch(App *app);
bool viewer_controls_visible(const App *app, bool may_hide);
void viewer_save(App *app);
void viewer_open_with(App *app);
void viewer_rotate(App *app);
void viewer_actual_size(App *app);
void viewer_frame(App *app);
/* Lets a copy that is being written finish. */
void viewer_shutdown(void);
/* Settings: where saved files go. */
const char *save_folder(const App *app, char *buffer, size_t capacity);
void save_folder_step(App *app, int direction);
/* A name from a chat that is safe to create in a folder. */
void safe_file_name(char *out, size_t capacity, const char *name, const char *source_path);

#endif
