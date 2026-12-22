#ifndef TINYTG_UPDATES_H
#define TINYTG_UPDATES_H

#include "app.h"

void handle_update(App *app, const JsonValue *root);
bool process_td_events(App *app, Uint64 budget_ns);
void send_auth_input(App *app);

#endif
