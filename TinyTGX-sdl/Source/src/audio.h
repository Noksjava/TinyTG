#ifndef TINYTG_AUDIO_H
#define TINYTG_AUDIO_H

#include <stdbool.h>

typedef struct AudioPlayer AudioPlayer;

/* Size of the sound buffer for players opened from now on. */
void audio_configure(int buffer_ms);
AudioPlayer *audio_open(const char *path, double start);
void audio_close(AudioPlayer *player);
void audio_set_paused(AudioPlayer *player, bool paused);
bool audio_paused(AudioPlayer *player);
void audio_set_volume(AudioPlayer *player, float volume);
void audio_seek(AudioPlayer *player, double seconds);
double audio_position(AudioPlayer *player);
double audio_duration(AudioPlayer *player);
bool audio_finished(AudioPlayer *player);

#endif
