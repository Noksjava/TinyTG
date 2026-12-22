#include "text.h"
#include "ui.h"
#include "layout.h"
#include "state.h"

#include <string.h>

static void release_text_texture(App *app, TextTexture *entry);
static Uint32 text_hash(const char *text);
static void draw_cached_text(App *app, TTF_Font *font, const char *text, float x, float y,
                             SDL_Color color, int wrap_width);
static uint32_t utf8_decode(const char *text, size_t length, size_t *used);
static bool emoji_candidate(uint32_t cp);
static bool emoji_joiner(uint32_t cp);
static size_t emoji_cluster(App *app, TTF_Font *font, const char *text, size_t length);
static size_t next_segment(App *app, TTF_Font *font, const char *text, size_t length, bool *emoji);
static float span_width(TTF_Font *font, const char *text, size_t length);
static size_t rich_fit(App *app, TTF_Font *font, const char *text, size_t length, float max_width, float *used_width);
static SDL_Surface *shrink_surface(SDL_Surface *surface, int width, int height);
static void draw_emoji(App *app, const char *text, size_t length, float x, float y, int size);
static TTF_Font *open_font_candidate(const char *directory, const char *name, float size, char *chosen, size_t capacity);
static void configure_font(TTF_Font *font);
static TTF_Font *style_font(App *app, TTF_Font *font, uint8_t style);
static uint8_t style_run(const TextStyle *style, size_t offset, size_t limit, size_t *run_end, int *link);
static float styled_width(App *app, TTF_Font *font, const char *base, const char *text, size_t length, const TextStyle *style);
static void styled_draw(App *app, TTF_Font *font, const char *base, const char *text, size_t length,
                        float x, float y, SDL_Color color, const TextStyle *style);

static void release_text_texture(App *app, TextTexture *entry)
{
    if (!entry->texture) return;
    app->text_texture_bytes -= (size_t)entry->width * (size_t)entry->height * 4U;
    SDL_DestroyTexture(entry->texture);
    free(entry->text);
    memset(entry, 0, sizeof(*entry));
}

void clear_text_textures(App *app)
{
    for (size_t i = 0; i < TEXT_CACHE_SLOTS; ++i) release_text_texture(app, &app->text_textures[i]);
    if (app->dot_texture != NULL) SDL_DestroyTexture(app->dot_texture);
    app->dot_texture = NULL;
}

static Uint32 text_hash(const char *text)
{
    Uint32 hash = 2166136261U;
    for (const unsigned char *p = (const unsigned char *)text; *p != 0U; ++p) {
        hash ^= *p;
        hash *= 16777619U;
    }
    return hash;
}

static void draw_cached_text(App *app, TTF_Font *font, const char *text, float x, float y,
                             SDL_Color color, int wrap_width)
{
    if ((font == NULL && wrap_width >= 0) || text == NULL || text[0] == '\0') return;
    x = floorf(x);
    y = floorf(y);
    const Uint32 hash = text_hash(text);
    for (size_t i = 0; i < TEXT_CACHE_SLOTS; ++i) {
        TextTexture *entry = &app->text_textures[i];
        if (!entry->texture || entry->hash != hash || entry->font != font || entry->wrap_width != wrap_width ||
            memcmp(&entry->color, &color, sizeof(color)) != 0 || strcmp(entry->text, text) != 0) continue;
        entry->last_used = ++app->text_texture_tick;
        ++app->frames.current_textures;
        const SDL_FRect destination = {x, y, (float)entry->width, (float)entry->height};
        SDL_RenderTexture(app->renderer, entry->texture, NULL, &destination);
        return;
    }
    ++app->frames.current_text_renders;
    SDL_Surface *surface = wrap_width < 0 ? pixel_text_surface(text, -wrap_width, color)
                         : wrap_width > 0 ? TTF_RenderText_Blended_Wrapped(font, text, 0, color, wrap_width)
                                          : TTF_RenderText_Blended(font, text, 0, color);
    if (surface == NULL) return;
    SDL_Texture *texture = SDL_CreateTextureFromSurface(app->renderer, surface);
    if (texture != NULL) {
        (void)SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
        const SDL_FRect destination = {x, y, (float)surface->w, (float)surface->h};
        SDL_RenderTexture(app->renderer, texture, NULL, &destination);
        const size_t bytes = (size_t)surface->w * (size_t)surface->h * 4U;
        const size_t budget = 8U * 1024U * 1024U;
        if (bytes <= budget / 4U) {
            const size_t length = strlen(text);
            char *key = malloc(length + 1U);
            if (key) {
                memcpy(key, text, length + 1U);
                TextTexture *slot = NULL;
                for (;;) {
                    TextTexture *oldest = NULL;
                    slot = NULL;
                    for (size_t i = 0; i < TEXT_CACHE_SLOTS; ++i) {
                        TextTexture *entry = &app->text_textures[i];
                        if (!entry->texture) { if (!slot) slot = entry; }
                        else if (!oldest || entry->last_used < oldest->last_used) oldest = entry;
                    }
                    if (slot && app->text_texture_bytes + bytes <= budget) break;
                    if (!oldest) { slot = NULL; break; }
                    release_text_texture(app, oldest);
                }
                if (slot) {
                    *slot = (TextTexture){key, font, color, texture, wrap_width, surface->w, surface->h,
                                          hash, ++app->text_texture_tick};
                    app->text_texture_bytes += bytes;
                    texture = NULL;
                } else free(key);
            }
        }
        if (texture) SDL_DestroyTexture(texture);
    }
    SDL_DestroySurface(surface);
}

