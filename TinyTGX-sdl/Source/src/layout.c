#include "layout.h"
#include "frame_stats.h"
#include "chat_actions.h"
#include "requests.h"
#include "state.h"
#include "text.h"
#include "ui.h"

static bool message_is_visual(const Message *message);
static bool message_has_row_media(const Message *message);
static bool message_shows_sender(App *app, const Message *message);
static float message_max_width(const App *app, const ChatLayout *layout);
static void measure_message_text(App *app, Message *message, float width);
static float reactions_width(App *app, const Message *message);
static size_t message_view_start(App *app, const ChatLayout *layout, size_t end);

ChatLayout compute_layout(const App *app, float width, float height)
{
    ChatLayout layout;
    memset(&layout, 0, sizeof(layout));
    layout.pixel_scale = width >= 1800.0f && height >= 1000.0f ? 2 : 1;
    const float k = (float)layout.pixel_scale;
    const float bar = 20.0f * k;
    layout.status = (Box){0.0f, 0.0f, width, bar};
    layout.footer = (Box){0.0f, height - bar, width, bar};
    const float margin = (width < 900.0f ? 6.0f : 8.0f) * k;
    const float top = bar + margin;
    const float bottom = height - bar - margin;
    float sidebar = SDL_clamp(width * 0.28f, 236.0f * k, 340.0f * k);
    if (width - sidebar - margin * 3.0f < 320.0f * k) sidebar = fmaxf(180.0f * k, width * 0.36f);
    layout.left = (Box){margin, top, sidebar, bottom - top};
    layout.right = (Box){margin * 2.0f + sidebar, top, width - margin * 3.0f - sidebar, bottom - top};
    const float bar_height = 16.0f * k;
    layout.left_body = (Box){layout.left.x + 2.0f, layout.left.y + bar_height + 4.0f,
                             layout.left.w - 4.0f, layout.left.h - bar_height - 6.0f};
    layout.right_body = (Box){layout.right.x + 2.0f, layout.right.y + bar_height + 4.0f,
                              layout.right.w - 4.0f, layout.right.h - bar_height - 6.0f};
    const float pad = 8.0f * k;
    const float control = 26.0f * k;
    const Box body = layout.left_body;
    layout.misc = (Box){body.x + body.w - pad - control, body.y + pad, control, control};
    layout.search = (Box){body.x + pad, body.y + pad, layout.misc.x - body.x - pad - 6.0f * k, control};
    layout.saved = (Box){body.x + pad, layout.search.y + control + 8.0f * k, body.w - pad * 2.0f, control};
    layout.archive = (Box){body.x + pad, layout.saved.y + control + 6.0f * k, body.w - pad * 2.0f, control};
    float above_list = layout.archive.y + control;
    if (folder_tab_count(app) > 0U && !app->show_archive) {
        layout.folders = (Box){body.x + pad, above_list + 6.0f * k, body.w - pad * 2.0f, 20.0f * k};
        above_list = layout.folders.y + layout.folders.h;
    }
    const float list_top = above_list + 8.0f * k + 3.0f + 6.0f * k;
    layout.list = (Box){body.x + pad, list_top, body.w - pad * 2.0f, body.y + body.h - list_top - 4.0f * k};
    float row = (app->compact_rows ? 44.0f : 50.0f) + (app->font_scale_index == 2 ? 6.0f : 0.0f);
    layout.row_height = row * k;
    const Box right = layout.right_body;
    const float composer_height = 44.0f * k;
    layout.composer = (Box){right.x, right.y + right.h - composer_height, right.w, composer_height};
    layout.messages = (Box){right.x, right.y, right.w, layout.composer.y - 2.0f - right.y};
    if (app->replying_to_id != 0 || app->editing_message_id != 0) {
        const float reply_height = 28.0f * k;
        layout.reply = (Box){right.x, layout.messages.y + layout.messages.h - reply_height, right.w, reply_height};
        layout.messages.h -= reply_height;
    }
    return layout;
}

ChatLayout current_layout(App *app)
{
    int width = 0, height = 0;
    if (app->renderer) SDL_GetRenderOutputSize(app->renderer, &width, &height);
    if (width <= 0 || height <= 0) { width = 1024; height = 600; }
    app->layout = compute_layout(app, (float)width, (float)height);
    return app->layout;
}

