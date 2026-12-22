#include "frame_stats.h"
#include "text.h"
#include "ui.h"

#include <math.h>
#include <stdlib.h>

static const SDL_Color segment_colors[FRAME_SEGMENTS] = {
    {120, 120, 120, 255}, {214, 120, 60, 255}, {150, 110, 200, 255}, {70, 140, 220, 255}, {90, 180, 110, 255}
};
static const char *segment_names[FRAME_SEGMENTS] = {"INPUT", "TDLIB", "WORK", "DRAW", "PRESENT"};

void frame_stats_init(App *app)
{
    FrameStats *stats = &app->frames;
    const SDL_DisplayMode *mode = app->window != NULL ? SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(app->window)) : NULL;
    stats->refresh_ms = mode != NULL && mode->refresh_rate > 1.0f ? 1000.0f / mode->refresh_rate : 1000.0f / 60.0f;
    int vsync = 0;
    stats->vsync = app->renderer != NULL && SDL_GetRenderVSync(app->renderer, &vsync) && vsync != 0;
    const char *log = getenv("TINYTG_FRAME_LOG");
    stats->log = log != NULL && log[0] != '\0' && log[0] != '0';
    app->frame_dt = 1.0f / 60.0f;
}

void frame_begin(App *app)
{
    FrameStats *stats = &app->frames;
    const Uint64 now = SDL_GetTicksNS();
    const Uint64 previous = stats->previous_start_ns;
    stats->start_ns = stats->mark_ns = now;
    stats->previous_start_ns = now;
    stats->current_text_renders = stats->current_uploads = stats->current_updates = 0U;
    stats->current_rects = stats->current_textures = 0U;
    for (size_t i = 0U; i < FRAME_SEGMENTS; ++i) stats->segment_ms[stats->head][i] = 0.0f;
    const bool resumed = stats->idle;
    stats->idle = false;
    if ((app->demo_mode && !app->demo_bench) || previous == 0U || resumed) {
        app->frame_dt = app->demo_mode && !app->demo_bench ? 1.0f / 60.0f : stats->refresh_ms / 1000.0f;
        return;
    }
    const float seconds = (float)(now - previous) / 1e9f;
    app->frame_dt = SDL_clamp(seconds, 0.001f, 0.05f);
}

void frame_mark(App *app, FrameSegment segment)
{
    FrameStats *stats = &app->frames;
    const Uint64 now = SDL_GetTicksNS();
    stats->segment_ms[stats->head][segment] += (float)(now - stats->mark_ns) / 1e6f;
    stats->mark_ns = now;
}

void frame_finish(App *app)
{
    FrameStats *stats = &app->frames;
    const size_t slot = stats->head;
    const Uint64 now = SDL_GetTicksNS();
    const float interval = (float)(now - stats->start_ns) / 1e6f;
    stats->interval_ms[slot] = interval;
    stats->text_renders[slot] = stats->current_text_renders;
    stats->uploads[slot] = stats->current_uploads;
    stats->updates[slot] = stats->current_updates;
    stats->rects[slot] = stats->current_rects;
    stats->textures[slot] = stats->current_textures;
    stats->head = (slot + 1U) % FRAME_HISTORY;
    if (stats->filled < FRAME_HISTORY) ++stats->filled;
    stats->last_draw_ns = now;
    if (!stats->log) return;
    stats->log_sum += interval;
    if (interval > stats->log_worst) stats->log_worst = interval;
    if (interval > stats->refresh_ms * 1.5f) ++stats->log_missed;
    ++stats->log_frames;
    if (stats->log_ns == 0U) stats->log_ns = now;
    if (now - stats->log_ns < 1000000000ULL) return;
    SDL_Log("frames %u avg %.1f ms worst %.1f ms missed %u skipped %u", stats->log_frames,
            (double)(stats->log_sum / (float)stats->log_frames), (double)stats->log_worst, stats->log_missed, stats->skipped);
    stats->log_ns = now;
    stats->log_sum = stats->log_worst = 0.0f;
    stats->log_frames = stats->log_missed = stats->skipped = 0U;
}

void frame_keep(const App *app)
{
    ((App *)app)->frames.busy = true;
}

float frame_scale(const App *app)
{
    return app->frame_dt > 0.0f ? app->frame_dt * 60.0f : 1.0f;
}

float frame_step(const App *app, float per_frame_factor)
{
    return 1.0f - powf(1.0f - per_frame_factor, frame_scale(app));
}

static int compare_floats(const void *a, const void *b)
{
    const float x = *(const float *)a;
    const float y = *(const float *)b;
    return (x > y) - (x < y);
}

