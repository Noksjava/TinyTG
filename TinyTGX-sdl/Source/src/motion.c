#include "motion.h"
#include "frame_stats.h"
#include "layout.h"
#include "state.h"
#include "text.h"
#include "ui.h"

#include <math.h>
#include <string.h>

enum { STEPS = 6, TYPING_MS = 6000, WINDOW_OPEN_MS = 160, WINDOW_CLOSE_MS = 130, SLIDE_MS = 110, REMOVE_MS = 160 };

static const uint64_t durations[MOTION_KINDS] = {
    [MOTION_ARRIVE] = 180U, [MOTION_REACTION] = 200U, [MOTION_BURST] = 250U,
    [MOTION_BADGE] = 220U, [MOTION_NUDGE] = 250U, [MOTION_SEND] = 200U
};

bool motion_on(const App *app)
{
    return !app->reduced_motion && app->performance.motion > 0 && (!app->demo_mode || app->motion_frozen || app->demo_bench);
}

bool motion_full(const App *app)
{
    return motion_on(app) && app->performance.motion > 1;
}

float motion_progress(const App *app, uint64_t tick, uint64_t duration)
{
    if (!motion_on(app)) return 1.0f;
    if (app->motion_frozen) return 0.5f; /* a picture of every animation half way, for the screen checks */
    const uint64_t spent = app->motion_now > tick ? app->motion_now - tick : 0U;
    if (spent >= duration) return 1.0f;
    frame_keep(app);
    const float linear = floorf((float)spent * (float)STEPS / (float)duration) / (float)STEPS;
    return 1.0f - (1.0f - linear) * (1.0f - linear);
}

float motion_bounce(float progress)
{
    return 4.0f * progress * (1.0f - progress);
}

void motion_add(App *app, MotionKind kind, int64_t key, size_t index)
{
    if (!motion_on(app)) return;
    MotionItem *item = motion_find(app, kind, key, index);
    if (item == NULL) {
        item = &app->motion_items[app->motion_next];
        app->motion_next = (app->motion_next + 1U) % MAX_MOTION_ITEMS;
    }
    *item = (MotionItem){.kind = kind, .active = true, .key = key, .index = index, .tick = app_ticks()};
}

MotionItem *motion_find(App *app, MotionKind kind, int64_t key, size_t index)
{
    for (size_t i = 0U; i < MAX_MOTION_ITEMS; ++i) {
        MotionItem *item = &app->motion_items[i];
        if (!item->active || item->kind != kind || item->key != key || item->index != index) continue;
        if (motion_progress(app, item->tick, durations[kind]) < 1.0f) return item;
        item->active = false;
        return NULL;
    }
    return NULL;
}

float motion_item(App *app, MotionKind kind, int64_t key, size_t index)
{
    const MotionItem *item = motion_find(app, kind, key, index);
    return item != NULL ? motion_progress(app, item->tick, durations[kind]) : 1.0f;
}

void motion_new_message(App *app, int64_t message_id)
{
    if (app->message_scroll > 0U || app->message_offset > 1.0f) {
        motion_add(app, MOTION_NUDGE, 0, 0U);
        return;
    }
    /* A burst of messages, such as after a reconnect, just appears. */
    size_t arriving = 0U;
    for (size_t i = 0U; i < MAX_MOTION_ITEMS; ++i) {
        const MotionItem *item = &app->motion_items[i];
        if (item->active && item->kind == MOTION_ARRIVE && motion_progress(app, item->tick, durations[MOTION_ARRIVE]) < 1.0f) ++arriving;
    }
    if (arriving < 3U) motion_add(app, MOTION_ARRIVE, message_id, 0U);
}

void motion_message_renamed(App *app, int64_t old_id, int64_t new_id)
{
    for (size_t i = 0U; i < MAX_MOTION_ITEMS; ++i)
        if (app->motion_items[i].kind == MOTION_ARRIVE && app->motion_items[i].key == old_id) app->motion_items[i].key = new_id;
}

void motion_message_removed(App *app, size_t index)
{
    if (!motion_on(app) || app->renderer == NULL || album_hidden(app, index)) return;
    Message *message = &app->messages[index];
    if (album_first(app, index) != index) return; /* the rest of the album stays */
    const int64_t below = index + 1U < app->message_count ? app->messages[album_lead(app, index + 1U)].id : 0;
    for (size_t i = 0U; i < MAX_MOTION_GHOSTS; ++i)
        if (app->motion_ghosts[i].below_id == message->id) app->motion_ghosts[i].below_id = below;
    const ChatLayout layout = current_layout(app);
    MessageGeometry geometry;
    message_geometry(app, message, &layout, &geometry);
    app->motion_ghosts[app->motion_ghost_next] = (MotionGhost){
        .below_id = below, .width = geometry.width, .height = geometry.height, .outgoing = message->outgoing, .tick = app_ticks()
    };
    app->motion_ghost_next = (app->motion_ghost_next + 1U) % MAX_MOTION_GHOSTS;
}