static bool message_is_visual(const Message *message)
{
    /* A video draws even without a thumbnail: its first frame is saved once it has been downloaded. */
    const bool video = message->media_kind == MEDIA_VIDEO || message->media_kind == MEDIA_ANIMATION || message->media_kind == MEDIA_VIDEO_NOTE;
    return (message->file_id > 0 || (video && message->full_file_id > 0)) && (message->media_kind == MEDIA_PHOTO || message->media_kind == MEDIA_VIDEO ||
           message->media_kind == MEDIA_ANIMATION || message->media_kind == MEDIA_STICKER ||
           message->media_kind == MEDIA_VIDEO_NOTE || message->media_kind == MEDIA_DOCUMENT);
}

static bool message_has_row_media(const Message *message)
{
    return !message_is_visual(message) && (message->media_kind == MEDIA_VOICE || message->media_kind == MEDIA_AUDIO ||
           message->media_kind == MEDIA_DOCUMENT || (message->media_kind != MEDIA_NONE && message->full_file_id > 0));
}

static bool message_shows_sender(App *app, const Message *message)
{
    Chat *chat = find_chat(app, app->active_chat_id);
    if (chat == NULL || message->outgoing || message->service) return false;
    if (chat->is_channel && message->sender_chat_id == chat->id) return false;
    return chat->is_group || chat->is_channel;
}

float message_pad_x(const App *app) { return px(app, 10.0f); }

float message_pad_y(const App *app) { return px(app, 7.0f); }

static float message_max_width(const App *app, const ChatLayout *layout)
{
    return fmaxf(px(app, 140.0f), fminf(layout->messages.w * 0.74f, px(app, 560.0f)));
}

static void measure_message_text(App *app, Message *message, float width)
{
    if (message->layout_generation == app->font_generation && fabsf(message->layout_key - width) < 0.5f) return;
    const TextStyle style = {message->spans, message->span_count, message->spoiler_revealed, 0};
    message->layout_text_height = styled_layout(app, app->font, message->text, width, 0.0f, 0.0f, C_TEXT, false,
                                                &message->layout_text_width, &style);
    message->layout_key = width;
    message->layout_generation = app->font_generation;
}

static float reactions_width(App *app, const Message *message)
{
    float width = 0.0f;
    for (size_t i = 0; i < message->reaction_count; ++i) {
        char count[16];
        snprintf(count, sizeof(count), "%d", message->reaction_total[i]);
        width += px(app, 8.0f) + emoji_pixels(app->font_small) + px(app, 4.0f) + pixel_width(app, count) + px(app, 4.0f);
    }
    return width;
}

