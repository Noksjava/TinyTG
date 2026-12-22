#ifndef TINYTG_MEDIA_H
#define TINYTG_MEDIA_H

#include "app.h"

enum {
    MEDIA_EDGE_AVATAR = 96,
    MEDIA_EDGE_CARD = 640,
    MEDIA_EDGE_TILE = 320,
    MEDIA_EDGE_VIEWER = 4096,
    MEDIA_EDGE_STICKER = 160,
    MEDIA_PRIORITY_AVATAR = 4,
    MEDIA_PRIORITY_CARD = 12,
    MEDIA_PRIORITY_USER = 32
};

void media_init(App *app);
void media_shutdown(App *app);
SDL_Texture *media_texture(App *app, int file_id, int edge, int priority, float *width, float *height);
void media_want(App *app, int file_id, int priority);
void media_request(App *app, int file_id, int priority, bool user);
void media_retry(App *app, int file_id);
void media_file_update(App *app, const JsonValue *file);
void media_download_error(App *app, int file_id);
void media_frame_end(App *app);
void media_adopt(App *app, int file_id, SDL_Texture *texture);
DownloadState media_state(App *app, int file_id);
float media_progress(App *app, int file_id);
const char *media_path(App *app, int file_id);
size_t media_cache_bytes(const App *app);

/* The best picture available now for a photo or video: the thumbnail, a frame of the video, or the tiny preview. */
SDL_Texture *media_card_texture(App *app, const Message *message, int edge, bool *sharp);
void media_clear_frames(App *app);

#endif