static float percentile(float *sorted, size_t count, float fraction)
{
    if (count == 0U) return 0.0f;
    size_t index = (size_t)ceilf(fraction * (float)count);
    if (index > 0U) --index;
    return sorted[index < count ? index : count - 1U];
}

void draw_frame_overlay(App *app, float width, float height)
{
    FrameStats *stats = &app->frames;
    if (!stats->overlay || stats->filled == 0U) return;
    const float bar = px(app, 2.0f);
    const float graph_h = px(app, 66.0f);
    const float pad = px(app, 6.0f);
    const float line = pixel_height(app) + px(app, 4.0f);
    const float panel_w = bar * (float)FRAME_HISTORY + pad * 2.0f;
    const float panel_h = graph_h + pad * 3.0f + line * 3.0f;
    const float x = width - panel_w - px(app, 8.0f);
    const float y = height - panel_h - px(app, 30.0f);
    SDL_SetRenderDrawBlendMode(app->renderer, SDL_BLENDMODE_BLEND);
    fill(app, x, y, panel_w, panel_h, (SDL_Color){16, 16, 16, 225});
    const float scale = graph_h / (stats->refresh_ms * 3.0f);
    const float base = y + pad + graph_h;
    float sorted[FRAME_HISTORY];
    float latest[FRAME_SEGMENTS] = {0};
    unsigned missed = 0U;
    const size_t start = (stats->head + FRAME_HISTORY - stats->filled) % FRAME_HISTORY;
    for (size_t n = 0U; n < stats->filled; ++n) {
        const size_t i = (start + n) % FRAME_HISTORY;
        sorted[n] = stats->interval_ms[i];
        if (stats->interval_ms[i] > stats->refresh_ms * 1.5f) ++missed;
        float top = base;
        for (size_t s = 0U; s < FRAME_SEGMENTS; ++s) {
            const float h = fminf(stats->segment_ms[i][s] * scale, top - (y + pad));
            if (h <= 0.0f) continue;
            top -= h;
            fill(app, x + pad + (float)n * bar, top, bar, h, segment_colors[s]);
        }
        const float total = fminf(stats->interval_ms[i] * scale, graph_h);
        if (stats->interval_ms[i] > stats->refresh_ms * 1.5f)
            fill(app, x + pad + (float)n * bar, base - total, bar, px(app, 2.0f), (SDL_Color){230, 60, 60, 255});
        if (n + 1U == stats->filled) for (size_t s = 0U; s < FRAME_SEGMENTS; ++s) latest[s] = stats->segment_ms[i][s];
    }
    for (int k = 1; k <= 2; ++k)
        fill(app, x + pad, base - stats->refresh_ms * (float)k * scale, bar * (float)FRAME_HISTORY, 1.0f,
             (SDL_Color){255, 255, 255, 90});
    qsort(sorted, stats->filled, sizeof(sorted[0]), compare_floats);
    float sum = 0.0f;
    for (size_t i = 0U; i < stats->filled; ++i) sum += sorted[i];
    const size_t last = (stats->head + FRAME_HISTORY - 1U) % FRAME_HISTORY;
    char text[160];
    float ty = base + pad;
    snprintf(text, sizeof(text), "FRAME %.1f MS  AVG %.1f  P95 %.1f  MAX %.1f", (double)stats->interval_ms[last],
             (double)(sum / (float)stats->filled), (double)percentile(sorted, stats->filled, 0.95f),
             (double)sorted[stats->filled - 1U]);
    draw_pixel(app, text, x + pad, ty, C_WHITE);
    ty += line;
    snprintf(text, sizeof(text), "MISSED %u/%zu  %s  RECTS %u  TEXTS %u  NEW TEXT %u  UPLOADS %u  UPDATES %u", missed,
             stats->filled, stats->vsync ? "VSYNC" : "NO VSYNC", stats->rects[last], stats->textures[last],
             stats->text_renders[last], stats->uploads[last], stats->updates[last]);
    draw_pixel(app, text, x + pad, ty, C_WHITE);
    ty += line;
    float lx = x + pad;
    for (size_t s = 0U; s < FRAME_SEGMENTS; ++s) {
        snprintf(text, sizeof(text), "%s %.1f", segment_names[s], (double)latest[s]);
        fill(app, lx, ty + px(app, 1.0f), px(app, 6.0f), px(app, 6.0f), segment_colors[s]);
        lx += px(app, 9.0f);
        draw_pixel(app, text, lx, ty, C_WHITE);
        lx += pixel_width(app, text) + px(app, 8.0f);
    }
    SDL_SetRenderDrawBlendMode(app->renderer, SDL_BLENDMODE_NONE);
}
