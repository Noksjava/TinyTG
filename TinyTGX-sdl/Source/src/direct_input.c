#include "direct_input.h"
#include <libinput.h>
#include <libudev.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <poll.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <stdlib.h>

enum { MAX_RAW_TOUCHPADS = 8, MULTI_START_MS = 120, MULTI_CONFIRM_MS = 200 };

typedef struct RawTouchpad {
    int fd;
    int x;
    int y;
    int previous_x;
    int previous_y;
    int range_x;
    int range_y;
    double scale_x;
    double scale_y;
    Uint64 touch_started;
    Uint64 multi_started;
    unsigned multi_contacts;
    bool touching;
    bool baseline;
    bool scrolling;
    bool multi_reported;
    bool dropped;
} RawTouchpad;

static RawTouchpad raw_pads[MAX_RAW_TOUCHPADS];
static size_t raw_pad_count;

static struct libinput *input;
static SDL_Thread *input_thread;
static SDL_Mutex *input_lock;
static SDL_AtomicInt input_running;
static double pending_x;
static double pending_y;
static double pending_scroll;

static int open_device(const char *path, int flags, void *data)
{
    (void)data;
    int fd = open(path, flags);
    return fd < 0 ? -errno : fd;
}

static void close_device(int fd, void *data)
{
    (void)data;
    close(fd);
}

static const struct libinput_interface interface = {open_device, close_device};

static bool input_bit(const unsigned char *bits, unsigned bit)
{
    return (bits[bit / 8U] & (unsigned char)(1U << (bit % 8U))) != 0U;
}

static bool open_raw_touchpad(const char *path)
{
    if (raw_pad_count >= MAX_RAW_TOUCHPADS) return false;
    int fd = open(path, O_RDONLY | O_NONBLOCK);
    if (fd < 0) return false;
    unsigned char props[(INPUT_PROP_MAX + 8U) / 8U] = {0};
    unsigned char keys[(KEY_MAX + 8U) / 8U] = {0};
    struct input_absinfo x, y;
    if (ioctl(fd, EVIOCGPROP(sizeof(props)), props) < 0 || !input_bit(props, INPUT_PROP_SEMI_MT) ||
        ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) < 0 || !input_bit(keys, BTN_TOUCH) ||
        ioctl(fd, EVIOCGABS(ABS_X), &x) < 0 || ioctl(fd, EVIOCGABS(ABS_Y), &y) < 0 ||
        x.maximum <= x.minimum || y.maximum <= y.minimum) {
        close(fd);
        return false;
    }
    RawTouchpad *pad = &raw_pads[raw_pad_count++];
    memset(pad, 0, sizeof(*pad));
    pad->fd = fd;
    pad->x = x.value;
    pad->y = y.value;
    pad->range_x = x.maximum - x.minimum;
    pad->range_y = y.maximum - y.minimum;
    pad->scale_x = x.resolution > 0 ? 15.0 / (double)x.resolution : 1000.0 / (double)pad->range_x;
    pad->scale_y = y.resolution > 0 ? 15.0 / (double)y.resolution : 700.0 / (double)pad->range_y;
    return true;
}

static void raw_sync_state(RawTouchpad *pad)
{
    struct input_absinfo x, y;
    unsigned char keys[(KEY_MAX + 8U) / 8U] = {0};
    if (ioctl(pad->fd, EVIOCGABS(ABS_X), &x) >= 0) pad->x = x.value;
    if (ioctl(pad->fd, EVIOCGABS(ABS_Y), &y) >= 0) pad->y = y.value;
    pad->touching = false;
    pad->multi_contacts = 0U;
    if (ioctl(pad->fd, EVIOCGKEY(sizeof(keys)), keys) >= 0) {
        pad->touching = input_bit(keys, BTN_TOUCH);
        if (input_bit(keys, BTN_TOOL_DOUBLETAP)) pad->multi_contacts |= 1U;
        if (input_bit(keys, BTN_TOOL_TRIPLETAP)) pad->multi_contacts |= 2U;
        if (input_bit(keys, BTN_TOOL_QUADTAP)) pad->multi_contacts |= 4U;
    }
    pad->baseline = false;
    pad->scrolling = false;
    pad->multi_reported = false;
    pad->multi_started = 0U;
    pad->dropped = false;
}

