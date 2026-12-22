#include "view_settings.h"
#include "motion.h"
#include "notify.h"
#include "media.h"
#include "profile.h"
#include "state.h"
#include "storage.h"
#include "viewer.h"
#include "text.h"
#include "ui.h"
#include "view_chats.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static const char *settings_row_label(const App *app, size_t row);
static const char *settings_row_detail(const App *app, size_t row);
static const char *settings_page_title(const App *app);
static void settings_geometry(App *app, float width, float height, Box *panel, float *row_height);

enum {
    PAGE_STORAGE = 6,
    PAGE_PERFORMANCE = 7,
    PAGE_CHATS = 8,
    NOTIFY_ROW_EVENTS = 2, /* one row per chat event from here */
    NOTIFY_ROW_BACK = NOTIFY_ROW_EVENTS + NOTIFY_EVENTS,
    STORAGE_ROW_LIMIT = 0,
    STORAGE_ROW_AGE = 1,
    STORAGE_ROW_SAVE = 2,
    STORAGE_ROW_KINDS = 3,
    STORAGE_ROW_ALL = STORAGE_ROW_KINDS + STORAGE_KINDS,
    STORAGE_ROW_FREE,
    STORAGE_ROW_MEMORY,
    STORAGE_ROW_CHATS,
    STORAGE_ROW_CONNECTION,
    STORAGE_ROW_TDLIB,
    STORAGE_ROW_BACK,
    STORAGE_ROWS
};

size_t settings_row_count(const App *app)
{
    static const size_t rows[] = {9U, 5U, 6U, 4U, 1U, NOTIFY_ROW_BACK + 1U, STORAGE_ROWS, PERFORMANCE_ROWS + 1U, 2U};
    return app->settings_page >= 0 && app->settings_page <= PAGE_CHATS ? rows[app->settings_page] : 1U;
}

void settings_open_page(App *app, int page)
{
    app->settings_page = page;
    app->settings_selected = 0U;
    app->settings_scroll = 0U;
    app->settings_confirm = 0;
    app->storage_typed = 0;
    if (page == PAGE_STORAGE && app->authenticated && !app->demo_mode) storage_refresh(app);
}

bool settings_adjustable(const App *app)
{
    const size_t row = app->settings_selected;
    if (app->settings_page == 1) return row < 3U;
    if (app->settings_page == 5) return row < NOTIFY_ROW_BACK;
    if (app->settings_page == PAGE_CHATS) return row < 1U;
    if (app->settings_page == PAGE_STORAGE) return row <= STORAGE_ROW_SAVE;
    return app->settings_page == PAGE_PERFORMANCE && row < PERFORMANCE_ROWS && row != PERFORMANCE_MEASURE;
}

void settings_key(App *app, SDL_Keycode key)
{
    const bool typing_row = app->settings_page == PAGE_STORAGE && app->settings_selected == STORAGE_ROW_LIMIT;
    if (typing_row && storage_digit(app, key)) return;
    if (key == SDLK_ESCAPE) {
        if (app->storage_typed > 0) app->storage_typed = 0;
        else if (app->settings_confirm != 0) app->settings_confirm = 0;
        else if (app->settings_page != 0) settings_open_page(app, 0);
        else app->settings_open = false;
        return;
    }
    if (key == SDLK_RETURN || key == SDLK_KP_ENTER) { settings_activate(app, 0); return; }
    if (key == SDLK_UP && app->settings_selected > 0U) --app->settings_selected;
    else if (key == SDLK_DOWN && app->settings_selected + 1U < settings_row_count(app)) ++app->settings_selected;
    else if ((key == SDLK_LEFT || key == SDLK_RIGHT) && settings_adjustable(app)) settings_activate(app, key == SDLK_LEFT ? -1 : 1);
    else return;
    app->storage_typed = 0;
    app->settings_confirm = 0;
}

static int benchmark_worker(void *data)
{
    App *app = data;
    const int fps = performance_benchmark();
    (void)SDL_SetAtomicInt(&app->benchmark_result, fps > 0 ? fps : -1);
    return 0;
}

void settings_measure(App *app)
{
    if (app->benchmark_thread != NULL) return;
    (void)SDL_SetAtomicInt(&app->benchmark_result, 0);
    app->benchmark_thread = SDL_CreateThread(benchmark_worker, "tinytg-measure", app);
}

static void apply_performance(App *app)
{
    performance_configure(&app->performance);
    media_init(app);
}

