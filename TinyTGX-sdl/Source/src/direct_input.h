#pragma once
#include <SDL3/SDL.h>

void direct_input_start(void);
void direct_input_poll(SDL_Window *window);
void direct_input_stop(void);
