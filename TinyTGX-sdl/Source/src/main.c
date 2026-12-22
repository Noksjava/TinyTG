#include "app.h"
#include "actions.h"
#include "media.h"
#include "demo.h"
#include "file_picker.h"
#include "input.h"
#include "chat_actions.h"
#include "console.h"
#include "compose.h"
#include "playback.h"
#include "view_playback.h"
#include "notify.h"
#include "forward.h"
#include "motion.h"
#include "profile.h"
#include "layout.h"
#include "requests.h"
#include "state.h"
#include "text.h"
#include "ui.h"
#include "updates.h"
#include "view_auth.h"
#include "view_chats.h"
#include "view_overlays.h"
#include "view_settings.h"
#include "storage.h"
#include "viewer.h"
#include "view_profile.h"
#include "threads.h"
#include "frame_stats.h"

static bool app_init(App *app);
static void capture_screenshot(App *app);
static void render(App *app);
static void app_run(App *app);
static void app_destroy(App *app);

static bool app_init(App *app)
{
    memset(app, 0, sizeof(*app));
    app->running = true;
    const char *demo = getenv("TINYTG_DEMO");
    app->demo_mode = demo != NULL && demo[0] != '\0' && strcmp(demo, "0") != 0;
    if (app->demo_mode) SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    copy_text(app->screenshot_path, sizeof(app->screenshot_path), getenv("TINYTG_SCREENSHOT"));
    app->keyboard_mode = true;
    app->font_scale_index = 1;
    copy_text(app->auth_state, sizeof(app->auth_state), "Connecting to TDLib...");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL initialization failed: %s", SDL_GetError());
        return false;
    }
    if (!TTF_Init()) {
        SDL_Log("SDL_ttf initialization failed: %s", SDL_GetError());
        SDL_Quit();
        return false;
    }
    int window_width = 1280;
    int window_height = 800;
    SDL_Rect display_bounds;
    if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &display_bounds)) {
        window_width = (int)fminf(1280.0f, fmaxf(640.0f, (float)display_bounds.w - 24.0f));
        window_height = (int)fminf(800.0f, fmaxf(480.0f, (float)display_bounds.h - 64.0f));
    }
    const char *forced_size = getenv("TINYTG_WINDOW_SIZE");
    int forced_width = 0, forced_height = 0;
    if (forced_size && sscanf(forced_size, "%dx%d", &forced_width, &forced_height) == 2 &&
        forced_width >= 320 && forced_height >= 240) {
        window_width = forced_width;
        window_height = forced_height;
    }
    app->window = SDL_CreateWindow("TinyTG", window_width, window_height,
                                   SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (app->window == NULL) {
        SDL_Log("Window creation failed: %s", SDL_GetError());
        TTF_Quit();
        SDL_Quit();
        return false;
    }
    app->file_event_type = SDL_RegisterEvents(1);
    app->wake_event_type = SDL_RegisterEvents(1);
    app->notify_toasts = true;
    app->notify_sound = true;
    for (size_t i = 0U; i < NOTIFY_EVENTS; ++i) app->notify_events[i] = 1;
    app->storage_limit_mb = 512;
    app->video_volume = 100;
    performance_defaults(&app->performance);
    char *preferences = app->demo_mode ? NULL : SDL_GetPrefPath("TinyTG", "SDL");
    if (preferences != NULL) {
        snprintf(app->draft_path, sizeof(app->draft_path), "%sdrafts.dat", preferences);
        snprintf(app->settings_path, sizeof(app->settings_path), "%ssettings.dat", preferences);
        snprintf(app->positions_path, sizeof(app->positions_path), "%spositions.dat", preferences);
        snprintf(app->frames_path, sizeof(app->frames_path), "%sframes/", preferences);
        snprintf(app->emoji_path, sizeof(app->emoji_path), "%semoji.dat", preferences);
        SDL_free(preferences);
        load_drafts(app);
        load_settings(app);
        load_reading_positions(app);
        load_recent_emoji(app);
    }
    performance_configure(&app->performance);
    if (!app->demo_mode && app->performance.measured_preset == 0) settings_measure(app);
    app->renderer = SDL_CreateRenderer(app->window, NULL);
    if (app->renderer == NULL) {
        SDL_Log("Renderer creation failed: %s", SDL_GetError());
        SDL_DestroyWindow(app->window);
        TTF_Quit();
        SDL_Quit();
        return false;
    }
    if (app->file_event_type == UINT32_MAX) {
        copy_text(app->status, sizeof(app->status), "Could not register the SDL file-picker event.");
        return false;
    }
    (void)SDL_SetWindowMouseGrab(app->window, false);
    (void)SDL_SetWindowRelativeMouseMode(app->window, false);
    (void)SDL_SetCursor(SDL_GetDefaultCursor());
    (void)SDL_SetEventEnabled(SDL_EVENT_MOUSE_MOTION, true);
    (void)SDL_ShowCursor();
#ifdef TINYTG_DIRECT_INPUT
    direct_input_start();
#endif
    (void)SDL_SetRenderVSync(app->renderer, 1);
    (void)load_font(app);
    media_init(app);
    if (app->demo_mode) {
        SDL_StartTextInput(app->window);
        return true;
    }
    app->td = td_client_start();
    if (app->td == NULL) {
        copy_text(app->status, sizeof(app->status), "Could not start the TDLib worker thread.");
        return false;
    }
    SDL_StartTextInput(app->window);
    return true;
}

