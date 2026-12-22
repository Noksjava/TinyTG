#define _GNU_SOURCE
#include "console.h"

#ifdef __linux__
#include <fcntl.h>
#include <linux/kd.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

/* TinyTG reads the keyboard through SDL, so the terminal it was started from
 * must not see the same keys: they would be echoed, queued and later run by
 * the shell. The guard mutes that terminal, empties it every frame and puts
 * it back on every way out. */

static int console_fd = -1;
static int saved_mode = K_UNICODE;
static struct termios saved_termios;
static volatile sig_atomic_t console_muted = 0;
static volatile sig_atomic_t termios_changed = 0;
static volatile sig_atomic_t console_resumed = 0;

static bool console_foreground(void)
{
    return console_fd >= 0 && tcgetpgrp(console_fd) == getpgrp();
}

/* Only async-signal-safe calls: this also runs from the crash handlers. */
static void console_restore(void)
{
    if (console_fd < 0) return;
    if (console_muted) {
        console_muted = 0;
        (void)ioctl(console_fd, KDSKBMODE, saved_mode);
    }
    if (termios_changed) {
        termios_changed = 0;
        /* A background process that changes its terminal is stopped by SIGTTOU. */
        sigset_t block, previous;
        (void)sigemptyset(&block);
        (void)sigaddset(&block, SIGTTOU);
        (void)sigprocmask(SIG_BLOCK, &block, &previous);
        (void)tcflush(console_fd, TCIFLUSH);
        (void)tcsetattr(console_fd, TCSAFLUSH, &saved_termios);
        (void)sigprocmask(SIG_SETMASK, &previous, NULL);
    }
}

static void console_signal(int signal_number)
{
    console_restore();
    (void)signal(signal_number, SIG_DFL);
    (void)raise(signal_number);
}

static void console_continue(int signal_number)
{
    (void)signal_number;
    console_resumed = 1;
}

static void console_mute(void)
{
    struct termios quiet = saved_termios;
    quiet.c_lflag &= (tcflag_t)~(ECHO | ECHOE | ECHOK | ECHONL | ICANON | ISIG | IEXTEN);
    quiet.c_iflag &= (tcflag_t)~(IXON | IXOFF);
    quiet.c_cc[VMIN] = 0;
    quiet.c_cc[VTIME] = 0;
    termios_changed = 1;
    (void)tcsetattr(console_fd, TCSAFLUSH, &quiet);
}

void console_guard_start(void)
{
    /* Prefer the controlling terminal: it echoes keys even when stdin is redirected. */
    console_fd = open("/dev/tty", O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (console_fd < 0 && isatty(STDIN_FILENO)) console_fd = fcntl(STDIN_FILENO, F_DUPFD_CLOEXEC, 3);
    if (console_fd < 0) return;
    /* Started with "&": the terminal belongs to the shell, so leave it alone. */
    if (!console_foreground() || tcgetattr(console_fd, &saved_termios) != 0) {
        (void)close(console_fd);
        console_fd = -1;
        return;
    }
    (void)atexit(console_restore);
    const int signals[] = {SIGTERM, SIGINT, SIGHUP, SIGQUIT, SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL, SIGALRM};
    for (size_t i = 0U; i < sizeof(signals) / sizeof(signals[0]); ++i) (void)signal(signals[i], console_signal);
    (void)signal(SIGCONT, console_continue);
    console_mute();
    int mode = 0;
    if (ioctl(console_fd, KDGKBMODE, &mode) == 0) {
        saved_mode = mode;
        if (mode != K_OFF && ioctl(console_fd, KDSKBMODE, K_OFF) == 0) console_muted = 1;
    }
    /* Nothing in TinyTG reads stdin; helpers it starts must not either. */
    if (isatty(STDIN_FILENO)) {
        const int nothing = open("/dev/null", O_RDONLY | O_CLOEXEC);
        if (nothing >= 0) {
            (void)dup2(nothing, STDIN_FILENO);
            (void)close(nothing);
        }
    }
}

void console_guard_poll(void)
{
    if (console_fd < 0 || !termios_changed || !console_foreground()) return;
    if (console_resumed) {
        /* The shell reset the terminal while TinyTG was stopped. */
        console_resumed = 0;
        console_mute();
    }
    char discarded[256];
    struct pollfd ready = {console_fd, POLLIN, 0};
    for (int i = 0; i < 16 && poll(&ready, 1U, 0) > 0 && (ready.revents & POLLIN) != 0; ++i)
        if (read(console_fd, discarded, sizeof(discarded)) <= 0) break;
}

void console_guard_quitting(void)
{
    (void)alarm(20U);
}

void console_guard_stop(void)
{
    console_restore();
}
#else
void console_guard_start(void) {}
void console_guard_poll(void) {}
void console_guard_quitting(void) {}
void console_guard_stop(void) {}
#endif
