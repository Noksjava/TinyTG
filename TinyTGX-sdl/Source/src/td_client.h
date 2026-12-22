#ifndef TINYTG_TD_CLIENT_H
#define TINYTG_TD_CLIENT_H

#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct TdClient TdClient;

TdClient *td_client_start(void);
void td_client_stop(TdClient *client);
bool td_client_send(TdClient *client, const char *request);
#include "json.h"

JsonValue *td_client_pop_update(TdClient *client);
void td_client_set_wake(TdClient *client, Uint32 event_type);
size_t td_client_pending(TdClient *client);

#endif