void settings_frame(App *app)
{
    const int fps = app->benchmark_thread != NULL ? SDL_GetAtomicInt(&app->benchmark_result) : 0;
    if (fps == 0) return;
    SDL_WaitThread(app->benchmark_thread, NULL);
    app->benchmark_thread = NULL;
    if (fps < 0) return;
    performance_measured(&app->performance, fps, SDL_GetNumLogicalCPUCores());
    apply_performance(app);
    save_settings(app);
}

static const char *settings_row_label(const App *app, size_t row)
{
    static const char *main_labels[] = {
        "Visual settings", "Chats", "Notifications", "Performance", "Storage and diagnostics", "Controls", "Telegram account", "About TinyTG", "Quit TinyTG"
    };
    static const char *visual_labels[] = {
        "Chat row density", "Text size", "Motion effects", "Reset visual settings", "Back"
    };
    static const char *control_labels[] = {
        "Navigate and select", "Activate focused control", "Scroll message history", "Back or leave text entry",
        "Open Settings", "Exit TinyTG"
    };
    static const char *account_labels[] = {"Telegram session", "My profile", "Sign out", "Back"};
    static const char *notify_labels[] = {
        "New messages", "Notification sound", "Mentions of you", "Reactions to your messages", "Pinned messages", "Calls",
        "New chats", "Added to a group", "Back"
    };
    static const char *storage_labels[] = {
        "Disk space limit", "Delete files not opened for", "Save files to", "Photos", "Videos", "Voice and audio", "Stickers and GIFs", "Documents",
        "Thumbnails and avatars", "Clear everything", "Free on this disk", "Pictures in memory", "Chats loaded", "Connection", "TDLib", "Back"
    };
    if (app->settings_page == 0) return main_labels[row];
    if (app->settings_page == 1) return visual_labels[row];
    if (app->settings_page == 2) return control_labels[row];
    if (app->settings_page == 3) return account_labels[row];
    if (app->settings_page == 5) return notify_labels[row];
    if (app->settings_page == PAGE_CHATS) return row == 0U ? "Preview stickers and GIFs before sending" : "Back";
    if (app->settings_page == PAGE_STORAGE) return storage_labels[row];
    if (app->settings_page == PAGE_PERFORMANCE) return row < PERFORMANCE_ROWS ? performance_label((PerformanceRow)row) : "Back";
    return "TinyTG SDL " TINYTG_VERSION;
}

static const char *connection_text(const App *app)
{
    const char *state = app->connection_state;
    if (app->demo_mode || strcmp(state, "connectionStateReady") == 0) return "Online";
    if (strcmp(state, "connectionStateUpdating") == 0) return "Updating";
    if (strcmp(state, "connectionStateConnecting") == 0 || strcmp(state, "connectionStateConnectingToProxy") == 0) return "Connecting";
    if (strcmp(state, "connectionStateWaitingForNetwork") == 0) return "Waiting for network";
    return "Unknown";
}