static void capture_screenshot(App *app)
{
    if (app->screenshot_path[0] == '\0' || app->frame_counter < 45U) return;
    SDL_Surface *surface = SDL_RenderReadPixels(app->renderer, NULL);
    if (surface) {
        if (!IMG_SavePNG(surface, app->screenshot_path)) SDL_Log("Screenshot failed: %s", SDL_GetError());
        else SDL_Log("Screenshot saved to %s", app->screenshot_path);
        SDL_DestroySurface(surface);
    }
    app->screenshot_path[0] = '\0';
    app->running = false;
}

static void render(App *app)
{
    int width = 0;
    int height = 0;
    SDL_GetRenderOutputSize(app->renderer, &width, &height);
    const float w = (float)width;
    const float h = (float)height;
    app->layout = compute_layout(app, w, h);
    app->hit_count = 0U;
    ++app->frame_counter;
    if (!app->motion_frozen) app->motion_now = SDL_GetTicks();
    SDL_SetRenderDrawBlendMode(app->renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(app->renderer, C_BG.r, C_BG.g, C_BG.b, C_BG.a);
    SDL_RenderClear(app->renderer);
    if (app->file_picker_open) {
        draw_file_picker(app, w, h);
    } else {
        if (app->settings_open) draw_settings(app, w, h);
        else if (app->authenticated) draw_chat_ui(app, w, h);
        else draw_auth(app, w, h);
        motion_window_begin(app, WINDOW_READER);
        if (!app->settings_open && app->reader_message_id != 0) {
            app->hit_count = 0U;
            draw_message_reader(app, w, h);
        }
        motion_window_end(app);
        motion_window_begin(app, WINDOW_VIEWER);
        if (app->photo_viewer_open) {
            app->hit_count = 0U;
            draw_photo_viewer(app, w, h);
        }
        motion_window_end(app);
        motion_window_begin(app, WINDOW_PLAYER);
        if (app->video_open) {
            app->hit_count = 0U;
            draw_video_player(app, w, h);
        }
        motion_window_end(app);
        draw_toasts(app, w, h);
    }
    draw_frame_overlay(app, w, h);
    capture_screenshot(app);
    frame_mark(app, FRAME_DRAW);
    SDL_RenderPresent(app->renderer);
    frame_mark(app, FRAME_PRESENT);
}

static bool motion_pending(const App *app)
{
    return app->scroll_pending != 0.0f || app->scroll_velocity != 0.0f || app->chat_scroll != app->chat_scroll_target ||
           app->toast_count > 0U || app->audio != NULL || app->video_open;
}

static Uint64 update_budget(const App *app)
{
    const float refresh = app->frames.refresh_ms;
    const float spare = refresh - app->frames.last_cost_ms - 3.0f;
    return (Uint64)(SDL_clamp(spare, 1.5f, refresh) * 1e6f);
}

static void pace_frame(App *app)
{
    const Uint64 spent = SDL_GetTicksNS() - app->frames.start_ns;
    if (app->demo_mode && !app->demo_bench) {
        if (spent < 8000000ULL) SDL_DelayNS(8000000ULL - spent);
        return;
    }
    if (app->frames.vsync) return;
    const Uint64 period = (Uint64)(app->frames.refresh_ms * 1e6f);
    if (spent < period) SDL_DelayPrecise(period - spent);
}

static void app_run(App *app)
{
    frame_stats_init(app);
    td_client_set_wake(app->td, app->wake_event_type);
    while (app->running) {
        frame_begin(app);
        bool active = false;
        console_guard_poll();
#ifdef TINYTG_DIRECT_INPUT
        SDL_PumpEvents();
        direct_input_poll(app->window);
#endif
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            active = true;
            if (event.type == SDL_EVENT_QUIT) app->running = false;
            else if (event.type == app->file_event_type) {
                send_media_file(app, event.user.data1,
                    (int)(intptr_t)event.user.data2, app->file_send_chat_id,
                    app->file_send_caption);
                SDL_free(event.user.data1);
            }
            else if (event.type == SDL_EVENT_TEXT_INPUT && !app->file_picker_open && !app->settings_open && !app->misc_open && app->reader_message_id == 0 &&
                     !app->chat_menu_open && !app->leave_confirmation &&
                     !app->photo_viewer_open && !app->video_open) {
                const bool is_q = strcmp(event.text.text, "q") == 0 ||
                                  strcmp(event.text.text, "Q") == 0;
                if (app->ignore_slash_text && strcmp(event.text.text, "/") == 0) {
                    app->ignore_slash_text = false;
                    continue;
                }
                app->ignore_slash_text = false;
                if (app->ignore_digit_text && event.text.text[0] >= '0' && event.text.text[0] <= '9') {
                    app->ignore_digit_text = false;
                    continue;
                }
                if (app->forward_open) {
                    forward_text(app, event.text.text);
                } else if (app->picker_open) {
                    picker_text(app, event.text.text);
                } else if (app->profile_open) {
                    if (app->profile_editing) profile_edit_text(app, event.text.text);
                } else if (app->message_search_focused) {
                    const size_t used = strlen(app->message_query);
                    const size_t incoming = strlen(event.text.text);
                    if (used + incoming < sizeof(app->message_query))
                        memcpy(app->message_query + used, event.text.text, incoming + 1U);
                } else if (app->search_focused) {
                    const size_t used = strlen(app->search);
                    const size_t incoming = strlen(event.text.text);
                    if (used + incoming < sizeof(app->search))
                        memcpy(app->search + used, event.text.text, incoming + 1U);
                    chat_search_changed(app);
                } else if ((!app->authenticated && app->auth_selected == 0U) ||
                           (app->authenticated && app->composer_editing && !app->message_action_open &&
                            !app->delete_confirmation && !app->photo_viewer_open && !app->message_search_open)) {
                    if (app->ignore_q_text && is_q) { app->ignore_q_text = false; continue; }
                    append_input(app, event.text.text);
                    remember_active_draft(app, false);
                    if (app->authenticated) note_typing(app);
                }
                app->ignore_q_text = false;
            }
            else if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_F &&
                     (event.key.mod & SDL_KMOD_CTRL) != 0 && (event.key.mod & SDL_KMOD_SHIFT) != 0)
                app->frames.overlay = !app->frames.overlay;
            else if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_Q &&
                     (event.key.mod & SDL_KMOD_CTRL) != 0 &&
                     (event.key.mod & SDL_KMOD_ALT) != 0) app->running = false;
            else if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_E && (event.key.mod & SDL_KMOD_CTRL) != 0 &&
                     app->authenticated && app->active_chat_id != 0 && !app->settings_open && !app->file_picker_open &&
                     !app->profile_open && !app->chat_menu_open && !app->photo_viewer_open && !app->video_open && !app->forward_open) {
                app->keyboard_mode = true;
                toggle_picker(app);
            }
            else if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_F2 && app->toast_count > 0U) {
                if ((event.key.mod & SDL_KMOD_SHIFT) != 0) notify_dismiss(app, 0U);
                else notify_open(app, 0U);
            }
            else if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_COMMA && (event.key.mod & SDL_KMOD_CTRL) != 0)
                open_settings(app);
            else if (event.type == SDL_EVENT_KEY_DOWN && app->authenticated && !app->settings_open &&
                     !app->file_picker_open && app->reader_message_id == 0 && !app->message_action_open &&
                     !app->photo_viewer_open && !app->misc_open && !app->delete_confirmation &&
                     app->details_message_id == 0 && !app->forward_open && !app->picker_open &&
                     ((event.key.key == SDLK_F && (event.key.mod & SDL_KMOD_CTRL) != 0) ||
                      (event.key.key == SDLK_SLASH && !app->composer_editing && !app->search_focused &&
                       !app->message_search_focused && !app->message_search_open))) {
                app->ignore_slash_text = event.key.key == SDLK_SLASH;
                if (app->active_chat_id != 0 && app->keyboard_focus >= FOCUS_HEADER) {
                    activate_header(app, 3U);
                    continue;
                }
                app->chat_search_open = true;
                set_keyboard_focus(app, FOCUS_CHAT_QUERY, 0U);
                app->search_focused = true;
                app->message_search_focused = false;
                app->selected_chat = 0U;
                app->chat_scroll = 0.0f;
            }
            else if (event.type == SDL_EVENT_KEY_DOWN) handle_key(app, event.key.key);
            else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                     event.button.button == SDL_BUTTON_LEFT) {
                app->mouse_left_down = true;
                begin_mouse_press(app, event.button.x, event.button.y);
            } else if (event.type == SDL_EVENT_MOUSE_BUTTON_UP &&
                       event.button.button == SDL_BUTTON_LEFT) {
                app->mouse_left_down = false;
                finish_mouse_press(app, &event.button);
            } else if (event.type == SDL_EVENT_MOUSE_BUTTON_UP &&
                       event.button.button == SDL_BUTTON_RIGHT) handle_mouse_button(app, &event.button);
            else if (event.type == SDL_EVENT_MOUSE_MOTION) {
                app->pointer_seen = true;
                (void)window_to_render_coordinates(app, event.motion.x, event.motion.y,
                                                   &app->pointer_x, &app->pointer_y);
                viewer_touch(app);
                update_mouse_drag(app, app->pointer_x, app->pointer_y);
            }
            else if (event.type == SDL_EVENT_MOUSE_WHEEL) {
                app->keyboard_mode = false;
                int render_width = 0, render_height = 0;
                SDL_GetRenderOutputSize(app->renderer, &render_width, &render_height);
                app->pointer_seen = true;
                (void)window_to_render_coordinates(app, event.wheel.mouse_x, event.wheel.mouse_y,
                                                   &app->pointer_x, &app->pointer_y);
                float wheel_y = event.wheel.y;
                if (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) wheel_y = -wheel_y;
                if (app->photo_viewer_open) {
                    if (wheel_y != 0.0f) viewer_zoom_by(app, powf(1.15f, wheel_y), app->pointer_x, app->pointer_y);
                    continue;
                }
                if (app->video_open) {
                    if (wheel_y != 0.0f) video_set_volume(app, app->video_volume + (wheel_y > 0.0f ? 5 : -5));
                    viewer_touch(app);
                    continue;
                }
                if (app->file_picker_open) {
                    const size_t step = (size_t)fmaxf(1.0f, ceilf(fabsf(wheel_y) * 3.0f));
                    if (wheel_y > 0.0f) app->file_choice_selected = app->file_choice_selected > step ? app->file_choice_selected - step : 0U;
                    else if (wheel_y < 0.0f && app->file_choice_count)
                        app->file_choice_selected = SDL_min(app->file_choice_count - 1U, app->file_choice_selected + step);
                    reveal_file_choice(app, (float)render_height);
                    continue;
                }
                if (app->settings_open || app->misc_open) continue;
                if (app->forward_open) {
                    if (wheel_y != 0.0f) forward_key(app, app->forward_focus == FORWARD_LIST ? (wheel_y > 0.0f ? SDLK_UP : SDLK_DOWN) : SDLK_UNKNOWN);
                    continue;
                }
                if (app->picker_open) {
                    const Box area = app->picker_area;
                    if (app->pointer_x >= area.x && app->pointer_x < area.x + area.w &&
                        app->pointer_y >= area.y && app->pointer_y < area.y + area.h) {
                        picker_scroll_rows(app, wheel_y > 0.0f ? -1 : 1);
                        continue;
                    }
                }
                if (app->reader_message_id != 0) {
                    app->reader_scroll -= wheel_y * 80.0f;
                    continue;
                }
                if (wheel_y != 0.0f && app->authenticated && app->pointer_x < app->layout.right.x) {
                    scroll_chats(app, -wheel_y * app->layout.row_height * 2.0f);
                } else if (wheel_y != 0.0f && app->authenticated && app->active_chat_id != 0 && app->topics_open) {
                    scroll_topics(app, -wheel_y * px(app, 84.0f));
                } else if (wheel_y != 0.0f && app->authenticated &&
                           app->active_chat_id != 0) {
                    const float pending = app->scroll_pending + wheel_y * px(app, 84.0f);
                    app->scroll_velocity = 0.0f;
                    app->scroll_pending = SDL_clamp(pending, -app->layout.messages.h * 2.0f, app->layout.messages.h * 2.0f);
                }
            }
        }
        float mouse_x = 0.0f;
        float mouse_y = 0.0f;
        const SDL_MouseButtonFlags mouse_buttons = SDL_GetMouseState(&mouse_x, &mouse_y);
        const char *video_driver = SDL_GetCurrentVideoDriver();
        bool pointer_in_window = SDL_GetMouseFocus() == app->window;
        if (video_driver != NULL && strcmp(video_driver, "x11") == 0) {
            float global_x = 0.0f;
            float global_y = 0.0f;
            (void)SDL_GetGlobalMouseState(&global_x, &global_y);
            int window_x = 0;
            int window_y = 0;
            int border_top = 0;
            int border_left = 0;
            int border_bottom = 0;
            int border_right = 0;
            int window_width = 0;
            int window_height = 0;
            SDL_GetWindowPosition(app->window, &window_x, &window_y);
            SDL_GetWindowBordersSize(app->window, &border_top, &border_left,
                                     &border_bottom, &border_right);
            SDL_GetWindowSize(app->window, &window_width, &window_height);
            mouse_x = global_x - (float)(window_x + border_left);
            mouse_y = global_y - (float)(window_y + border_top);
            pointer_in_window = mouse_x >= 0.0f && mouse_x < (float)window_width &&
                                mouse_y >= 0.0f && mouse_y < (float)window_height;
        }
        if (pointer_in_window) {
            float render_x = 0.0f;
            float render_y = 0.0f;
            if (window_to_render_coordinates(app, mouse_x, mouse_y, &render_x, &render_y) &&
                (!app->pointer_seen || fabsf(render_x - app->pointer_x) > 0.5f ||
                 fabsf(render_y - app->pointer_y) > 0.5f)) {
                viewer_touch(app);
                app->pointer_seen = true;
                app->pointer_x = render_x;
                app->pointer_y = render_y;
            }
        }
        const bool left_down = (mouse_buttons & SDL_BUTTON_LMASK) != 0U;
        const bool mouse_focus = (SDL_GetWindowFlags(app->window) & SDL_WINDOW_MOUSE_FOCUS) != 0U;
        if (left_down && mouse_focus && !app->mouse_left_down) {
            app->mouse_left_down = true;
            begin_mouse_press(app, mouse_x, mouse_y);
            app->mouse_press_polled = true;
        } else if (left_down && app->mouse_left_down) {
            update_mouse_drag(app, app->pointer_x, app->pointer_y);
        } else if (!left_down && app->mouse_left_down) {
            if (app->mouse_press_polled) {
                SDL_MouseButtonEvent polled_button;
                memset(&polled_button, 0, sizeof(polled_button));
                polled_button.button = SDL_BUTTON_LEFT;
                polled_button.x = mouse_x;
                polled_button.y = mouse_y;
                app->mouse_left_down = false;
                finish_mouse_press(app, &polled_button);
            }
        }
        frame_mark(app, FRAME_INPUT);
        if (process_td_events(app, update_budget(app))) active = true;
        frame_mark(app, FRAME_UPDATES);
        history_watchdog(app, SDL_GetTicks());
        global_search_tick(app, SDL_GetTicks());
        notify_frame(app, SDL_GetTicks());
        animate_chat_scroll(app);
        playback_frame(app);
        settings_frame(app);
        storage_frame(app);
        if (app->td_restart) {
            app->td_restart = false;
            app->signing_out = false;
            if (app->td != NULL) td_client_stop(app->td);
            reset_account_state(app);
            playback_shutdown(app);
            media_shutdown(app);
            media_init(app);
            app->td = td_client_start();
            td_client_set_wake(app->td, app->wake_event_type);
            copy_text(app->status, sizeof(app->status), app->td != NULL ? "Signed out." : "Could not restart TDLib.");
        }
        if (app->drafts_dirty && SDL_GetTicks() - app->draft_save_tick > 1000U) {
            save_drafts(app);
            app->draft_save_tick = SDL_GetTicks();
        }
        if (app->positions_dirty && SDL_GetTicks() - app->draft_save_tick > 1000U) {
            save_reading_positions(app);
            app->draft_save_tick = SDL_GetTicks();
        }
        if (app->demo_mode) demo_tick(app);
        frame_mark(app, FRAME_WORK);
        const Uint64 since_draw = SDL_GetTicksNS() - app->frames.last_draw_ns;
        const bool draw = app->demo_mode || active || app->frames.busy || app->frames.overlay || motion_pending(app) ||
                          app->frames.last_draw_ns == 0U || since_draw >= 250000000ULL;
        if (!draw) {
            app->frames.idle = true;
            ++app->frames.skipped;
            (void)SDL_WaitEventTimeout(NULL, (Sint32)SDL_max(1.0f, app->frames.refresh_ms));
            continue;
        }
        app->frames.busy = false;
        render(app);
        media_frame_end(app);
        const float *segments = app->frames.segment_ms[app->frames.head];
        app->frames.last_cost_ms = segments[FRAME_INPUT] + segments[FRAME_UPDATES] + segments[FRAME_WORK] + segments[FRAME_DRAW];
        frame_finish(app);
        pace_frame(app);
    }
}