void message_geometry(App *app, Message *message, const ChatLayout *layout, MessageGeometry *geometry)
{
    memset(geometry, 0, sizeof(*geometry));
    const float max_width = message_max_width(app, layout);
    if (message->service) {
        const float service_max = fminf(layout->messages.w - px(app, 40.0f), px(app, 460.0f));
        measure_message_text(app, message, service_max - px(app, 20.0f));
        geometry->text_width = message->layout_text_width;
        geometry->text_height = message->layout_text_height;
        geometry->inner_width = geometry->text_width;
        geometry->width = ceilf(geometry->text_width + px(app, 20.0f));
        geometry->height = ceilf(geometry->text_height + px(app, 8.0f));
        return;
    }
    const float pad_x = message_pad_x(app);
    const float pad_y = message_pad_y(app);
    geometry->visual = message_is_visual(message);
    if (message_shows_sender(app, message)) geometry->sender_height = pixel_height(app) + px(app, 6.0f);
    if (message->reply_to_id != 0) geometry->reply_height = px(app, 30.0f);
    if (message->forward_from[0] != '\0') geometry->forward_height = pixel_height(app) + px(app, 6.0f);
    if (message->reaction_count > 0U) geometry->reactions_height = px(app, 24.0f);
    if (message->has_comments) geometry->comments_height = px(app, 26.0f);
    if (message->send_failed || message->send_pending) geometry->status_height = pixel_height(app) + px(app, 6.0f);
    float content_width = 0.0f;
    if (geometry->visual) {
        float source_width = (float)message->media_width;
        float source_height = (float)message->media_height;
        if (source_width <= 0.0f || source_height <= 0.0f) { source_width = 4.0f; source_height = 3.0f; }
        const bool small = message->media_kind == MEDIA_STICKER || message->media_kind == MEDIA_VIDEO_NOTE ||
                           message->media_kind == MEDIA_DOCUMENT;
        const float limit_width = fminf(max_width, px(app, small ? 150.0f : 320.0f));
        const float limit_height = fminf(layout->messages.h * 0.55f, px(app, small ? 150.0f : 220.0f));
        const float scale = fminf(limit_width / source_width, limit_height / source_height);
        geometry->image_width = floorf(source_width * scale);
        geometry->image_height = floorf(source_height * scale);
        const size_t index = message >= app->messages && message < app->messages + app->message_count
                             ? (size_t)(message - app->messages) : app->message_count;
        if (index < app->message_count && message->album_id != 0) {
            geometry->album_first = album_first(app, index);
            geometry->album_count = index - geometry->album_first + 1U;
            geometry->caption_index = index;
            for (size_t i = geometry->album_first; i <= index; ++i)
                if (app->messages[i].text[0]) { geometry->caption_index = i; break; }
        }
        if (geometry->album_count > 1U) {
            const size_t columns = geometry->album_count == 2U || geometry->album_count == 4U ? 2U : 3U;
            const size_t rows = (geometry->album_count + columns - 1U) / columns;
            const float card = fminf(max_width, px(app, 330.0f));
            const float tile = floorf((card - 4.0f - (float)(columns - 1U) * 2.0f) / (float)columns);
            geometry->image_width = card - 4.0f;
            geometry->image_height = (float)rows * tile + (float)(rows - 1U) * 2.0f;
        }
        geometry->width = fmaxf(px(app, 180.0f), geometry->image_width + 4.0f);
        geometry->width = fminf(geometry->width, max_width);
        geometry->image_width = fminf(geometry->image_width, geometry->width - 4.0f);
        /* Size and dimensions of pictures live in DETAILS; for a file its size is the point. */
        geometry->info_height = message->media_kind == MEDIA_DOCUMENT ? px(app, 20.0f) : 2.0f;
        geometry->media_height = titlebar_height(app) + 2.0f + geometry->image_height + geometry->info_height;
        geometry->inner_width = geometry->width - pad_x * 2.0f;
        Message *caption = geometry->album_count > 1U ? &app->messages[geometry->caption_index] : message;
        if (caption->text[0]) {
            measure_message_text(app, caption, geometry->inner_width);
            geometry->text_width = caption->layout_text_width;
            geometry->text_height = caption->layout_text_height;
        }
        float height = 2.0f + geometry->media_height;
        const float extra = geometry->sender_height + geometry->forward_height + geometry->reply_height + geometry->text_height +
                            geometry->reactions_height + geometry->comments_height + geometry->status_height;
        const bool gif = message->media_kind == MEDIA_ANIMATION && geometry->album_count <= 1U;
        const float beyond_sender = extra - geometry->sender_height;
        if (gif && beyond_sender > 0.0f) {
            geometry->bare = geometry->captioned = true;
            geometry->media_height = geometry->image_height + px(app, 6.0f);
            geometry->height = geometry->media_height + extra + pad_y * 2.0f;
            return;
        }
        if (gif) geometry->sender_height = 0.0f; /* the name goes into the time chip */
        if ((gif || (message->media_kind == MEDIA_STICKER && extra <= 0.0f)) && geometry->album_count <= 1U) {
            geometry->bare = true;
            geometry->width = fmaxf(geometry->image_width, px(app, 60.0f));
            geometry->media_height = geometry->image_height;
            geometry->height = geometry->image_height + px(app, 18.0f);
            return;
        }
        if (extra > 0.0f) height += pad_y * 2.0f + extra;
        geometry->height = height + 2.0f;
        return;
    }
    if (message_has_row_media(message)) {
        geometry->media_height = px(app, 32.0f);
        content_width = px(app, 236.0f);
    }
    const float inner_max = max_width - pad_x * 2.0f;
    if (message->text[0]) {
        measure_message_text(app, message, inner_max);
        geometry->text_width = message->layout_text_width;
        geometry->text_height = message->layout_text_height;
        content_width = fmaxf(content_width, geometry->text_width);
    }
    if (geometry->sender_height > 0.0f) content_width = fmaxf(content_width, fminf(inner_max, pixel_width(app, message->sender)));
    if (geometry->forward_height > 0.0f) content_width = fmaxf(content_width, fminf(inner_max, px(app, 40.0f) + pixel_width(app, message->forward_from)));
    if (geometry->reply_height > 0.0f) content_width = fmaxf(content_width, px(app, 150.0f));
    if (geometry->reactions_height > 0.0f) content_width = fmaxf(content_width, fminf(inner_max, reactions_width(app, message)));
    if (geometry->status_height > 0.0f) content_width = fmaxf(content_width, px(app, 90.0f));
    if (geometry->comments_height > 0.0f) content_width = fmaxf(content_width, px(app, 150.0f));
    content_width = fminf(fmaxf(content_width, px(app, 24.0f)), inner_max);
    geometry->inner_width = content_width;
    geometry->width = ceilf(content_width + pad_x * 2.0f);
    float stack = geometry->sender_height + geometry->forward_height + geometry->reply_height + geometry->text_height +
                  geometry->reactions_height + geometry->comments_height + geometry->status_height;
    if (geometry->media_height > 0.0f) stack += geometry->media_height + (message->text[0] ? px(app, 6.0f) : 0.0f);
    geometry->height = ceilf(stack + pad_y * 2.0f);
}