static uint32_t utf8_decode(const char *text, size_t length, size_t *used)
{
    const unsigned char *p = (const unsigned char *)text;
    if (length == 0U) { *used = 0U; return 0U; }
    uint32_t value = p[0];
    size_t extra = 0U;
    if (p[0] < 0x80U) extra = 0U;
    else if ((p[0] & 0xe0U) == 0xc0U) { value = p[0] & 0x1fU; extra = 1U; }
    else if ((p[0] & 0xf0U) == 0xe0U) { value = p[0] & 0x0fU; extra = 2U; }
    else if ((p[0] & 0xf8U) == 0xf0U) { value = p[0] & 0x07U; extra = 3U; }
    else { *used = 1U; return 0xFFFDU; }
    if (extra >= length) { *used = length; return 0xFFFDU; }
    for (size_t i = 1U; i <= extra; ++i) {
        if ((p[i] & 0xc0U) != 0x80U) { *used = i; return 0xFFFDU; }
        value = (value << 6) | (p[i] & 0x3fU);
    }
    *used = extra + 1U;
    return value;
}

static bool emoji_candidate(uint32_t cp)
{
    return (cp >= 0x1F000U && cp <= 0x1FAFFU) || (cp >= 0x2600U && cp <= 0x27BFU) ||
           (cp >= 0x2B00U && cp <= 0x2BFFU) || (cp >= 0x2300U && cp <= 0x23FFU) ||
           (cp >= 0x2190U && cp <= 0x21FFU) || (cp >= 0x25A0U && cp <= 0x25FFU) ||
           cp == 0x3030U || cp == 0x303DU || cp == 0x3297U || cp == 0x3299U ||
           cp == 0x2122U || cp == 0x2139U || cp == 0x203CU || cp == 0x2049U ||
           cp == 0x00A9U || cp == 0x00AEU || cp == 0x2934U || cp == 0x2935U;
}

static bool emoji_joiner(uint32_t cp)
{
    return cp == 0xFE0FU || cp == 0xFE0EU || cp == 0x20E3U || (cp >= 0x1F3FBU && cp <= 0x1F3FFU) ||
           (cp >= 0xE0020U && cp <= 0xE007FU);
}

static size_t emoji_cluster(App *app, TTF_Font *font, const char *text, size_t length)
{
    if (app->emoji_font == NULL) return 0U;
    size_t used = 0U;
    const uint32_t cp = utf8_decode(text, length, &used);
    size_t next_used = 0U;
    const uint32_t next = used < length ? utf8_decode(text + used, length - used, &next_used) : 0U;
    bool emoji = false;
    if (cp >= 0x1F000U && cp <= 0x1FAFFU) emoji = true;
    else if (next == 0xFE0FU || next == 0x20E3U) emoji = true;
    else if (emoji_candidate(cp) && !TTF_FontHasGlyph(app->glyph_probe != NULL ? app->glyph_probe : font, cp)) emoji = true;
    if (!emoji || !TTF_FontHasGlyph(app->emoji_font, cp)) return 0U;
    size_t end = used;
    const bool regional = cp >= 0x1F1E6U && cp <= 0x1F1FFU;
    if (regional) {
        if (next >= 0x1F1E6U && next <= 0x1F1FFU) end += next_used;
        return end;
    }
    while (end < length) {
        size_t step = 0U;
        const uint32_t value = utf8_decode(text + end, length - end, &step);
        if (emoji_joiner(value)) { end += step; continue; }
        if (value == 0x200DU && end + step < length) {
            size_t joined = 0U;
            (void)utf8_decode(text + end + step, length - end - step, &joined);
            end += step + joined;
            continue;
        }
        break;
    }
    return end;
}

static size_t next_segment(App *app, TTF_Font *font, const char *text, size_t length, bool *emoji)
{
    const size_t cluster = emoji_cluster(app, font, text, length);
    if (cluster > 0U) { *emoji = true; return cluster; }
    *emoji = false;
    size_t end = 0U;
    while (end < length) {
        if (end > 0U && emoji_cluster(app, font, text + end, length - end) > 0U) break;
        size_t step = 0U;
        (void)utf8_decode(text + end, length - end, &step);
        end += step > 0U ? step : 1U;
    }
    return end;
}

float emoji_pixels(TTF_Font *font)
{
    return roundf((float)TTF_GetFontHeight(font) * 0.92f);
}

static float span_width(TTF_Font *font, const char *text, size_t length)
{
    if (length == 0U) return 0.0f;
    int width = 0, height = 0;
    if (!TTF_GetStringSize(font, text, length, &width, &height)) return 0.0f;
    return (float)width;
}

float rich_width(App *app, TTF_Font *font, const char *text, size_t length)
{
    if (font == NULL || text == NULL) return 0.0f;
    float width = 0.0f;
    size_t offset = 0U;
    while (offset < length) {
        bool emoji = false;
        const size_t segment = next_segment(app, font, text + offset, length - offset, &emoji);
        if (segment == 0U) break;
        width += emoji ? emoji_pixels(font) + 2.0f : span_width(font, text + offset, segment);
        offset += segment;
    }
    return width;
}

