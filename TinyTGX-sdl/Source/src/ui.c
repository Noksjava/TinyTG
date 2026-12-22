#include "ui.h"
#include "motion.h"
#include "media.h"
#include "state.h"
#include "text.h"

static void name_initials(const char *name, char out[12]);

void fill(App *app, float x, float y, float width, float height, SDL_Color color)
{
    if (width <= 0.0f || height <= 0.0f) return;
    const SDL_FRect rect = {floorf(x), floorf(y), ceilf(width), ceilf(height)};
    SDL_SetRenderDrawColor(app->renderer, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(app->renderer, &rect);
    ++app->frames.current_rects;
}

void frame(App *app, float x, float y, float width, float height, float thickness, SDL_Color color)
{
    fill(app, x, y, width, thickness, color);
    fill(app, x, y + height - thickness, width, thickness, color);
    fill(app, x, y, thickness, height, color);
    fill(app, x + width - thickness, y, thickness, height, color);
}

void boxed(App *app, float x, float y, float width, float height, SDL_Color surface)
{
    fill(app, x, y, width, height, surface);
    frame(app, x, y, width, height, 2.0f, C_LINE);
}

static SDL_Texture *dot_pattern(App *app)
{
    if (app->dot_texture != NULL) return app->dot_texture;
    SDL_Surface *surface = SDL_CreateSurface(5, 2, SDL_PIXELFORMAT_ARGB8888);
    if (surface == NULL) return NULL;
    (void)SDL_FillSurfaceRect(surface, NULL, 0U);
    const SDL_Rect dot = {0, 0, 2, 2};
    (void)SDL_FillSurfaceRect(surface, &dot, SDL_MapSurfaceRGBA(surface, C_LINE.r, C_LINE.g, C_LINE.b, 255));
    app->dot_texture = SDL_CreateTextureFromSurface(app->renderer, surface);
    SDL_DestroySurface(surface);
    if (app->dot_texture != NULL) (void)SDL_SetTextureScaleMode(app->dot_texture, SDL_SCALEMODE_NEAREST);
    return app->dot_texture;
}

void dotted_line(App *app, float x0, float x1, float y)
{
    const float start = floorf(x0);
    const float span = floorf((x1 - start - 2.0f) / 5.0f) * 5.0f + 2.0f;
    SDL_Texture *pattern = dot_pattern(app);
    if (pattern == NULL || span < 2.0f) return;
    const SDL_FRect area = {start, floorf(y), span, 2.0f};
    (void)SDL_RenderTextureTiled(app->renderer, pattern, NULL, 1.0f, &area);
    ++app->frames.current_textures;
}

bool pointer_in(const App *app, float x, float y, float width, float height)
{
    return app->pointer_seen && !app->keyboard_mode && app->pointer_x >= x && app->pointer_x < x + width &&
           app->pointer_y >= y && app->pointer_y < y + height;
}

void add_hit(App *app, float x, float y, float width, float height, HitKind kind, int64_t value, size_t index)
{
    if (app->hit_count >= MAX_HITS || width <= 0.0f || height <= 0.0f) return;
    app->hits[app->hit_count++] = (Hit){{x, y, width, height}, kind, value, index};
}

void focus_outline(App *app, float x, float y, float width, float height)
{
    if (!app->keyboard_mode || width <= 4.0f || height <= 4.0f) return;
    frame(app, x - 2.0f, y - 2.0f, width + 4.0f, height + 4.0f, 2.0f, C_ACCENT);
}

void draw_focus(App *app, KeyboardFocus area, size_t index, float x, float y, float w, float h)
{
    if (app->keyboard_focus == area && app->focus_index == index)
        focus_outline(app, x, y, w, h);
}

void shadowed_panel(App *app, float x, float y, float width, float height, SDL_Color surface, float offset)
{
    motion_window_box(app, x, y, width, height);
    fill(app, x + offset, y + offset, width, height, C_LINE);
    boxed(app, x, y, width, height, surface);
}

float titlebar_height(const App *app)
{
    return px(app, 16.0f);
}

float draw_titlebar(App *app, float x, float y, float width, const char *title, bool highlight,
                          SDL_Texture *icon)
{
    const float height = titlebar_height(app);
    fill(app, x, y, width, height, C_PANEL);
    SDL_SetRenderDrawColor(app->renderer, C_LINE.r, C_LINE.g, C_LINE.b, 255);
    for (float line = y + px(app, 3.0f); line < y + height - px(app, 2.0f); line += px(app, 2.0f)) {
        const SDL_FRect stripe = {floorf(x + 3.0f), floorf(line), floorf(width - 6.0f), (float)pixel_scale(app)};
        SDL_RenderFillRect(app->renderer, &stripe);
    }
    const float box = px(app, 10.0f);
    const float box_x = x + px(app, 8.0f);
    const float box_y = y + (height - box) * 0.5f;
    fill(app, box_x - px(app, 4.0f), y + 1.0f, box + px(app, 8.0f), height - 2.0f, C_PANEL);
    frame(app, box_x, box_y, box, box, (float)pixel_scale(app) * 1.5f, C_LINE);
    float label_x = box_x + box + px(app, 8.0f);
    if (icon) {
        const float size = height - px(app, 2.0f);
        fill(app, label_x - px(app, 2.0f), y + 1.0f, size + px(app, 4.0f), height - 2.0f, C_PANEL);
        const SDL_FRect destination = {label_x, y + px(app, 1.0f), size, size};
        (void)SDL_RenderTexture(app->renderer, icon, NULL, &destination);
        label_x += size + px(app, 6.0f);
    }
    if (title && title[0]) {
        const float available = width - (label_x - x) - px(app, 12.0f);
        float label_width = fminf(pixel_width(app, title), available);
        if (label_width < 0.0f) label_width = 0.0f;
        fill(app, label_x - px(app, 5.0f), y + 1.0f, label_width + px(app, 10.0f), height - 2.0f,
             highlight ? C_ACCENT : C_PANEL);
        draw_pixel_fitted(app, title, label_x, y + (height - pixel_height(app)) * 0.5f, available, C_TEXT);
        label_x += label_width + px(app, 5.0f);
    }
    return label_x;
}

Box draw_window(App *app, float x, float y, float width, float height, const char *title,
                       bool highlight, float shadow)
{
    motion_window_box(app, x, y, width, height);
    if (shadow > 0.0f) fill(app, x + shadow, y + shadow, width, height, C_LINE);
    fill(app, x, y, width, height, C_LINE);
    const float bar = titlebar_height(app);
    draw_titlebar(app, x + 2.0f, y + 2.0f, width - 4.0f, title, highlight, NULL);
    return (Box){x + 2.0f, y + bar + 4.0f, width - 4.0f, height - bar - 6.0f};
}

void draw_button(App *app, float x, float y, float width, float height,
                        const char *label, SDL_Color color)
{
    if (pointer_in(app, x, y, width, height)) color = (color.r == C_ACCENT.r && color.g == C_ACCENT.g) ? C_PANEL : C_ACCENT;
    const Box face = motion_button(app, x, y, width, height);
    x = face.x;
    y = face.y;
    boxed(app, x, y, width, height, color);
    if (label && label[0]) {
        const float label_width = fminf(pixel_width(app, label), width - px(app, 8.0f));
        draw_pixel_fitted(app, label, x + (width - label_width) * 0.5f,
                          y + (height - pixel_height(app)) * 0.5f, width - px(app, 8.0f), C_TEXT);
    }
}

void format_bytes(int64_t bytes, char *out, size_t capacity)
{
    if (bytes <= 0) { copy_text(out, capacity, ""); return; }
    if (bytes < 1024) snprintf(out, capacity, "%lld B", (long long)bytes);
    else if (bytes < 1024 * 1024) snprintf(out, capacity, "%lld KB", (long long)((bytes + 512) / 1024));
    else snprintf(out, capacity, "%.1f MB", (double)bytes / (1024.0 * 1024.0));
}

void format_duration(int seconds, char *out, size_t capacity)
{
    if (seconds < 0) seconds = 0;
    if (seconds >= 3600) snprintf(out, capacity, "%d:%02d:%02d", seconds / 3600, (seconds / 60) % 60, seconds % 60);
    else snprintf(out, capacity, "%d:%02d", seconds / 60, seconds % 60);
}

void format_clock(int64_t timestamp, char *out, size_t capacity)
{
    out[0] = '\0';
    if (timestamp <= 0) return;
    const time_t value = (time_t)timestamp;
    const struct tm *local = localtime(&value);
    if (local) (void)strftime(out, capacity, "%H:%M", local);
}

void upper_copy(char *out, size_t capacity, const char *text)
{
    copy_text(out, capacity, text);
    for (char *p = out; *p; ++p) if ((unsigned char)*p < 0x80U) *p = (char)toupper((unsigned char)*p);
}

static uint32_t initial_codepoint(const char *text, size_t *used)
{
    const unsigned char *bytes = (const unsigned char *)text;
    size_t length = 1U;
    uint32_t cp = bytes[0];
    if (bytes[0] >= 0xF0U) { length = 4U; cp = bytes[0] & 0x07U; }
    else if (bytes[0] >= 0xE0U) { length = 3U; cp = bytes[0] & 0x0FU; }
    else if (bytes[0] >= 0xC0U) { length = 2U; cp = bytes[0] & 0x1FU; }
    for (size_t i = 1U; i < length; ++i) {
        if ((bytes[i] & 0xC0U) != 0x80U) { *used = 1U; return 0U; }
        cp = (cp << 6) | (bytes[i] & 0x3FU);
    }
    *used = length;
    return cp;
}

static bool initial_letter(uint32_t cp)
{
    if (cp < 0x80U) return isalnum((int)cp) != 0;
    return (cp >= 0xC0U && cp < 0x2000U) || (cp >= 0x3040U && cp < 0xA000U) || (cp >= 0xAC00U && cp < 0xD7B0U);
}

static uint32_t initial_upper(uint32_t cp)
{
    if (cp < 0x80U) return (uint32_t)toupper((int)cp);
    if ((cp >= 0xE0U && cp <= 0xFEU && cp != 0xF7U) || (cp >= 0x3B1U && cp <= 0x3C9U && cp != 0x3C2U) ||
        (cp >= 0x430U && cp <= 0x44FU)) return cp - 0x20U;
    if (cp >= 0x450U && cp <= 0x45FU) return cp - 0x50U;
    return cp;
}

static size_t put_initial(char *out, uint32_t cp)
{
    if (cp < 0x80U) { out[0] = (char)cp; return 1U; }
    if (cp < 0x800U) { out[0] = (char)(0xC0U | (cp >> 6)); out[1] = (char)(0x80U | (cp & 0x3FU)); return 2U; }
    if (cp < 0x10000U) {
        out[0] = (char)(0xE0U | (cp >> 12));
        out[1] = (char)(0x80U | ((cp >> 6) & 0x3FU));
        out[2] = (char)(0x80U | (cp & 0x3FU));
        return 3U;
    }
    out[0] = (char)(0xF0U | (cp >> 18));
    out[1] = (char)(0x80U | ((cp >> 12) & 0x3FU));
    out[2] = (char)(0x80U | ((cp >> 6) & 0x3FU));
    out[3] = (char)(0x80U | (cp & 0x3FU));
    return 4U;
}

static void name_initials(const char *name, char out[12])
{
    size_t written = 0U;
    size_t used = 0U;
    const uint32_t first = name[0] != '\0' ? initial_codepoint(name, &used) : 0U;
    if (!initial_letter(first)) {
        copy_text(out, 12U, "#");
        return;
    }
    written += put_initial(out, initial_upper(first));
    for (size_t k = used; name[k] != '\0'; k += used) {
        const uint32_t cp = initial_codepoint(name + k, &used);
        if (name[k - 1U] == ' ' && initial_letter(cp)) {
            written += put_initial(out + written, initial_upper(cp));
            break;
        }
    }
    out[written] = '\0';
}

void draw_identity_avatar(App *app, int64_t id, const char *name, int file_id, float x, float y, float size)
{
    static const SDL_Color palette[] = {
        {236, 190, 118, 255}, {152, 196, 150, 255}, {140, 172, 214, 255},
        {218, 150, 146, 255}, {190, 170, 216, 255}, {210, 206, 190, 255}
    };
    const unsigned hash = (unsigned)(id ^ (id >> 32));
    boxed(app, x, y, size, size, palette[hash % 6U]);
    SDL_Texture *texture = media_texture(app, file_id, MEDIA_EDGE_AVATAR, MEDIA_PRIORITY_AVATAR, NULL, NULL);
    if (texture != NULL) {
        const SDL_FRect destination = {x + 2.0f, y + 2.0f, size - 4.0f, size - 4.0f};
        (void)SDL_RenderTexture(app->renderer, texture, NULL, &destination);
        return;
    }
    char initials[12];
    name_initials(name != NULL ? name : "", initials);
    TTF_Font *font = size < px(app, 36.0f) ? app->font_small : app->font_bold;
    const float label_width = text_width(app, font, initials);
    draw_font_text(app, font, initials, x + (size - label_width) * 0.5f, y + (size - font_line(font)) * 0.5f, C_TEXT);
}

void draw_avatar(App *app, Chat *chat, float x, float y, float size)
{
    draw_identity_avatar(app, chat->id, chat->title, chat->photo_file_id, x, y, size);
}

void draw_magnifier(App *app, float x, float y)
{
    const float u = (float)pixel_scale(app);
    fill(app, x + 1.0f * u, y, 5.0f * u, 2.0f * u, C_LINE);
    fill(app, x + 1.0f * u, y + 6.0f * u, 5.0f * u, 2.0f * u, C_LINE);
    fill(app, x, y + 1.0f * u, 2.0f * u, 6.0f * u, C_LINE);
    fill(app, x + 5.0f * u, y + 1.0f * u, 2.0f * u, 6.0f * u, C_LINE);
    fill(app, x + 6.0f * u, y + 6.0f * u, 2.0f * u, 2.0f * u, C_LINE);
    fill(app, x + 8.0f * u, y + 8.0f * u, 2.0f * u, 2.0f * u, C_LINE);
}

void draw_gear(App *app, float cx, float cy)
{
    const float u = (float)pixel_scale(app);
    fill(app, cx - 4.0f * u, cy - 4.0f * u, 8.0f * u, 8.0f * u, C_LINE);
    fill(app, cx - 1.5f * u, cy - 1.5f * u, 3.0f * u, 3.0f * u, C_PANEL);
    fill(app, cx - 1.0f * u, cy - 7.0f * u, 2.0f * u, 3.0f * u, C_LINE);
    fill(app, cx - 1.0f * u, cy + 4.0f * u, 2.0f * u, 3.0f * u, C_LINE);
    fill(app, cx - 7.0f * u, cy - 1.0f * u, 3.0f * u, 2.0f * u, C_LINE);
    fill(app, cx + 4.0f * u, cy - 1.0f * u, 3.0f * u, 2.0f * u, C_LINE);
    fill(app, cx - 6.0f * u, cy - 6.0f * u, 2.0f * u, 2.0f * u, C_LINE);
    fill(app, cx + 4.0f * u, cy - 6.0f * u, 2.0f * u, 2.0f * u, C_LINE);
    fill(app, cx - 6.0f * u, cy + 4.0f * u, 2.0f * u, 2.0f * u, C_LINE);
    fill(app, cx + 4.0f * u, cy + 4.0f * u, 2.0f * u, 2.0f * u, C_LINE);
}

void draw_bookmark_icon(App *app, float x, float y, float size)
{
    boxed(app, x, y, size, size, C_SAVED);
    const float w = size * 0.36f;
    const float left = x + (size - w) * 0.5f;
    fill(app, left, y + size * 0.22f, w, size * 0.56f, C_WHITE);
    fill(app, left + w * 0.33f, y + size * 0.62f, w * 0.34f, size * 0.16f, C_SAVED);
}

void draw_archive_icon(App *app, float x, float y, float size)
{
    boxed(app, x, y, size, size, C_ARCHIVE);
    fill(app, x + size * 0.2f, y + size * 0.25f, size * 0.6f, 2.0f, C_LINE);
    frame(app, x + size * 0.26f, y + size * 0.36f, size * 0.48f, size * 0.4f, 2.0f, C_LINE);
    fill(app, x + size * 0.42f, y + size * 0.48f, size * 0.16f, 2.0f, C_LINE);
}

void draw_paperclip(App *app, float cx, float cy)
{
    const float u = (float)pixel_scale(app);
    frame(app, cx - 4.0f * u, cy - 7.0f * u, 8.0f * u, 14.0f * u, 2.0f * u, C_LINE);
    fill(app, cx - 1.0f * u, cy - 4.0f * u, 2.0f * u, 8.0f * u, C_LINE);
    fill(app, cx - 4.0f * u, cy - 7.0f * u, 2.0f * u, 2.0f * u, C_PANEL);
    fill(app, cx + 2.0f * u, cy + 5.0f * u, 2.0f * u, 2.0f * u, C_PANEL);
}

void draw_badge(App *app, const char *label, float right, float y, bool inverted)
{
    const float width = pixel_width(app, label) + px(app, 8.0f);
    const float height = pixel_height(app) + px(app, 6.0f);
    const float x = right - width;
    if (inverted) fill(app, x, y, width, height, C_LINE);
    else boxed(app, x, y, width, height, C_ACCENT);
    draw_pixel(app, label, x + px(app, 4.0f), y + px(app, 3.0f), inverted ? C_WHITE : C_TEXT);
}