static const char *settings_row_detail(const App *app, size_t row)
{
    static char buffer[96];
    if (app->settings_page == 0) {
        static const char *details[] = {"Text, spacing and motion", "Stickers and GIFs", "Pop-ups and sound",
                                        "Speed, video, sound and memory", "Disk space, connection, TDLib", "Keyboard, touchpad and shortcuts", "",
                                        "Pure C \xC2\xB7 SDL3 \xC2\xB7 TDLib 1.8.67", "Ctrl+Alt+Q"};
        if (row == 6U) return app->authenticated ? "Connected" : "Not connected";
        return row < 9U ? details[row] : "";
    } else if (app->settings_page == 1) {
        if (row == 0U) return app->compact_rows ? "Compact" : "Comfortable";
        if (row == 1U) {
            static const char *sizes[] = {"Small", "Standard", "Large"};
            return sizes[app->font_scale_index];
        }
        if (row == 2U) return app->reduced_motion ? "Reduced" : "Full";
        if (row == 3U) return "Restore defaults";
    } else if (app->settings_page == 2) {
        static const char *keys[] = {"Arrow keys / Tab", "Enter", "Up / Down / Page Up / Page Down", "Escape", "Ctrl+,", "Ctrl+Alt+Q"};
        return row < 6U ? keys[row] : "";
    } else if (app->settings_page == 3) {
        if (row == 0U) return app->authenticated ? "Authorized with Telegram" : "Sign in with QR or phone";
        if (row == 1U) return "Name, username, bio";
        if (row == 2U) return "Removes this computer's session";
    } else if (app->settings_page == 5) {
        if (row == 0U) return app->notify_toasts ? "On \xC2\xB7 skips muted and open chats" : "Off";
        if (row == 1U) return app->notify_sound ? "On" : "Off";
        if (row < NOTIFY_ROW_BACK) {
            if (!app->notify_events[row - NOTIFY_ROW_EVENTS]) return "Off";
            return row == NOTIFY_ROW_EVENTS + NOTIFY_MENTIONS ? "On \xC2\xB7 also in muted chats" : "On";
        }
    } else if (app->settings_page == PAGE_CHATS) {
        if (row == 0U) return app->preview_before_send ? "On" : "Off \xC2\xB7 one click sends";
    } else if (app->settings_page == PAGE_PERFORMANCE) {
        if (row == PERFORMANCE_MEASURE && app->benchmark_thread != NULL) return "Measuring\xE2\x80\xA6";
        return row < PERFORMANCE_ROWS ? performance_detail(&app->performance, (PerformanceRow)row, buffer, sizeof(buffer)) : "";
    } else if (app->settings_page == PAGE_STORAGE) {
        if (row == STORAGE_ROW_LIMIT) return storage_limit_text(app, buffer, sizeof(buffer));
        if (row == STORAGE_ROW_AGE) return storage_age_text(app);
        if (row == STORAGE_ROW_SAVE) return app->demo_mode ? "/home/you/Downloads/" : save_folder(app, buffer, sizeof(buffer));
        if (row >= STORAGE_ROW_KINDS && row <= STORAGE_ROW_ALL) {
            char size[32];
            const int64_t bytes = row == STORAGE_ROW_ALL ? storage_total(app) : app->storage_bytes[row - STORAGE_ROW_KINDS];
            if (!app->storage_known) return app->authenticated ? "Counting\xE2\x80\xA6" : "";
            snprintf(buffer, sizeof(buffer), app->settings_confirm == (int)row + 1 ? "Enter again deletes %s" : "%s",
                     storage_size_text(bytes, size, sizeof(size)));
            return buffer;
        }
        if (row == STORAGE_ROW_FREE) {
            if (app->storage_known && app->storage_free >= 0) return storage_size_text(app->storage_free * 1024 * 1024, buffer, sizeof(buffer));
            return "";
        }
        if (row == STORAGE_ROW_MEMORY)
            snprintf(buffer, sizeof(buffer), "%.1f of %zu MB", (double)media_cache_bytes(app) / (1024.0 * 1024.0), app->media_budget / (1024U * 1024U));
        else if (row == STORAGE_ROW_CHATS) snprintf(buffer, sizeof(buffer), "%zu", app->chat_count);
        else if (row == STORAGE_ROW_CONNECTION) return connection_text(app);
        else if (row == STORAGE_ROW_TDLIB) return "1.8.67";
        else return "";
        return buffer;
    }
    return "";
}

static const char *settings_page_title(const App *app)
{
    if (app->settings_page == 1) return "Visual settings";
    if (app->settings_page == 2) return "Controls";
    if (app->settings_page == 3) return "Telegram account";
    if (app->settings_page == 4) return "About TinyTG";
    if (app->settings_page == 5) return "Notifications";
    if (app->settings_page == PAGE_CHATS) return "Chats";
    if (app->settings_page == PAGE_STORAGE) return "Storage and diagnostics";
    if (app->settings_page == PAGE_PERFORMANCE) return "Performance";
    return "Settings";
}

static void back_to_main(App *app, size_t row)
{
    settings_open_page(app, 0);
    app->settings_selected = row;
}

