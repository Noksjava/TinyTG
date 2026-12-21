#ifndef TINYTG_TD_CLIENT_H
#define TINYTG_TD_CLIENT_H

#include <stdbool.h>

typedef struct TdClient TdClient;

TdClient *td_client_start(void);
void td_client_stop(TdClient *client);
bool td_client_send(TdClient *client, const char *request);
char *td_client_pop_event(TdClient *client);

#endif