static void raw_report(RawTouchpad *pad, Uint64 now, double *dx, double *dy, double *scroll)
{
    if (!pad->touching) {
        pad->baseline = false;
        pad->scrolling = false;
        pad->multi_reported = false;
        pad->multi_started = 0U;
        return;
    }
    if (!pad->baseline) {
        pad->baseline = true;
        pad->previous_x = pad->x;
        pad->previous_y = pad->y;
        pad->touch_started = now;
        pad->multi_started = pad->multi_contacts ? now : 0U;
        pad->multi_reported = pad->multi_contacts != 0U;
        return;
    }
    const bool multi_transition = pad->multi_reported != (pad->multi_contacts != 0U);
    pad->multi_reported = pad->multi_contacts != 0U;
    const int change_x = pad->x - pad->previous_x;
    const int change_y = pad->y - pad->previous_y;
    pad->previous_x = pad->x;
    pad->previous_y = pad->y;
    if (!pad->multi_contacts) {
        const bool was_scrolling = pad->scrolling;
        pad->multi_started = 0U;
        pad->scrolling = false;
        if (was_scrolling) return;
    } else {
        if (!pad->multi_started && now >= pad->touch_started && now - pad->touch_started <= MULTI_START_MS)
            pad->multi_started = now;
        if (!pad->scrolling && pad->multi_started && now >= pad->multi_started && now - pad->multi_started >= MULTI_CONFIRM_MS) {
            pad->scrolling = true;
            return;
        }
    }
    if (multi_transition || abs(change_x) > pad->range_x / 8 || abs(change_y) > pad->range_y / 8) return;
    if (pad->scrolling) *scroll -= (double)change_y * pad->scale_y / 15.0;
    else {
        *dx += (double)change_x * pad->scale_x;
        *dy += (double)change_y * pad->scale_y;
    }
}