void settings_activate(App *app, int direction)
{
    const size_t row = app->settings_selected;
    if (app->settings_page == 0) {
        static const int pages[] = {1, PAGE_CHATS, 5, PAGE_PERFORMANCE, PAGE_STORAGE, 2, 3, 4};
        if (row >= 8U) { app->running = false; return; }
        settings_open_page(app, pages[row]);
    } else if (app->settings_page == 1) {
        if (row == 0U) {
            app->compact_rows = direction == 0 ? !app->compact_rows : direction > 0;
        } else if (row == 1U) {
            const int step = direction == 0 ? 1 : direction;
            app->font_scale_index = (app->font_scale_index + step + 3) % 3;
            if (!load_font(app)) notify_error(app, "Could not reload the selected font size.");
        } else if (row == 2U) {
            app->reduced_motion = direction == 0 ? !app->reduced_motion : direction > 0;
        } else if (row == 3U) {
            app->compact_rows = false;
            app->font_scale_index = 1;
            app->reduced_motion = false;
            (void)load_font(app);
        } else back_to_main(app, 0U);
        save_settings(app);
    } else if (app->settings_page == 5) {
        if (row == 0U) app->notify_toasts = direction == 0 ? !app->notify_toasts : direction > 0;
        else if (row == 1U) app->notify_sound = direction == 0 ? !app->notify_sound : direction > 0;
        else if (row < NOTIFY_ROW_BACK) {
            int *event = &app->notify_events[row - NOTIFY_ROW_EVENTS];
            *event = direction == 0 ? !*event : direction > 0;
        } else back_to_main(app, 2U);
        save_settings(app);
    } else if (app->settings_page == PAGE_CHATS) {
        if (row == 0U) {
            app->preview_before_send = direction == 0 ? !app->preview_before_send : direction > 0;
            save_settings(app);
        } else back_to_main(app, 1U);
    } else if (app->settings_page == PAGE_PERFORMANCE) {
        if (row >= PERFORMANCE_ROWS) { back_to_main(app, 3U); return; }
        if (row == PERFORMANCE_MEASURE) { settings_measure(app); return; }
        performance_step(&app->performance, (PerformanceRow)row, direction);
        apply_performance(app);
        save_settings(app);
    } else if (app->settings_page == PAGE_STORAGE) {
        if (row == STORAGE_ROW_LIMIT) {
            if (direction != 0 || !storage_finish_typing(app)) storage_step_limit(app, direction);
            save_settings(app);
        } else if (row == STORAGE_ROW_AGE) {
            storage_step_age(app, direction);
            save_settings(app);
        } else if (row == STORAGE_ROW_SAVE) {
            save_folder_step(app, direction);
            save_settings(app);
        } else if (row <= STORAGE_ROW_ALL) {
            const int64_t bytes = row == STORAGE_ROW_ALL ? storage_total(app) : app->storage_bytes[row - STORAGE_ROW_KINDS];
            if (!app->storage_known || bytes == 0) return;
            if (app->settings_confirm != (int)row + 1) { app->settings_confirm = (int)row + 1; return; }
            app->settings_confirm = 0;
            storage_clear(app, row == STORAGE_ROW_ALL ? STORAGE_KINDS : (int)(row - STORAGE_ROW_KINDS));
            app->storage_known = false;
        } else if (row == STORAGE_ROW_BACK) back_to_main(app, 4U);
    } else if (app->settings_page == 3) {
        if (row == 1U) {
            app->settings_open = false;
            open_my_profile(app);
        } else if (row == 2U && app->authenticated) {
            app->settings_open = false;
            app->leave_confirmation = true;
            app->leave_confirm_selected = false;
            app->confirm_sign_out = true;
            app->confirm_moderation = 0;
            app->leave_chat_id = 0;
        } else if (row == 3U) back_to_main(app, 6U);
    } else back_to_main(app, app->settings_page == 2 ? 5U : 7U);
}

static void settings_geometry(App *app, float width, float height, Box *panel, float *row_height)
{
    const ChatLayout layout = app->layout;
    const float w = fminf(px(app, 620.0f), width - px(app, 40.0f));
    const float top = layout.status.h + px(app, 12.0f);
    *panel = (Box){(width - w) * 0.5f, top, w, height - layout.footer.h - px(app, 12.0f) - top};
    *row_height = fminf(px(app, 50.0f), fmaxf(px(app, 36.0f), (panel->h - px(app, 80.0f)) / fmaxf(6.0f, (float)settings_row_count(app))));
}