static size_t rich_fit(App *app, TTF_Font *font, const char *text, size_t length, float max_width, float *used_width)
{
    float width = 0.0f;
    size_t offset = 0U;
    while (offset < length) {
        bool emoji = false;
        const size_t segment = next_segment(app, font, text + offset, length - offset, &emoji);
        if (segment == 0U) break;
        if (emoji) {
            const float advance = emoji_pixels(font) + 2.0f;
            if (width + advance > max_width) break;
            width += advance;
            offset += segment;
            continue;
        }
        const float full = span_width(font, text + offset, segment);
        if (width + full <= max_width) {
            width += full;
            offset += segment;
            continue;
        }
        int measured_width = 0;
        size_t measured_length = 0U;
        const int remaining = (int)fmaxf(0.0f, max_width - width);
        if (TTF_MeasureString(font, text + offset, segment, remaining, &measured_width, &measured_length)) {
            offset += measured_length;
            width += (float)measured_width;
        }
        break;
    }
    if (used_width) *used_width = width;
    return offset;
}

void clear_emoji_icons(App *app)
{
    for (size_t i = 0; i < app->emoji_icon_count; ++i) SDL_DestroyTexture(app->emoji_icons[i].texture);
    app->emoji_icon_count = 0U;
}

static SDL_Surface *shrink_surface(SDL_Surface *surface, int width, int height)
{
    while (surface->w > width * 2 && surface->h > height * 2) {
        SDL_Surface *half = SDL_ScaleSurface(surface, surface->w / 2, surface->h / 2, SDL_SCALEMODE_LINEAR);
        SDL_DestroySurface(surface);
        if (half == NULL) return NULL;
        surface = half;
    }
    SDL_Surface *final = SDL_ScaleSurface(surface, width, height, SDL_SCALEMODE_LINEAR);
    SDL_DestroySurface(surface);
    return final;
}

static void draw_emoji(App *app, const char *text, size_t length, float x, float y, int size)
{
    if (app->emoji_font == NULL || length == 0U || length >= sizeof(app->emoji_icons[0].text) || size < 4) return;
    char key[32];
    memcpy(key, text, length);
    key[length] = '\0';
    EmojiIcon *icon = NULL;
    for (size_t i = 0; i < app->emoji_icon_count; ++i) {
        if (app->emoji_icons[i].size == size && strcmp(app->emoji_icons[i].text, key) == 0) {
            icon = &app->emoji_icons[i];
            break;
        }
    }
    if (icon == NULL) {
        SDL_Surface *surface = TTF_RenderText_Blended(app->emoji_font, key, length, C_WHITE);
        if (surface == NULL || surface->w <= 0 || surface->h <= 0) {
            if (surface) SDL_DestroySurface(surface);
            return;
        }
        const int target_height = size;
        int target_width = (int)roundf((float)size * (float)surface->w / (float)surface->h);
        if (target_width < 1) target_width = 1;
        surface = shrink_surface(surface, target_width, target_height);
        if (surface == NULL) return;
        SDL_Texture *texture = SDL_CreateTextureFromSurface(app->renderer, surface);
        SDL_DestroySurface(surface);
        if (texture == NULL) return;
        (void)SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        if (app->emoji_icon_count < sizeof(app->emoji_icons) / sizeof(app->emoji_icons[0])) {
            icon = &app->emoji_icons[app->emoji_icon_count++];
        } else {
            icon = &app->emoji_icons[0];
            for (size_t i = 1; i < app->emoji_icon_count; ++i)
                if (app->emoji_icons[i].last_used < icon->last_used) icon = &app->emoji_icons[i];
            SDL_DestroyTexture(icon->texture);
        }
        memset(icon, 0, sizeof(*icon));
        copy_text(icon->text, sizeof(icon->text), key);
        icon->size = size;
        icon->texture = texture;
    }
    icon->last_used = ++app->emoji_tick;
    float texture_width = 0.0f, texture_height = 0.0f;
    (void)SDL_GetTextureSize(icon->texture, &texture_width, &texture_height);
    const SDL_FRect destination = {floorf(x), floorf(y), texture_width, texture_height};
    SDL_RenderTexture(app->renderer, icon->texture, NULL, &destination);
}

void draw_rich_span(App *app, TTF_Font *font, const char *text, size_t length, float x, float y, SDL_Color color)
{
    if (font == NULL || text == NULL) return;
    const float line = (float)TTF_GetFontHeight(font);
    char buffer[1024];
    size_t offset = 0U;
    while (offset < length) {
        bool emoji = false;
        const size_t segment = next_segment(app, font, text + offset, length - offset, &emoji);
        if (segment == 0U) break;
        if (emoji) {
            const float size = emoji_pixels(font);
            draw_emoji(app, text + offset, segment, x + 1.0f, y + (line - size) * 0.5f, (int)size);
            x += size + 2.0f;
        } else {
            size_t chunk_offset = 0U;
            while (chunk_offset < segment) {
                size_t chunk = segment - chunk_offset;
                if (chunk >= sizeof(buffer)) {
                    chunk = sizeof(buffer) - 8U;
                    while (chunk > 0U && (((unsigned char)text[offset + chunk_offset + chunk]) & 0xc0U) == 0x80U) --chunk;
                }
                memcpy(buffer, text + offset + chunk_offset, chunk);
                buffer[chunk] = '\0';
                draw_cached_text(app, font, buffer, x, y, color, 0);
                x += span_width(font, buffer, chunk);
                chunk_offset += chunk;
            }
        }
        offset += segment;
    }
}

