#ifndef TINYTG_CLIP_H
#define TINYTG_CLIP_H

#include <SDL3/SDL.h>
#include <stdbool.h>

typedef enum ClipKind {
    CLIP_VIDEO,
    CLIP_LOTTIE
} ClipKind;

typedef struct Clip Clip;

typedef struct ClipSettings {
    int hardware;  /* HardwareDecoding */
    int shortcuts; /* DecoderShortcuts */
    bool drop_late;
    int threads;   /* 0 = one per core */
} ClipSettings;

/* Used by clips opened from now on. */
void clip_configure(const ClipSettings *settings);
/* Frames skipped because the picture was behind the clock. */
size_t clip_dropped(Clip *clip);
Clip *clip_open(const char *path, ClipKind kind, int max_edge, bool loop);
void clip_close(Clip *clip);
bool clip_failed(Clip *clip);
bool clip_ended(Clip *clip);
double clip_duration(Clip *clip);
bool clip_has_audio(Clip *clip);
void clip_seek(Clip *clip, double seconds);
SDL_Texture *clip_texture(Clip *clip, SDL_Renderer *renderer, double clock, float *width, float *height);
bool clip_has_frame(Clip *clip);
/* Writes the first picture of a video as a PNG. Blocks; run it on a thread. */
bool clip_save_frame(const char *video, const char *png, int max_edge);

#endif