float message_gap(const App *app)
{
    return px(app, 12.0f);
}

static size_t message_view_start(App *app, const ChatLayout *layout, size_t end)
{
    const float available = fmaxf(1.0f, layout->messages.h - px(app, 20.0f));
    float used = 0.0f;
    size_t start = end;
    while (start > 0U) {
        if (album_hidden(app, start - 1U)) {
            --start;
            continue;
        }
        MessageGeometry geometry;
        message_geometry(app, &app->messages[start - 1U], layout, &geometry);
        const float row = geometry.height + message_gap(app) + unread_divider_height(app, start - 1U);
        if (start < end && used + row > available) break;
        used += row;
        --start;
    }
    return start;
}

bool album_hidden(const App *app, size_t index)
{
    if (index + 1U >= app->message_count) return false;
    const int64_t album = app->messages[index].album_id;
    return album != 0 && app->messages[index + 1U].album_id == album;
}

size_t album_lead(const App *app, size_t index)
{
    while (album_hidden(app, index)) ++index;
    return index;
}

size_t album_first(const App *app, size_t lead)
{
    while (lead > 0U && app->messages[lead].album_id != 0 && app->messages[lead - 1U].album_id == app->messages[lead].album_id)
        --lead;
    return lead;
}

float unread_divider_height(App *app, size_t index)
{
    if (app->unread_after_id == 0 || index >= app->message_count) return 0.0f;
    for (size_t i = 0U; i < app->message_count; ++i) {
        const Message *message = &app->messages[i];
        if (message->id > app->unread_after_id && !message->outgoing) {
            if (album_lead(app, i) != index) return 0.0f;
            if (i == 0U && !app->history_exhausted) return 0.0f;
            return px(app, 16.0f) + message_gap(app);
        }
    }
    return 0.0f;
}

void reveal_message_near_top(App *app, size_t index)
{
    if (index >= app->message_count) return;
    index = album_lead(app, index);
    const ChatLayout layout = current_layout(app);
    size_t end = index + 1U;
    while (end < app->message_count && message_view_start(app, &layout, end + 1U) <= index) ++end;
    set_message_scroll(app, app->message_count - end);
}

size_t focused_message_index(App *app)
{
    for (size_t i = 0U; i < app->message_count; ++i) {
        if (app->messages[i].id != app->focused_message_id) continue;
        const size_t lead = album_lead(app, i);
        app->focused_message_id = app->messages[lead].id;
        return lead;
    }
    if (app->message_count == 0U) return 0U;
    const size_t end = app->message_count > app->message_scroll ? app->message_count - app->message_scroll : 1U;
    app->focused_message_id = app->messages[end - 1U].id;
    return end - 1U;
}