void motion_reactions(App *app, const Message *before, const Message *after)
{
    for (size_t i = 0U; i < after->reaction_count; ++i) {
        int total = 0;
        bool chosen = false;
        for (size_t k = 0U; k < before->reaction_count; ++k) {
            if (strcmp(before->reaction_emoji[k], after->reaction_emoji[i]) != 0) continue;
            total = before->reaction_total[k];
            chosen = before->reaction_chosen[k];
        }
        if (after->reaction_total[i] > total) motion_add(app, MOTION_REACTION, after->id, i);
        if (after->reaction_chosen[i] && !chosen && motion_full(app)) motion_add(app, MOTION_BURST, after->id, i);
    }
}

float motion_slide(App *app, MotionSlide slide, int key, float target)
{
    MotionSlideState *state = &app->motion_slides[slide];
    const bool fresh = state->key != key || app->frame_counter - state->frame > 1U || !motion_on(app);
    state->frame = app->frame_counter;
    state->key = key;
    if (fresh) {
        state->from = state->to = target;
        return target;
    }
    if (state->to != target) {
        state->from += (state->to - state->from) * motion_progress(app, state->tick, SLIDE_MS);
        state->to = target;
        state->tick = app->motion_now;
    }
    return state->from + (state->to - state->from) * motion_progress(app, state->tick, SLIDE_MS);
}

void motion_window_begin(App *app, MotionWindowId id)
{
    app->motion_window = &app->motion_windows[id];
    app->motion_window_drawn = false;
}

void motion_window_box(App *app, float x, float y, float width, float height)
{
    MotionWindow *window = app->motion_window;
    if (window == NULL || app->motion_window_drawn) return;
    app->motion_window_drawn = true;
    if (!window->open) window->tick = app->motion_now;
    window->open = true;
    window->box = (Box){x, y, width, height};
    if (!motion_full(app)) return;
    const float progress = motion_progress(app, window->tick, WINDOW_OPEN_MS);
    if (progress >= 1.0f) return;
    /* Grows a touch too far, then settles. */
    const float scale = progress < 0.9f ? 0.7f + 0.34f * progress / 0.9f : 1.02f;
    motion_scale(app, x + width * 0.5f, y + height * 0.5f, scale, NULL);
    app->motion_scaled = true;
}

void motion_window_end(App *app)
{
    MotionWindow *window = app->motion_window;
    app->motion_window = NULL;
    if (window == NULL) return;
    if (app->motion_scaled) motion_unscale(app, NULL);
    app->motion_scaled = false;
    if (app->motion_window_drawn) return;
    if (window->open) {
        window->open = false;
        window->closing = true;
        window->tick = app->motion_now;
    }
    if (!window->closing) return;
    const float progress = motion_progress(app, window->tick, WINDOW_CLOSE_MS);
    if (progress >= 1.0f) { window->closing = false; return; }
    /* The window is gone already; its outline folds up, as on old desktops. */
    const float scale = 1.0f - 0.7f * progress;
    const Box box = window->box;
    const float width = box.w * scale;
    const float height = box.h * scale;
    frame(app, box.x + (box.w - width) * 0.5f, box.y + (box.h - height) * 0.5f, width, height, px(app, 2.0f), C_LINE);
}

void motion_scale(App *app, float center_x, float center_y, float scale, const SDL_Rect *clip)
{
    int width = 0;
    int height = 0;
    SDL_GetRenderOutputSize(app->renderer, &width, &height);
    /* SDL gives the viewport in scaled units and clips to it, so it reaches past the screen. */
    const int left = (int)floorf(center_x * (1.0f - scale) / scale);
    const int top = (int)floorf(center_y * (1.0f - scale) / scale);
    const SDL_Rect view = {left, top, (int)((float)width / scale) - left + 2, (int)((float)height / scale) - top + 2};
    SDL_SetRenderScale(app->renderer, scale, scale);
    SDL_SetRenderViewport(app->renderer, &view);
    if (clip == NULL) return;
    const SDL_Rect inside = {(int)((float)clip->x / scale) - left, (int)((float)clip->y / scale) - top,
                             (int)((float)clip->w / scale), (int)((float)clip->h / scale)};
    SDL_SetRenderClipRect(app->renderer, &inside);
}