static TTF_Font *style_font(App *app, TTF_Font *font, uint8_t style)
{
    if (font != app->font) return font;
    if ((style & STYLE_CODE) && app->font_mono) return app->font_mono;
    if ((style & STYLE_BOLD) && app->font_bold) return app->font_bold;
    if ((style & STYLE_ITALIC) && app->font_italic) return app->font_italic;
    return font;
}

static uint8_t style_run(const TextStyle *style, size_t offset, size_t limit, size_t *run_end, int *link)
{
    uint8_t result = 0U;
    size_t end = limit;
    *link = -1;
    for (size_t i = 0U; i < style->count; ++i) {
        const TextSpan *span = &style->spans[i];
        if (span->start <= offset && offset < span->end) {
            result |= span->style;
            if (span->link >= 0) *link = span->link;
            if (span->end < end) end = span->end;
        } else if (span->start > offset && span->start < end) end = span->start;
    }
    *run_end = end > offset ? end : limit;
    return result;
}

static float styled_width(App *app, TTF_Font *font, const char *base, const char *text, size_t length, const TextStyle *style)
{
    if (style == NULL || style->count == 0U) return rich_width(app, font, text, length);
    float width = 0.0f;
    size_t offset = (size_t)(text - base);
    const size_t limit = offset + length;
    while (offset < limit) {
        size_t end = limit;
        int link = -1;
        const uint8_t run = style_run(style, offset, limit, &end, &link);
        width += rich_width(app, style_font(app, font, run), base + offset, end - offset);
        offset = end;
    }
    return width;
}

static void styled_draw(App *app, TTF_Font *font, const char *base, const char *text, size_t length,
                        float x, float y, SDL_Color color, const TextStyle *style)
{
    if (style == NULL || style->count == 0U) {
        draw_rich_span(app, font, text, length, x, y, color);
        return;
    }
    const bool inverted = color.r > 200 && color.g > 200 && color.b > 200;
    const float height = (float)TTF_GetFontHeight(font);
    const float ascent = (float)TTF_GetFontAscent(font);
    size_t offset = (size_t)(text - base);
    const size_t limit = offset + length;
    while (offset < limit) {
        size_t end = limit;
        int link = -1;
        const uint8_t run = style_run(style, offset, limit, &end, &link);
        TTF_Font *run_font = style_font(app, font, run);
        const float width = rich_width(app, run_font, base + offset, end - offset);
        const float run_y = y + ascent - (float)TTF_GetFontAscent(run_font);
        if (run & STYLE_CODE) {
            const SDL_Color code = inverted ? (SDL_Color){70, 70, 70, 255} : (SDL_Color){222, 222, 222, 255};
            SDL_SetRenderDrawColor(app->renderer, code.r, code.g, code.b, code.a);
            SDL_RenderFillRect(app->renderer, &(SDL_FRect){x - 1.0f, y, width + 2.0f, height});
        }
        if ((run & STYLE_SPOILER) && !style->reveal) {
            SDL_SetRenderDrawColor(app->renderer, color.r, color.g, color.b, 255);
            SDL_RenderFillRect(app->renderer, &(SDL_FRect){x, y + 2.0f, width, height - 3.0f});
        } else {
            const SDL_Color ink = (run & STYLE_LINK) && !inverted ? C_LINK : color;
            draw_rich_span(app, run_font, base + offset, end - offset, x, run_y, ink);
            SDL_SetRenderDrawColor(app->renderer, ink.r, ink.g, ink.b, ink.a);
            if (run & (STYLE_UNDERLINE | STYLE_LINK))
                SDL_RenderFillRect(app->renderer, &(SDL_FRect){x, floorf(y + ascent + 2.0f), width, 1.0f});
            if (run & STYLE_STRIKE)
                SDL_RenderFillRect(app->renderer, &(SDL_FRect){x, floorf(y + ascent * 0.62f), width, 1.0f});
        }
        if ((run & STYLE_LINK) && link >= 0 && style->hit_message_id != 0)
            add_hit(app, x, y, width, height, HIT_LINK, style->hit_message_id, (size_t)link);
        x += width;
        offset = end;
    }
}

float rich_layout(App *app, TTF_Font *font, const char *text, float max_width,
                         float x, float y, SDL_Color color, bool draw, float *out_width)
{
    return styled_layout(app, font, text, max_width, x, y, color, draw, out_width, NULL);
}

