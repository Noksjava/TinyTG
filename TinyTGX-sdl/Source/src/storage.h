#ifndef TINYTG_STORAGE_H
#define TINYTG_STORAGE_H

#include "app.h"

typedef enum StorageKind {
    STORAGE_PHOTOS,
    STORAGE_VIDEOS,
    STORAGE_VOICE,
    STORAGE_STICKERS,
    STORAGE_DOCUMENTS,
    STORAGE_OTHER,
    STORAGE_KINDS
} StorageKind;

/* Limits on what TDLib keeps on disk. */
void storage_start(App *app);
void storage_frame(App *app);
void storage_refresh(App *app);
bool storage_response(App *app, const JsonValue *root, const char *extra);
/* kind == STORAGE_KINDS clears everything. */
void storage_clear(App *app, int kind);
void storage_step_limit(App *app, int direction);
void storage_step_age(App *app, int direction);
bool storage_digit(App *app, SDL_Keycode key);
bool storage_finish_typing(App *app);
int64_t storage_total(const App *app);
const char *storage_limit_text(const App *app, char *buffer, size_t capacity);
const char *storage_age_text(const App *app);
const char *storage_size_text(int64_t bytes, char *buffer, size_t capacity);
int64_t storage_free_mb(void);

#endif
