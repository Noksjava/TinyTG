#ifndef TINYTG_DEMO_H
#define TINYTG_DEMO_H

#include "app.h"

void load_demo(App *app);
void demo_tick(App *app);
void demo_replay_keys(App *app);

/* Screen checks: runs every line of $TINYTG_CASES in its own forked process, two at a time. */
bool demo_run_cases(void);

#endif