float styled_layout(App *app, TTF_Font *font, const char *text, float max_width,
                    float x, float y, SDL_Color color, bool draw, float *out_width, const TextStyle *style)
{
    if (out_width) *out_width = 0.0f;
    if (font == NULL || text == NULL || text[0] == '\0') return 0.0f;
    if (max_width < 8.0f) max_width = 8.0f;
    const float line_height = (float)TTF_GetFontLineSkip(font);
    const float space = span_width(font, " ", 1U);
    const char *line = text;
    float total = 0.0f;
    float widest = 0.0f;
    while (*line != '\0') {
        const char *cursor = line;
        const char *end = NULL;
        float width = 0.0f;
        while (*cursor != '\0' && *cursor != '\n') {
            if (*cursor == ' ' || *cursor == '\t') {
                if (width + space > max_width && cursor > line) { end = cursor; break; }
                width += space;
                ++cursor;
                continue;
            }
            const char *word_end = cursor;
            while (*word_end != '\0' && *word_end != ' ' && *word_end != '\t' && *word_end != '\n') ++word_end;
            const float word = styled_width(app, font, text, cursor, (size_t)(word_end - cursor), style);
            if (width + word <= max_width) {
                width += word;
                cursor = word_end;
                continue;
            }
            if (cursor > line) {
                bool only_space = true;
                for (const char *p = line; p < cursor; ++p) if (*p != ' ' && *p != '\t') only_space = false;
                if (!only_space) { end = cursor; break; }
            }
            float fitted = 0.0f;
            size_t fit = rich_fit(app, font, cursor, (size_t)(word_end - cursor), max_width - width, &fitted);
            if (fit == 0U) {
                size_t step = 0U;
                (void)utf8_decode(cursor, (size_t)(word_end - cursor), &step);
                bool emoji = false;
                fit = next_segment(app, font, cursor, (size_t)(word_end - cursor), &emoji);
                if (!emoji) fit = step > 0U ? step : 1U;
                fitted = styled_width(app, font, text, cursor, fit, style);
            }
            width += fitted;
            cursor += fit;
            end = cursor;
            break;
        }
        if (end == NULL) end = cursor;
        const char *visible_end = end;
        while (visible_end > line && (visible_end[-1] == ' ' || visible_end[-1] == '\t')) --visible_end;
        const float visible_width = styled_width(app, font, text, line, (size_t)(visible_end - line), style);
        if (visible_width > widest) widest = visible_width;
        if (draw && visible_end > line) styled_draw(app, font, text, line, (size_t)(visible_end - line), x, y + total, color, style);
        total += line_height;
        line = end;
        if (*line == '\n') ++line;
        else while (*line == ' ' || *line == '\t') ++line;
    }
    if (out_width) *out_width = fminf(widest, max_width);
    return total;
}

void draw_font_text(App *app, TTF_Font *font, const char *text, float x, float y, SDL_Color color)
{
    if (font == NULL || text == NULL) return;
    size_t length = strcspn(text, "\n");
    draw_rich_span(app, font, text, length, x, y, color);
}

void draw_text(App *app, const char *text, float x, float y, SDL_Color color)
{
    draw_font_text(app, app->font, text, x, y, color);
}

void draw_small(App *app, const char *text, float x, float y, SDL_Color color)
{
    draw_font_text(app, app->font_small, text, x, y, color);
}

float text_width(App *app, TTF_Font *font, const char *text)
{
    return text ? rich_width(app, font, text, strcspn(text, "\n")) : 0.0f;
}

void draw_fitted(App *app, TTF_Font *font, const char *text, float x, float y,
                        float max_width, SDL_Color color, bool small)
{
    (void)small;
    if (font == NULL || text == NULL || text[0] == '\0' || max_width <= 0.0f) return;
    char fitted[520];
    size_t length = 0U;
    const char *source = text;
    for (; *source != '\0' && length + 1U < 512U; ++source)
        fitted[length++] = (*source == '\n' || *source == '\r' || *source == '\t') ? ' ' : *source;
    if (*source != '\0')
        while (length > 0U && (((unsigned char)text[length]) & 0xc0U) == 0x80U) --length;
    fitted[length] = '\0';
    if (rich_width(app, font, fitted, length) <= max_width) {
        draw_rich_span(app, font, fitted, length, x, y, color);
        return;
    }
    const char *ellipsis = "\xE2\x80\xA6";
    const float ellipsis_width = span_width(font, ellipsis, strlen(ellipsis));
    if (ellipsis_width > max_width) return;
    size_t keep = rich_fit(app, font, fitted, length, max_width - ellipsis_width, NULL);
    while (keep > 0U && fitted[keep - 1U] == ' ') --keep;
    memcpy(fitted + keep, ellipsis, 4U);
    draw_rich_span(app, font, fitted, keep + 3U, x, y, color);
}

float font_line(TTF_Font *font)
{
    return font ? (float)TTF_GetFontHeight(font) : 16.0f;
}

int pixel_scale(const App *app)
{
    return app->layout.pixel_scale > 0 ? app->layout.pixel_scale : 1;
}

float px(const App *app, float value)
{
    return value * (float)pixel_scale(app);
}

float pixel_height(const App *app)
{
    return pixel_text_height(pixel_scale(app));
}

void draw_pixel(App *app, const char *text, float x, float y, SDL_Color color)
{
    if (text == NULL) return;
    if (pixel_text_supported(text)) draw_cached_text(app, NULL, text, x, y, color, -pixel_scale(app));
    else draw_font_text(app, app->font_small, text, x, y + (pixel_height(app) - font_line(app->font_small)) * 0.5f, color);
}

float pixel_width(App *app, const char *text)
{
    if (text == NULL) return 0.0f;
    if (pixel_text_supported(text)) return pixel_text_width(text, pixel_scale(app));
    return text_width(app, app->font_small, text);
}