void draw_settings(App *app, float width, float height)
{
    const ChatLayout layout = app->layout;
    fill(app, 0.0f, 0.0f, width, height, C_BG);
    draw_status_bar(app, &layout);
    Box panel;
    float row_height = 0.0f;
    settings_geometry(app, width, height, &panel, &row_height);
    char title[64];
    upper_copy(title, sizeof(title), settings_page_title(app));
    const Box body = draw_window(app, panel.x, panel.y, panel.w, panel.h, title, true, 0.0f);
    fill(app, body.x, body.y, body.w, body.h, C_CANVAS);
    const float pad = px(app, 12.0f);
    const float back_w = pixel_width(app, "\xE2\x97\x80 BACK") + px(app, 18.0f);
    draw_button(app, body.x + pad, body.y + pad, back_w, px(app, 24.0f), "\xE2\x97\x80 BACK", C_PANEL);
    add_hit(app, body.x + pad, body.y + pad, back_w, px(app, 24.0f), HIT_SETTINGS_BACK, 0, 0U);
    const float first_y = body.y + pad + px(app, 36.0f);
    const size_t rows = settings_row_count(app);
    const size_t visible = (size_t)fmaxf(1.0f, floorf((body.y + body.h - first_y) / row_height));
    if (app->settings_selected < app->settings_scroll) app->settings_scroll = app->settings_selected;
    if (app->settings_selected >= app->settings_scroll + visible) app->settings_scroll = app->settings_selected + 1U - visible;
    if (rows <= visible) app->settings_scroll = 0U;
    else if (app->settings_scroll > rows - visible) app->settings_scroll = rows - visible;
    if (rows > visible) {
        char range[48];
        snprintf(range, sizeof(range), "%zu-%zu OF %zu", app->settings_scroll + 1U, app->settings_scroll + visible, rows);
        draw_pixel(app, range, body.x + body.w - pad - pixel_width(app, range), body.y + pad + px(app, 8.0f), C_TEXT);
    }
    const float box_h = row_height - px(app, 6.0f);
    const size_t drawn = SDL_min(rows, app->settings_scroll + visible);
    for (size_t row = app->settings_scroll; row < drawn; ++row) {
        const float y = first_y + (float)(row - app->settings_scroll) * row_height;
        boxed(app, body.x + pad, y, body.w - pad * 2.0f, box_h,
              pointer_in(app, body.x + pad, y, body.w - pad * 2.0f, box_h) ? C_ACCENT : C_PANEL);
    }
    const float at = motion_slide(app, SLIDE_SETTINGS, app->settings_page, (float)app->settings_selected) - (float)app->settings_scroll;
    boxed(app, body.x + pad, first_y + SDL_clamp(at, 0.0f, (float)(visible - 1U)) * row_height, body.w - pad * 2.0f, box_h, C_ACCENT);
    for (size_t row = app->settings_scroll; row < drawn; ++row) {
        const float y = first_y + (float)(row - app->settings_scroll) * row_height;
        const float h = row_height - px(app, 6.0f);
        const bool selected = row == app->settings_selected;
        char number[8];
        snprintf(number, sizeof(number), "%u", (unsigned)(row + 1U));
        draw_pixel(app, number, body.x + pad + px(app, 10.0f), y + (h - pixel_height(app)) * 0.5f, C_TEXT);
        const float label_x = body.x + pad + px(app, 30.0f);
        const float split = body.x + body.w * 0.54f;
        draw_fitted(app, app->font_bold, settings_row_label(app, row), label_x, y + (h - font_line(app->font_bold)) * 0.5f,
                    split - label_x - px(app, 8.0f), C_TEXT, false);
        draw_fitted(app, app->font_small, settings_row_detail(app, row), split, y + (h - font_line(app->font_small)) * 0.5f,
                    body.x + body.w - pad - px(app, 10.0f) - split, C_TEXT, true);
        add_hit(app, body.x + pad, y, body.w - pad * 2.0f, h, HIT_SETTINGS_ROW, 0, row);
        if (selected) focus_outline(app, body.x + pad, y, body.w - pad * 2.0f, h);
    }
    if (app->settings_page == 4) {
        const float y = first_y + row_height + px(app, 8.0f);
        draw_small(app, "Standalone Linux desktop client", body.x + pad, y, C_TEXT);
        draw_small(app, "TDLib 1.8.67 \xC2\xB7 SDL3 \xC2\xB7 version " TINYTG_VERSION, body.x + pad, y + px(app, 22.0f), C_TEXT);
    }
    draw_footer(app, &layout, app->settings_page == 1 || app->settings_page >= 5 ? "\xE2\x8F\x8E CHANGE   \xE2\x86\x90\xE2\x86\x92 ADJUST   \xE2\x86\x91\xE2\x86\x93 MOVE   ESC BACK"
                                                      : "\xE2\x8F\x8E OPEN   \xE2\x86\x91\xE2\x86\x93 MOVE   ESC BACK");
}