static float message_unit(App *app, const ChatLayout *layout, size_t index)
{
    if (index >= app->message_count || album_hidden(app, index)) return 0.0f;
    MessageGeometry geometry;
    message_geometry(app, &app->messages[index], layout, &geometry);
    return geometry.height + message_gap(app) + unread_divider_height(app, index);
}

static float scroll_toward_newer(App *app, const ChatLayout *layout, float pixels)
{
    float moved = 0.0f;
    float remaining = pixels;
    while (remaining > 0.0f) {
        if (app->message_offset >= remaining) {
            app->message_offset -= remaining;
            moved += remaining;
            break;
        }
        moved += app->message_offset;
        remaining -= app->message_offset;
        app->message_offset = 0.0f;
        if (app->message_scroll == 0U) break;
        --app->message_scroll;
        app->message_offset = message_unit(app, layout, app->message_count - app->message_scroll - 1U);
    }
    return moved;
}

static float content_above_anchor(App *app, const ChatLayout *layout, float limit)
{
    const size_t end = app->message_count - app->message_scroll;
    float total = 0.0f;
    for (size_t i = end; i > 0U && total <= limit; --i) total += message_unit(app, layout, i - 1U);
    return total;
}

float scroll_messages_by(App *app, float pixels)
{
    if (app->message_count == 0U || pixels == 0.0f) return 0.0f;
    const ChatLayout layout = current_layout(app);
    const Box area = layout.messages;
    if (app->message_scroll >= app->message_count) app->message_scroll = app->message_count - 1U;
    if (pixels < 0.0f) {
        const float moved = scroll_toward_newer(app, &layout, -pixels);
        if (messages_at_bottom(app) && !app->history_at_newest) request_newer_history(app);
        return -moved;
    }
    float moved = 0.0f;
    float remaining = pixels;
    while (remaining > 0.0f) {
        const size_t anchor = app->message_count - app->message_scroll - 1U;
        const float unit = message_unit(app, &layout, anchor);
        if (app->message_offset + remaining < unit || anchor == 0U) {
            app->message_offset += remaining;
            moved += remaining;
            break;
        }
        const float step = unit - app->message_offset;
        moved += step;
        remaining -= step;
        app->message_offset = 0.0f;
        ++app->message_scroll;
    }
    const float viewport = area.h - px(app, 24.0f);
    const float above = content_above_anchor(app, &layout, app->message_offset + viewport * 3.0f);
    const float spare = above - app->message_offset - viewport;
    if (spare < viewport * 2.0f && !app->history_exhausted) request_older_history(app);
    if (spare < 0.0f && app->history_exhausted) moved -= scroll_toward_newer(app, &layout, -spare);
    return moved;
}

float distance_to_bottom(App *app)
{
    if (app->message_count == 0U) return 0.0f;
    const ChatLayout layout = current_layout(app);
    float distance = app->message_offset;
    for (size_t i = app->message_count - app->message_scroll; i < app->message_count; ++i)
        distance += message_unit(app, &layout, i);
    return distance;
}

void scroll_to_bottom_smooth(App *app)
{
    const ChatLayout layout = current_layout(app);
    const float viewport = layout.messages.h;
    if (app->reduced_motion || distance_to_bottom(app) > viewport * 3.0f) {
        size_t scroll = 0U;
        float span = 0.0f;
        while (!app->reduced_motion && scroll + 1U < app->message_count && span < viewport) {
            span += message_unit(app, &layout, app->message_count - scroll - 1U);
            ++scroll;
        }
        set_message_scroll(app, scroll);
    }
    app->scroll_velocity = 0.0f;
    app->scroll_pending = -distance_to_bottom(app);
}

void animate_message_scroll(App *app)
{
    if (app->scroll_pending == 0.0f && app->scroll_velocity == 0.0f) return;
    if (app->reduced_motion) {
        (void)scroll_messages_by(app, app->scroll_pending + app->scroll_velocity);
        app->scroll_pending = app->scroll_velocity = 0.0f;
        return;
    }
    const float frames = frame_scale(app);
    if (app->scroll_pending != 0.0f) {
        const float least = 1.5f * frames;
        float step = app->scroll_pending * frame_step(app, 0.24f);
        if (fabsf(step) < least) step = fabsf(app->scroll_pending) < least ? app->scroll_pending : copysignf(least, app->scroll_pending);
        const float moved = scroll_messages_by(app, step);
        app->scroll_pending -= step;
        if (fabsf(moved) < fabsf(step) * 0.5f || fabsf(app->scroll_pending) < 0.5f) app->scroll_pending = 0.0f;
    }
    if (app->scroll_velocity != 0.0f) {
        const float wanted = app->scroll_velocity * frames;
        const float moved = scroll_messages_by(app, wanted);
        app->scroll_velocity *= powf(0.94f, frames);
        if (fabsf(app->scroll_velocity) < 0.4f || fabsf(moved) < fabsf(wanted) * 0.5f) app->scroll_velocity = 0.0f;
    }
}