void draw_pixel_fitted(App *app, const char *text, float x, float y, float max_width, SDL_Color color)
{
    if (text == NULL || max_width <= 0.0f) return;
    if (!pixel_text_supported(text)) {
        draw_fitted(app, app->font_small, text, x, y + (pixel_height(app) - font_line(app->font_small)) * 0.5f,
                    max_width, color, true);
        return;
    }
    char buffer[160];
    copy_text(buffer, sizeof(buffer), text);
    if (pixel_width(app, buffer) <= max_width) {
        draw_pixel(app, buffer, x, y, color);
        return;
    }
    size_t length = strlen(buffer);
    while (length > 0U) {
        --length;
        while (length > 0U && (((unsigned char)buffer[length]) & 0xc0U) == 0x80U) --length;
        buffer[length] = '\0';
        char candidate[168];
        snprintf(candidate, sizeof(candidate), "%s\xE2\x80\xA6", buffer);
        if (pixel_width(app, candidate) <= max_width) {
            draw_pixel(app, candidate, x, y, color);
            return;
        }
    }
}

void close_fonts(App *app)
{
    TTF_Font **fonts[] = {&app->font, &app->font_small, &app->font_title, &app->font_bold, &app->emoji_font,
                          &app->font_italic, &app->font_mono, &app->glyph_probe};
    for (size_t i = 0; i < sizeof(fonts) / sizeof(fonts[0]); ++i) {
        if (*fonts[i]) TTF_CloseFont(*fonts[i]);
        *fonts[i] = NULL;
    }
    for (size_t i = 0U; i < app->fallback_font_count; ++i) TTF_CloseFont(app->fallback_fonts[i]);
    app->fallback_font_count = 0U;
}

typedef struct FallbackFace {
    const char *regular;
    const char *bold;
} FallbackFace;

static const FallbackFace fallback_faces[] = {
    {"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"},
    {"/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf", "/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf"},
    {"/usr/share/fonts/truetype/noto/NotoSansArabic-Regular.ttf", "/usr/share/fonts/truetype/noto/NotoSansArabic-Bold.ttf"},
    {"/usr/share/fonts/truetype/noto/NotoSansHebrew-Regular.ttf", "/usr/share/fonts/truetype/noto/NotoSansHebrew-Bold.ttf"},
    {"/usr/share/fonts/truetype/noto/NotoSansDevanagari-Regular.ttf", "/usr/share/fonts/truetype/noto/NotoSansDevanagari-Bold.ttf"},
    {"/usr/share/fonts/truetype/noto/NotoSansBengali-Regular.ttf", "/usr/share/fonts/truetype/noto/NotoSansBengali-Bold.ttf"},
    {"/usr/share/fonts/truetype/noto/NotoSansTamil-Regular.ttf", "/usr/share/fonts/truetype/noto/NotoSansTamil-Bold.ttf"},
    {"/usr/share/fonts/truetype/noto/NotoSansThai-Regular.ttf", "/usr/share/fonts/truetype/noto/NotoSansThai-Bold.ttf"},
    {"/usr/share/fonts/truetype/noto/NotoSansGeorgian-Regular.ttf", "/usr/share/fonts/truetype/noto/NotoSansGeorgian-Bold.ttf"},
    {"/usr/share/fonts/truetype/noto/NotoSansArmenian-Regular.ttf", "/usr/share/fonts/truetype/noto/NotoSansArmenian-Bold.ttf"},
    {"/usr/share/fonts/truetype/noto/NotoSansEthiopic-Regular.ttf", "/usr/share/fonts/truetype/noto/NotoSansEthiopic-Bold.ttf"},
    {"/usr/share/fonts/truetype/noto/NotoSansKhmer-Regular.ttf", "/usr/share/fonts/truetype/noto/NotoSansKhmer-Bold.ttf"},
    {"/usr/share/fonts/truetype/noto/NotoSansMyanmar-Regular.ttf", "/usr/share/fonts/truetype/noto/NotoSansMyanmar-Bold.ttf"},
    {"/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", "/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc"},
    {"/usr/share/fonts/truetype/wqy/wqy-microhei.ttc", NULL},
    {"/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf", NULL},
    {"/usr/share/fonts/truetype/freefont/FreeSans.ttf", "/usr/share/fonts/truetype/freefont/FreeSansBold.ttf"}
};

static bool font_file_exists(const char *path)
{
    return path != NULL && path[0] != '\0' && SDL_GetPathInfo(path, NULL);
}

static void attach_fallback(App *app, TTF_Font *font, const char *path, float size, TTF_FontStyleFlags style)
{
    if (font == NULL || app->fallback_font_count >= MAX_FALLBACK_FONTS || !font_file_exists(path)) return;
    TTF_Font *fallback = TTF_OpenFont(path, size);
    if (fallback == NULL) return;
    configure_font(fallback);
    if (style != TTF_STYLE_NORMAL) TTF_SetFontStyle(fallback, style);
    if (!TTF_AddFallbackFont(font, fallback)) {
        TTF_CloseFont(fallback);
        return;
    }
    app->fallback_fonts[app->fallback_font_count++] = fallback;
}