void motion_unscale(App *app, const SDL_Rect *clip)
{
    SDL_SetRenderScale(app->renderer, 1.0f, 1.0f);
    SDL_SetRenderViewport(app->renderer, NULL);
    SDL_SetRenderClipRect(app->renderer, clip);
}

Box motion_button(App *app, float x, float y, float width, float height)
{
    Box box = {x, y, width, height};
    if (!motion_on(app) || !pointer_in(app, x, y, width, height)) return box;
    const float step = px(app, 1.0f);
    if (app->mouse_left_down && app->mouse_press_pending) {
        box.x += step;
        box.y += step;
    } else {
        fill(app, x + step * 2.0f, y + step * 2.0f, width, height, C_LINE);
        box.x -= step;
        box.y -= step;
    }
    return box;
}

void motion_loading(App *app, const char *text, float x, float y, SDL_Color color)
{
    if (!motion_on(app)) {
        draw_pixel(app, text, x, y, color);
        return;
    }
    static const int ring[8][2] = {{0, 0}, {1, 0}, {2, 0}, {2, 1}, {2, 2}, {1, 2}, {0, 2}, {0, 1}};
    const float dot = px(app, 4.0f);
    const float pitch = px(app, 6.0f);
    const float left = x + (pixel_width(app, text) - pitch * 2.0f - dot) * 0.5f;
    const float top = y + (pixel_height(app) - pitch * 2.0f - dot) * 0.5f;
    frame_keep(app);
    const int lit = app->motion_frozen ? 2 : (int)(app->motion_now / 90U % 8U);
    for (int i = 0; i < 8; ++i) {
        const int behind = (lit - i + 8) % 8;
        const SDL_Color shade = behind == 0 ? C_ACCENT : (behind < 3 ? color : C_SOFT);
        fill(app, left + (float)ring[i][0] * pitch, top + (float)ring[i][1] * pitch, dot, dot, shade);
    }
}

static int64_t sender_of(const JsonValue *sender)
{
    const int64_t user = json_integer(json_get(sender, "user_id"), 0);
    return user != 0 ? user : json_integer(json_get(sender, "chat_id"), 0);
}

void typing_stopped(App *app, int64_t chat_id, int64_t sender_id)
{
    for (size_t i = 0U; i < MAX_TYPISTS; ++i)
        if (app->typists[i].chat_id == chat_id && app->typists[i].sender_id == sender_id) app->typists[i].chat_id = 0;
}

void typing_update(App *app, const JsonValue *update)
{
    const int64_t chat_id = json_integer(json_get(update, "chat_id"), 0);
    const int64_t sender_id = sender_of(json_get(update, "sender_id"));
    const char *action = json_string(json_get(json_get(update, "action"), "@type"));
    if (chat_id == 0 || sender_id == 0 || action == NULL || sender_id == app->my_user_id) return;
    typing_stopped(app, chat_id, sender_id);
    if (strcmp(action, "chatActionTyping") != 0) return;
    size_t oldest = 0U;
    for (size_t i = 0U; i < MAX_TYPISTS; ++i) {
        if (app->typists[i].chat_id == 0) { oldest = i; break; }
        if (app->typists[i].tick < app->typists[oldest].tick) oldest = i;
    }
    app->typists[oldest] = (Typist){chat_id, sender_id, app_ticks()};
}

bool typing_in(const App *app, int64_t chat_id)
{
    if (chat_id == 0) return false;
    const uint64_t now = app_ticks();
    for (size_t i = 0U; i < MAX_TYPISTS; ++i) {
        const Typist *typist = &app->typists[i];
        if (typist->chat_id == chat_id && (app->motion_frozen || now - typist->tick < TYPING_MS)) return true;
    }
    return false;
}

void draw_typing(App *app, float x, float y, float height)
{
    const float dot = px(app, 3.0f);
    const float pitch = px(app, 6.0f);
    fill(app, x, y + 1.0f, pitch * 3.0f + px(app, 5.0f), height - 2.0f, C_PANEL);
    frame_keep(app);
    const int raised = !motion_on(app) ? -1 : (app->motion_frozen ? 1 : (int)(app->motion_now / 160U % 4U));
    for (int i = 0; i < 3; ++i)
        fill(app, x + px(app, 4.0f) + (float)i * pitch, y + (height - dot) * 0.5f - (i == raised ? px(app, 3.0f) : 0.0f), dot, dot,
             i == raised ? C_ACCENT : C_LINE);
}