static void app_destroy(App *app)
{
    if (app->benchmark_thread != NULL) SDL_WaitThread(app->benchmark_thread, NULL);
    viewer_shutdown();
    free(app->file_choices);
    clear_text_textures(app);
    clear_emoji_icons(app);
#ifdef TINYTG_DIRECT_INPUT
    direct_input_stop();
#endif
    remember_active_draft(app, true);
    remember_reading_position(app);
    save_reading_positions(app);
    save_recent_emoji(app);
    if (app->td != NULL) td_client_stop(app->td);
    notify_shutdown(app);
    playback_shutdown(app);
    media_shutdown(app);
    if (app->qr_code != NULL) QRcode_free(app->qr_code);
    close_fonts(app);
    if (app->renderer != NULL) SDL_DestroyRenderer(app->renderer);
    if (app->window != NULL) SDL_DestroyWindow(app->window);
    TTF_Quit();
    SDL_Quit();
    console_guard_stop();
}

int main(void)
{
    if (demo_run_cases()) return 0;
    console_guard_start();
    App *app = calloc(1U, sizeof(*app));
    if (app == NULL) return 1;
    if (!app_init(app)) {
        app_destroy(app);
        free(app);
        return 1;
    }
    if (app->demo_mode) {
        load_demo(app);
        demo_replay_keys(app);
    }
    app_run(app);
    console_guard_quitting();
    app_destroy(app);
    free(app);
    return 0;
}
