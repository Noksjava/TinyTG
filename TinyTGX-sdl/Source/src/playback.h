#ifndef TINYTG_PLAYBACK_H
#define TINYTG_PLAYBACK_H

#include "app.h"

bool message_animates(const Message *message);
SDL_Texture *message_animation(App *app, const Message *message, float *width, float *height);
/* Moving picture of a picker item, or NULL to draw a still one: only as many move as Settings allows. */
SDL_Texture *picker_animation(App *app, const PickerItem *item, float *width, float *height);
void picker_animation_budget(App *app);
void toggle_message_audio(App *app, Message *message);
bool audio_active(const App *app);
bool audio_is_paused(App *app);
double audio_now(App *app);
double audio_total(App *app);
void audio_toggle(App *app);
void audio_seek_by(App *app, double delta);
void audio_seek_fraction(App *app, double fraction);
void stop_audio(App *app);
void open_video_player(App *app, Message *message);
void close_video_player(App *app);
void video_toggle(App *app);
void video_seek_by(App *app, double delta);
void video_seek_fraction(App *app, double fraction);
double video_now(App *app);
double video_total(App *app);
SDL_Texture *video_frame(App *app, float *width, float *height);
void video_key(App *app, SDL_Keycode key);
void playback_frame(App *app);
void playback_shutdown(App *app);

void video_set_volume(App *app, int volume);
void video_toggle_mute(App *app);
int video_file_for(const Message *message, int quality);

#endif
