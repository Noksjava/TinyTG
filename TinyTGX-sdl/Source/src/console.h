#ifndef TINYTG_CONSOLE_H
#define TINYTG_CONSOLE_H

void console_guard_start(void);
void console_guard_poll(void);
/* Shutdown has begun: end the process, terminal restored, if it takes longer than 20 seconds. */
void console_guard_quitting(void);
void console_guard_stop(void);

#endif