static void read_raw_touchpad(RawTouchpad *pad, double *dx, double *dy, double *scroll)
{
    if (pad->fd < 0) return;
    struct input_event events[64];
    ssize_t bytes;
    while ((bytes = read(pad->fd, events, sizeof(events))) > 0) {
        const size_t count = (size_t)bytes / sizeof(events[0]);
        for (size_t i = 0; i < count; ++i) {
            const struct input_event *event = &events[i];
            if (event->type == EV_SYN && event->code == SYN_DROPPED) { pad->dropped = true; continue; }
            if (pad->dropped) {
                if (event->type == EV_SYN && event->code == SYN_REPORT) raw_sync_state(pad);
                continue;
            }
            if (event->type == EV_ABS) {
                if (event->code == ABS_X) pad->x = event->value;
                else if (event->code == ABS_Y) pad->y = event->value;
            } else if (event->type == EV_KEY) {
                if (event->code == BTN_TOUCH) pad->touching = event->value != 0;
                else {
                    unsigned mask = 0U;
                    if (event->code == BTN_TOOL_DOUBLETAP) mask = 1U;
                    else if (event->code == BTN_TOOL_TRIPLETAP) mask = 2U;
                    else if (event->code == BTN_TOOL_QUADTAP || event->code == BTN_TOOL_QUINTTAP) mask = 4U;
                    if (event->value) pad->multi_contacts |= mask;
                    else pad->multi_contacts &= ~mask;
                }
            } else if (event->type == EV_SYN && event->code == SYN_REPORT) {
                const Uint64 now = (Uint64)event->input_event_sec * 1000U + (Uint64)event->input_event_usec / 1000U;
                raw_report(pad, now, dx, dy, scroll);
            }
        }
    }
    if (bytes == 0 || (bytes < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
        close(pad->fd);
        pad->fd = -1;
    }
}

static int input_worker(void *data)
{
    struct libinput *context = data;
    struct pollfd descriptors[MAX_RAW_TOUCHPADS + 1U] = {{libinput_get_fd(context), POLLIN, 0}};
    for (size_t i = 0; i < raw_pad_count; ++i) {
        descriptors[i + 1U] = (struct pollfd){raw_pads[i].fd, POLLIN, 0};
        raw_sync_state(&raw_pads[i]);
    }
    while (SDL_GetAtomicInt(&input_running)) {
        if (libinput_dispatch(context) != 0) break;
        double dx = 0.0, dy = 0.0, scroll = 0.0;
        struct libinput_event *event;
        while ((event = libinput_get_event(context)) != NULL) {
            const enum libinput_event_type type = libinput_event_get_type(event);
            if (type == LIBINPUT_EVENT_POINTER_MOTION) {
                struct libinput_event_pointer *motion = libinput_event_get_pointer_event(event);
                dx += libinput_event_pointer_get_dx(motion);
                dy += libinput_event_pointer_get_dy(motion);
            } else if (type == LIBINPUT_EVENT_POINTER_SCROLL_FINGER) {
                struct libinput_event_pointer *pointer = libinput_event_get_pointer_event(event);
                if (libinput_event_pointer_has_axis(pointer, LIBINPUT_POINTER_AXIS_SCROLL_VERTICAL))
                    scroll -= libinput_event_pointer_get_scroll_value(pointer, LIBINPUT_POINTER_AXIS_SCROLL_VERTICAL) / 15.0;
            }
            libinput_event_destroy(event);
        }
        for (size_t i = 0; i < raw_pad_count; ++i) {
            read_raw_touchpad(&raw_pads[i], &dx, &dy, &scroll);
            descriptors[i + 1U].fd = raw_pads[i].fd;
        }
        if (dx != 0.0 || dy != 0.0 || scroll != 0.0) {
            SDL_LockMutex(input_lock);
            pending_x += dx;
            pending_y += dy;
            pending_scroll += scroll;
            SDL_UnlockMutex(input_lock);
        }
        const int ready = poll(descriptors, (nfds_t)(raw_pad_count + 1U), 10);
        if (ready < 0 && errno != EINTR) break;
        if (ready > 0 && (descriptors[0].revents & (POLLERR | POLLHUP | POLLNVAL))) break;
    }
    SDL_SetAtomicInt(&input_running, 0);
    return 0;
}

void direct_input_start(void)
{
    const char *driver = SDL_GetCurrentVideoDriver();
    if (!driver || strcmp(driver, "kmsdrm") != 0) return;
    struct udev *udev = udev_new();
    if (!udev) return;
    input = libinput_path_create_context(&interface, NULL);
    bool pad_found = false;
    struct udev_enumerate *devices = udev_enumerate_new(udev);
    if (input && devices) {
        udev_enumerate_add_match_subsystem(devices, "input");
        udev_enumerate_add_match_property(devices, "ID_INPUT_TOUCHPAD", "1");
        udev_enumerate_scan_devices(devices);
        struct udev_list_entry *entry;
        udev_list_entry_foreach(entry, udev_enumerate_get_list_entry(devices)) {
            struct udev_device *device = udev_device_new_from_syspath(udev, udev_list_entry_get_name(entry));
            if (!device) continue;
            const char *node = udev_device_get_devnode(device);
            if (node && strncmp(node, "/dev/input/event", 16) == 0) {
                if (open_raw_touchpad(node)) {
                    pad_found = true;
                    SDL_Log("Direct touchpad %s: semi-multitouch primary-coordinate mode", node);
                    udev_device_unref(device);
                    continue;
                }
                struct libinput_device *pad = libinput_path_add_device(input, node);
                SDL_Log("Direct touchpad %s: %s", node, pad ? "ready" : "unavailable");
                if (pad) {
                    pad_found = true;
                    const uint32_t methods = libinput_device_config_scroll_get_methods(pad);
                    (void)libinput_device_config_scroll_set_method(pad,
                        (methods & LIBINPUT_CONFIG_SCROLL_2FG) ? LIBINPUT_CONFIG_SCROLL_2FG : LIBINPUT_CONFIG_SCROLL_NO_SCROLL);
                    if (libinput_device_config_accel_get_profiles(pad) & LIBINPUT_CONFIG_ACCEL_PROFILE_FLAT)
                        (void)libinput_device_config_accel_set_profile(pad, LIBINPUT_CONFIG_ACCEL_PROFILE_FLAT);
                    if (libinput_device_config_dwt_is_available(pad))
                        (void)libinput_device_config_dwt_set_enabled(pad, LIBINPUT_CONFIG_DWT_DISABLED);
                }
            }
            udev_device_unref(device);
        }
    }
    if (devices) udev_enumerate_unref(devices);
    udev_unref(udev);
    if (!input || !pad_found) {
        direct_input_stop();
        return;
    }
    input_lock = SDL_CreateMutex();
    if (input_lock) {
        SDL_SetAtomicInt(&input_running, 1);
        input_thread = SDL_CreateThread(input_worker, "touchpad-input", input);
    }
    if (!input_thread) {
        SDL_Log("Direct touchpad worker unavailable: %s", SDL_GetError());
        direct_input_stop();
        return;
    }
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
}

void direct_input_poll(SDL_Window *window)
{
    if (!input_thread || !input_lock) return;
    SDL_LockMutex(input_lock);
    const double dx = pending_x, dy = pending_y, scroll = pending_scroll;
    pending_x = pending_y = pending_scroll = 0.0;
    SDL_UnlockMutex(input_lock);
    if (dx == 0.0 && dy == 0.0 && scroll == 0.0) return;
    float x = 0.0f, y = 0.0f;
    int width = 0, height = 0;
    SDL_GetMouseState(&x, &y);
    SDL_GetWindowSize(window, &width, &height);
    if (width <= 0 || height <= 0) return;
    if (dx != 0.0 || dy != 0.0) {
        x = SDL_clamp(x + (float)dx, 0.0f, (float)(width - 1));
        y = SDL_clamp(y + (float)dy, 0.0f, (float)(height - 1));
        SDL_WarpMouseInWindow(window, x, y);
    }
    if (scroll != 0.0) {
        SDL_Event wheel = {0};
        wheel.type = SDL_EVENT_MOUSE_WHEEL;
        wheel.wheel.windowID = SDL_GetWindowID(window);
        wheel.wheel.y = (float)scroll;
        wheel.wheel.mouse_x = x;
        wheel.wheel.mouse_y = y;
        SDL_PushEvent(&wheel);
    }
}

void direct_input_stop(void)
{
    SDL_SetAtomicInt(&input_running, 0);
    if (input_thread) {
        SDL_WaitThread(input_thread, NULL);
        input_thread = NULL;
    }
    if (input_lock) {
        SDL_DestroyMutex(input_lock);
        input_lock = NULL;
    }
    if (input) input = libinput_unref(input);
    for (size_t i = 0; i < raw_pad_count; ++i) if (raw_pads[i].fd >= 0) close(raw_pads[i].fd);
    raw_pad_count = 0U;
    pending_x = pending_y = pending_scroll = 0.0;
}