/* Bundled IBM Plex Sans for the scripts Space Grotesk lacks, before anything the system has. */
static const FallbackFace bundled_faces[] = {
    {"IBMPlexSans-Medium.ttf", "IBMPlexSans-Bold.ttf"},
    {"IBMPlexSansArabic-Medium.ttf", "IBMPlexSansArabic-Bold.ttf"},
    {"IBMPlexSansHebrew-Medium.ttf", "IBMPlexSansHebrew-Bold.ttf"},
    {"IBMPlexSansDevanagari-Medium.ttf", "IBMPlexSansDevanagari-Bold.ttf"},
    {"IBMPlexSansThai-Medium.ttf", "IBMPlexSansThai-Bold.ttf"}
};

static bool bundled_font_path(const char *name, char *out, size_t capacity)
{
    const char *base = SDL_GetBasePath();
    const char *home = getenv("TINYTG_HOME");
    const char *configured = getenv("TINYTG_FONT_DIR");
    if (configured != NULL && configured[0] != '\0') {
        snprintf(out, capacity, "%s/%s", configured, name);
        if (font_file_exists(out)) return true;
    }
    if (home != NULL && home[0] != '\0') {
        snprintf(out, capacity, "%s/fonts/%s", home, name);
        if (font_file_exists(out)) return true;
    }
    if (base == NULL) return false;
    snprintf(out, capacity, "%sfonts/%s", base, name);
    if (font_file_exists(out)) return true;
    snprintf(out, capacity, "%s../fonts/%s", base, name);
    return font_file_exists(out);
}

static void attach_fallbacks(App *app, TTF_Font *font, float size, bool bold, bool italic, const char *skip)
{
    const char *extra = getenv("TINYTG_FALLBACK_FONTS");
    if (extra != NULL && extra[0] != '\0') {
        char list[2048];
        copy_text(list, sizeof(list), extra);
        for (char *part = strtok(list, ":"); part != NULL; part = strtok(NULL, ":"))
            attach_fallback(app, font, part, size, bold ? TTF_STYLE_BOLD : TTF_STYLE_NORMAL);
    }
    for (size_t i = 0U; i < sizeof(bundled_faces) / sizeof(bundled_faces[0]); ++i) {
        char path[1200];
        if (bundled_font_path(bold ? bundled_faces[i].bold : bundled_faces[i].regular, path, sizeof(path)))
            attach_fallback(app, font, path, size, italic ? TTF_STYLE_ITALIC : TTF_STYLE_NORMAL);
    }
    for (size_t i = 0U; i < sizeof(fallback_faces) / sizeof(fallback_faces[0]); ++i) {
        const FallbackFace *face = &fallback_faces[i];
        if (skip != NULL && strcmp(skip, face->regular) == 0) continue;
        const bool real_bold = bold && font_file_exists(face->bold);
        TTF_FontStyleFlags style = TTF_STYLE_NORMAL;
        if (bold && !real_bold) style |= TTF_STYLE_BOLD;
        if (italic) style |= TTF_STYLE_ITALIC;
        attach_fallback(app, font, real_bold ? face->bold : face->regular, size, style);
    }
}

static int count_fallback_faces(const char *skip)
{
    int count = 0;
    char path[1200];
    for (size_t i = 0U; i < sizeof(bundled_faces) / sizeof(bundled_faces[0]); ++i)
        if (bundled_font_path(bundled_faces[i].regular, path, sizeof(path))) ++count;
    for (size_t i = 0U; i < sizeof(fallback_faces) / sizeof(fallback_faces[0]); ++i)
        if (font_file_exists(fallback_faces[i].regular) && (skip == NULL || strcmp(skip, fallback_faces[i].regular) != 0)) ++count;
    return count;
}

static TTF_Font *open_font_candidate(const char *directory, const char *name, float size, char *chosen, size_t capacity)
{
    char path[1200];
    if (directory && directory[0]) {
        const size_t length = strlen(directory);
        snprintf(path, sizeof(path), "%s%s%s", directory, directory[length - 1U] == '/' ? "" : "/", name);
    } else copy_text(path, sizeof(path), name);
    TTF_Font *font = TTF_OpenFont(path, size);
    if (font && chosen) copy_text(chosen, capacity, path);
    return font;
}

static void configure_font(TTF_Font *font)
{
    if (font) TTF_SetFontHinting(font, TTF_HINTING_LIGHT);
}