void reveal_focused_message(App *app)
{
    if (!app->message_count || app->focused_message_id == app->revealed_message_id) return;
    app->revealed_message_id = app->focused_message_id;
    const ChatLayout layout = current_layout(app);
    const Box area = layout.messages;
    const size_t selected = focused_message_index(app);
    if (app->message_scroll >= app->message_count) app->message_scroll = app->message_count - 1U;
    const size_t end = app->message_count - app->message_scroll;
    const float base = area.y + area.h - px(app, 12.0f) + app->message_offset;
    float bottom = base;
    if (selected + 1U < end) {
        for (size_t i = end - 1U; i > selected; --i) {
            bottom -= message_unit(app, &layout, i);
            if (base - bottom > area.h * 4.0f) break;
        }
    } else {
        for (size_t i = end; i <= selected && i < app->message_count; ++i) bottom += message_unit(app, &layout, i);
    }
    MessageGeometry geometry;
    message_geometry(app, &app->messages[selected], &layout, &geometry);
    const float top = bottom - geometry.height;
    const float margin = px(app, 14.0f);
    float need = 0.0f;
    if (top < area.y + margin || geometry.height > area.h - margin * 2.0f) need = area.y + margin - top;
    else if (bottom > area.y + area.h - margin) need = area.y + area.h - margin - bottom;
    if (fabsf(need) > area.h * 3.0f) {
        set_message_scroll(app, app->message_count - selected - 1U);
        return;
    }
    if (geometry.height > area.h - margin * 2.0f && need < 0.0f && top >= area.y + margin) need = 0.0f;
    app->scroll_velocity = 0.0f;
    app->scroll_pending = need;
}

void animate_chat_scroll(App *app)
{
    if (app->chat_scroll != app->chat_scroll_seen) app->chat_scroll_target = app->chat_scroll;
    const float gap = app->chat_scroll_target - app->chat_scroll;
    if (app->reduced_motion || fabsf(gap) < 0.75f) app->chat_scroll = app->chat_scroll_target;
    else app->chat_scroll += gap * frame_step(app, 0.28f);
    app->chat_scroll_seen = app->chat_scroll;
}

float chat_scroll_limit(App *app)
{
    const ChatLayout layout = current_layout(app);
    return fmaxf(0.0f, (float)chat_row_count(app) * layout.row_height - layout.list.h);
}

void scroll_chats(App *app, float delta)
{
    const ChatLayout layout = current_layout(app);
    const float limit = chat_scroll_limit(app);
    if (app->chat_scroll != app->chat_scroll_seen) app->chat_scroll_target = app->chat_scroll;
    app->chat_scroll_target = SDL_clamp(app->chat_scroll_target + delta, 0.0f, limit);
    app->chat_scroll_seen = app->chat_scroll;
    if (delta > 0.0f && app->search[0] == '\0' && app->active_folder_id == 0 && app->chat_scroll_target + 2.0f * layout.row_height >= limit)
        request_more_chats(app, app->show_archive);
}

void reveal_selected_chat(App *app)
{
    const ChatLayout layout = current_layout(app);
    const float row = layout.row_height;
    const float viewport = fmaxf(row, layout.list.h);
    const float top = (float)app->selected_chat * row;
    float target = app->chat_scroll_target;
    if (app->chat_scroll != app->chat_scroll_seen) target = app->chat_scroll;
    if (top < target) target = top;
    else if (top + row > target + viewport) target = top + row - viewport;
    app->chat_scroll_target = SDL_clamp(target, 0.0f, chat_scroll_limit(app));
    app->chat_scroll_seen = app->chat_scroll;
}