bool load_font(App *app)
{
    clear_text_textures(app);
    clear_emoji_icons(app);
    close_fonts(app);
    ++app->font_generation;
    static const float scales[3] = {0.9f, 1.0f, 1.15f};
    const float k = (float)current_layout(app).pixel_scale;
    const float scale = scales[app->font_scale_index >= 0 && app->font_scale_index <= 2 ? app->font_scale_index : 1] * k;
    char base_fonts[1100] = "";
    char parent_fonts[1100] = "";
    const char *base = SDL_GetBasePath();
    if (base) {
        snprintf(base_fonts, sizeof(base_fonts), "%sfonts", base);
        snprintf(parent_fonts, sizeof(parent_fonts), "%s../fonts", base);
    }
    char home_fonts[1100] = "";
    const char *home = getenv("TINYTG_HOME");
    if (home && home[0]) snprintf(home_fonts, sizeof(home_fonts), "%s/fonts", home);
    const char *directories[] = {getenv("TINYTG_FONT_DIR"), home_fonts, base_fonts, parent_fonts};
    typedef struct Family { const char *regular; const char *bold; float body; bool bundled; } Family;
    static const Family families[] = {
        {"SpaceGrotesk-Medium.ttf", "SpaceGrotesk-Bold.ttf", 14.0f, true},
        {"SpaceGrotesk-Regular.ttf", "SpaceGrotesk-Bold.ttf", 14.0f, true},
        {"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 13.0f, false},
        {"/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf", "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf", 14.0f, false},
        {"/usr/share/fonts/truetype/liberation2/LiberationSans-Regular.ttf", "/usr/share/fonts/truetype/liberation2/LiberationSans-Bold.ttf", 14.0f, false},
        {"/usr/share/fonts/opentype/urw-base35/NimbusSans-Regular.otf", "/usr/share/fonts/opentype/urw-base35/NimbusSans-Bold.otf", 14.0f, false},
        {"/usr/share/fonts/truetype/freefont/FreeSans.ttf", "/usr/share/fonts/truetype/freefont/FreeSansBold.ttf", 14.0f, false}
    };
    char regular_path[1200] = "";
    char bold_path[1200] = "";
    float body = 14.0f;
    const char *configured = getenv("TINYTG_FONT");
    if (configured && configured[0]) {
        TTF_Font *probe = TTF_OpenFont(configured, 14.0f);
        if (probe) {
            TTF_CloseFont(probe);
            copy_text(regular_path, sizeof(regular_path), configured);
            const char *configured_bold = getenv("TINYTG_FONT_BOLD");
            if (configured_bold && configured_bold[0]) copy_text(bold_path, sizeof(bold_path), configured_bold);
        }
    }
    for (size_t f = 0U; regular_path[0] == '\0' && f < sizeof(families) / sizeof(families[0]); ++f) {
        const size_t directory_count = families[f].bundled ? sizeof(directories) / sizeof(directories[0]) : 1U;
        for (size_t d = 0U; d < directory_count && regular_path[0] == '\0'; ++d) {
            const char *directory = families[f].bundled ? directories[d] : NULL;
            if (families[f].bundled && (directory == NULL || directory[0] == '\0')) continue;
            TTF_Font *probe = open_font_candidate(directory, families[f].regular, 14.0f, regular_path, sizeof(regular_path));
            if (!probe) continue;
            TTF_CloseFont(probe);
            body = families[f].body;
            TTF_Font *bold = open_font_candidate(directory, families[f].bold, 14.0f, bold_path, sizeof(bold_path));
            if (bold) TTF_CloseFont(bold);
            else bold_path[0] = '\0';
        }
    }
    if (regular_path[0] == '\0') {
        copy_text(app->status, sizeof(app->status), "Install DejaVu Sans, Liberation Sans, or set TINYTG_FONT.");
        return false;
    }
    app->font = TTF_OpenFont(regular_path, body * scale);
    app->font_small = TTF_OpenFont(regular_path, (body - 2.0f) * scale);
    const char *heavy = bold_path[0] ? bold_path : regular_path;
    app->font_bold = TTF_OpenFont(heavy, body * scale);
    app->font_title = TTF_OpenFont(heavy, (body + 3.0f) * scale);
    if (!bold_path[0]) {
        if (app->font_bold) TTF_SetFontStyle(app->font_bold, TTF_STYLE_BOLD);
        if (app->font_title) TTF_SetFontStyle(app->font_title, TTF_STYLE_BOLD);
    }
    configure_font(app->font);
    configure_font(app->font_small);
    configure_font(app->font_bold);
    configure_font(app->font_title);
    app->font_italic = TTF_OpenFont(regular_path, body * scale);
    if (app->font_italic) {
        TTF_SetFontStyle(app->font_italic, TTF_STYLE_ITALIC);
        configure_font(app->font_italic);
    }
    const char *mono_path = getenv("TINYTG_FONT_MONO");
    if (!mono_path || !mono_path[0]) mono_path = "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf";
    app->font_mono = TTF_OpenFont(mono_path, (body - 1.5f) * scale);
    if (app->font_mono) configure_font(app->font_mono);
    attach_fallbacks(app, app->font, body * scale, false, false, regular_path);
    attach_fallbacks(app, app->font_small, (body - 2.0f) * scale, false, false, regular_path);
    attach_fallbacks(app, app->font_bold, body * scale, true, false, regular_path);
    attach_fallbacks(app, app->font_title, (body + 3.0f) * scale, true, false, regular_path);
    attach_fallbacks(app, app->font_italic, body * scale, false, true, regular_path);
    attach_fallbacks(app, app->font_mono, (body - 1.5f) * scale, false, false, NULL);
    app->fallback_face_count = count_fallback_faces(regular_path);
    app->glyph_probe = TTF_OpenFont(regular_path, body * scale);
    const char *emoji_path = getenv("TINYTG_EMOJI_FONT");
    if (!emoji_path || !emoji_path[0]) emoji_path = "/usr/share/fonts/truetype/noto/NotoColorEmoji.ttf";
    app->emoji_font = TTF_OpenFont(emoji_path, 109.0f);
    SDL_Log("TinyTG font: %s (bold %s), emoji %s, %d fallback fonts", regular_path, bold_path[0] ? bold_path : "synthetic",
            app->emoji_font ? emoji_path : "unavailable", app->fallback_face_count);
    return app->font && app->font_small && app->font_bold && app->font_title;
}
