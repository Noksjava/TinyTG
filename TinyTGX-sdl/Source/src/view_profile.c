#include "view_profile.h"
#include "motion.h"
#include "profile.h"
#include "state.h"
#include "text.h"
#include "ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static float profile_field(App *app, const char *label, const char *value, float x, float y, float w, bool draw);
static void profile_about(const Profile *profile, char *out, size_t capacity);
static float profile_content_height(App *app, float field_w);

static float profile_field(App *app, const char *label, const char *value, float x, float y, float w, bool draw)
{
    if (value == NULL || value[0] == '\0') return y;
    if (draw) draw_pixel(app, label, x, y + px(app, 4.0f), C_MUTED);
    const float value_x = x + px(app, 88.0f);
    const float height = rich_layout(app, app->font_small, value, w - px(app, 88.0f), value_x, y, C_TEXT, draw, NULL);
    return y + fmaxf(height, font_line(app->font_small)) + px(app, 8.0f);
}

static void profile_about(const Profile *profile, char *out, size_t capacity)
{
    copy_text(out, capacity, profile->about);
    if (strlen(out) > 220U) {
        size_t cut = 217U;
        while (cut > 0U && ((unsigned char)out[cut] & 0xC0U) == 0x80U) --cut;
        copy_text(out + cut, capacity - cut, "\xE2\x80\xA6");
    }
}

static float profile_content_height(App *app, float field_w)
{
    const Profile *profile = &app->profile;
    float y = 0.0f;
    if (app->profile_editing) return px(app, 90.0f);
    y = profile_field(app, "USERNAME", profile->username, 0.0f, y, field_w, false);
    y = profile_field(app, "PHONE", profile->phone, 0.0f, y, field_w, false);
    char about[sizeof(profile->about)];
    profile_about(profile, about, sizeof(about));
    y = profile_field(app, "BIO", about, 0.0f, y, field_w, false);
    if (profile->media_counts[0] != -2) y += px(app, 22.0f);
    return y + px(app, 14.0f) + px(app, 26.0f);
}

void draw_profile(App *app, float width, float height)
{
    if (!app->profile_open) return;
    const Profile *profile = &app->profile;
    const ChatLayout *layout = &app->layout;
    const float w = fminf(px(app, 440.0f), width - px(app, 24.0f));
    const float pad = px(app, 14.0f);
    const float avatar = px(app, 56.0f);
    const float wanted = titlebar_height(app) + 6.0f + pad * 2.0f + avatar + px(app, 14.0f) +
                         profile_content_height(app, w - 4.0f - pad * 2.0f);
    const float h = fminf(wanted, height - layout->status.h - layout->footer.h - px(app, 16.0f));
    const float x = width > px(app, 900.0f) ? layout->right.x + (layout->right.w - w) * 0.5f : (width - w) * 0.5f;
    const float y = layout->status.h + fmaxf(px(app, 8.0f), (height - layout->status.h - layout->footer.h - h) * 0.4f);
    const Box body = draw_window(app, x, y, w, h, profile->is_self ? "MY PROFILE" : "PROFILE", true, px(app, 6.0f));
    fill(app, body.x, body.y, body.w, body.h, C_CANVAS);
    add_hit(app, x, y, w + px(app, 6.0f), h + px(app, 6.0f), HIT_BLOCK, 0, 0U);
    Chat *chat = profile->chat_id != 0 ? find_chat(app, profile->chat_id) : NULL;
    Chat stand_in;
    if (chat == NULL) {
        memset(&stand_in, 0, sizeof(stand_in));
        stand_in.id = -profile->user_id;
        stand_in.private_user_id = profile->user_id;
        copy_text(stand_in.title, sizeof(stand_in.title), profile->title);
        const User *user = find_user(app, profile->user_id);
        if (user != NULL) stand_in.photo_file_id = user->photo_file_id;
        chat = &stand_in;
    }
    draw_avatar(app, chat, body.x + pad, body.y + pad, avatar);
    const float text_x = body.x + pad + avatar + px(app, 12.0f);
    const float text_w = body.x + body.w - pad - text_x;
    draw_fitted(app, app->font_bold, profile->title[0] ? profile->title : "Telegram", text_x, body.y + pad + px(app, 6.0f),
                text_w, C_TEXT, true);
    const char *kind = profile->is_self ? "your account" : (profile->user_id != 0 ? "" :
                       (profile->is_channel ? "channel" : "group"));
    char status[sizeof(profile->status) + 32];
    if (profile->status[0] && kind[0]) snprintf(status, sizeof(status), "%s \xC2\xB7 %s", kind, profile->status);
    else copy_text(status, sizeof(status), profile->status[0] ? profile->status : kind);
    draw_fitted(app, app->font_small, status, text_x, body.y + pad + px(app, 30.0f), text_w, C_MUTED, true);
    float row_y = body.y + pad + avatar + px(app, 14.0f);
    dotted_line(app, body.x + pad, body.x + body.w - pad, row_y - px(app, 6.0f));
    const float field_w = body.w - pad * 2.0f;
    if (app->profile_editing) {
        draw_pixel(app, app->profile_edit_bio ? "NEW BIO" : "NEW NAME", body.x + pad, row_y + px(app, 4.0f), C_TEXT);
        const float box_y = row_y + px(app, 20.0f);
        boxed(app, body.x + pad, box_y, field_w, px(app, 30.0f), C_SEARCH);
        draw_fitted(app, app->font_small, app->profile_edit, body.x + pad + px(app, 8.0f),
                    box_y + (px(app, 30.0f) - font_line(app->font_small)) * 0.5f, field_w - px(app, 20.0f), C_TEXT, true);
        const float caret = body.x + pad + px(app, 8.0f) + fminf(field_w - px(app, 20.0f), text_width(app, app->font_small, app->profile_edit)) + 1.0f;
        fill(app, caret, box_y + px(app, 6.0f), 2.0f, px(app, 18.0f), C_LINE);
        char counter[32];
        snprintf(counter, sizeof(counter), "%zu / %d", strlen(app->profile_edit), app->profile_edit_bio ? 70 : 128);
        draw_pixel(app, counter, body.x + body.w - pad - pixel_width(app, counter), row_y + px(app, 4.0f), C_MUTED);
        draw_pixel(app, "\xE2\x8F\x8E SAVE   ESC CANCEL", body.x + pad, box_y + px(app, 40.0f), C_TEXT);
        return;
    }
    row_y = profile_field(app, "USERNAME", profile->username, body.x + pad, row_y, field_w, true);
    row_y = profile_field(app, "PHONE", profile->phone, body.x + pad, row_y, field_w, true);
    char about[sizeof(profile->about)];
    profile_about(profile, about, sizeof(about));
    row_y = profile_field(app, profile->user_id != 0 ? "BIO" : "ABOUT", about, body.x + pad, row_y, field_w, true);
    if (profile->media_counts[0] != -2) {
        static const char *names[PROFILE_MEDIA_KINDS] = {"PHOTOS", "FILES", "LINKS", "VOICE"};
        char media[160];
        size_t used = 0U;
        media[0] = '\0';
        for (int i = 0; i < PROFILE_MEDIA_KINDS; ++i) {
            char count[16];
            if (profile->media_counts[i] < 0) copy_text(count, sizeof(count), "\xE2\x80\xA6");
            else snprintf(count, sizeof(count), "%d", profile->media_counts[i]);
            used += (size_t)snprintf(media + used, sizeof(media) - used, "%s%s %s", i ? "  \xC2\xB7  " : "", names[i], count);
            if (used >= sizeof(media)) break;
        }
        draw_pixel(app, "SHARED", body.x + pad, row_y + px(app, 4.0f), C_MUTED);
        draw_pixel(app, media, body.x + pad + px(app, 88.0f), row_y + px(app, 4.0f), C_TEXT);
    }
    const size_t count = profile_action_count(app);
    if (app->profile_selection >= count) app->profile_selection = count > 0U ? count - 1U : 0U;
    const float button_h = px(app, 26.0f);
    const float gap = px(app, 8.0f);
    const float button_w = (field_w - gap * (float)(count - 1U)) / (float)count;
    const float button_y = body.y + body.h - pad - button_h;
    for (size_t i = 0U; i < count; ++i) {
        const char *label = "";
        const int action = profile_action_at(app, i, &label);
        const float bx = body.x + pad + (float)i * (button_w + gap);
        const bool danger = action == PROFILE_ACTION_SIGN_OUT || action == PROFILE_ACTION_LEAVE || action == PROFILE_ACTION_BLOCK;
        draw_button(app, bx, button_y, button_w, button_h, label, i == app->profile_selection ? C_ACCENT : C_PANEL);
        if (danger && i != app->profile_selection) frame(app, bx + 2.0f, button_y + 2.0f, button_w - 4.0f, button_h - 4.0f, 1.0f, C_DANGER);
        add_hit(app, bx, button_y, button_w, button_h, HIT_PROFILE_BUTTON, 0, i);
        if (i == app->profile_selection) focus_outline(app, bx, button_y, button_w, button_h);
    }
}

/* Popups stack upwards from the bottom right corner, the newest at the bottom, and leave the composer free. */
void draw_toasts(App *app, float width, float height)
{
    if (app->toast_count == 0U) return;
    const ChatLayout *layout = &app->layout;
    const bool covered = app->settings_open || app->photo_viewer_open || app->video_open || app->reader_message_id != 0;
    const float margin = px(app, 14.0f);
    const float w = fminf(px(app, 340.0f), width - margin * 2.0f);
    const float line = font_line(app->font_small);
    const float h = titlebar_height(app) + line * 2.0f + px(app, 24.0f);
    const float rest_x = width - w - margin - px(app, 4.0f);
    float bottom = height - layout->footer.h - margin;
    if (covered && (app->photo_viewer_open || app->video_open)) bottom -= px(app, 70.0f);
    else if (!covered && app->active_chat_id != 0) bottom = layout->composer.y - px(app, 12.0f);
    const uint64_t now = SDL_GetTicks();
    for (size_t i = 0U; i < app->toast_count; ++i) {
        const Toast *toast = &app->toasts[i];
        const float y = bottom - h;
        const uint64_t spent = now > toast->tick ? now - toast->tick : 0U;
        float out = 1.0f - motion_progress(app, toast->shown, 180U);
        if (!app->motion_frozen && motion_on(app) && toast->lifetime > spent && toast->lifetime - spent < 150U)
            out = fmaxf(out, 1.0f - floorf((float)(toast->lifetime - spent) / 25.0f) / 6.0f);
        const float x = rest_x + (width - rest_x) * out;
        if (y < layout->status.h) break;
        const bool error = toast->kind == TOAST_ERROR;
        const bool plain = error || toast->kind == TOAST_INFO;
        const bool hovered = pointer_in(app, x, y, w, h);
        shadowed_panel(app, x, y, w, h, hovered && !error ? (SDL_Color){255, 232, 196, 255} : C_PANEL, px(app, 5.0f));
        const float edge = px(app, 6.0f);
        fill(app, x + 2.0f, y + 2.0f, edge, h - 4.0f, error ? C_DANGER : C_ACCENT);
        add_hit(app, x, y, w, h, HIT_TOAST, toast->chat_id, i);
        const float pad = px(app, 10.0f);
        float text_x = x + edge + pad;
        if (!plain) {
            const float size = h - px(app, 30.0f);
            const User *user = toast->sender_user_id != 0 ? find_user(app, toast->sender_user_id) : NULL;
            const Chat *chat = find_chat(app, toast->sender_chat_id != 0 ? toast->sender_chat_id : toast->chat_id);
            const bool person = toast->sender_user_id != 0;
            draw_identity_avatar(app, person ? toast->sender_user_id : toast->chat_id,
                                 person ? toast->sender : (chat != NULL ? chat->title : toast->title),
                                 user != NULL ? user->photo_file_id : (chat != NULL && !person ? chat->photo_file_id : 0),
                                 text_x, y + px(app, 11.0f), size);
            text_x += size + pad;
        }
        const float close = px(app, 20.0f);
        const float close_x = x + w - close - px(app, 6.0f);
        draw_button(app, close_x, y + px(app, 6.0f), close, close, "\xC3\x97", C_PANEL);
        add_hit(app, close_x, y + px(app, 6.0f), close, close, HIT_TOAST_CLOSE, 0, i);
        float right = close_x - px(app, 6.0f);
        if (toast->count > 1) {
            char badge[24];
            snprintf(badge, sizeof(badge), error ? "%d TIMES" : "%d NEW", toast->count);
            draw_badge(app, badge, right, y + px(app, 9.0f), false);
            right -= pixel_width(app, badge) + px(app, 14.0f);
        }
        char title[208];
        if (!plain && toast->sender[0] != '\0' && strcmp(toast->sender, toast->title) != 0)
            snprintf(title, sizeof(title), "%s \xC2\xB7 %s", toast->sender, toast->title);
        else copy_text(title, sizeof(title), toast->title);
        draw_fitted(app, app->font_bold, title, text_x, y + px(app, 6.0f), right - text_x, C_TEXT, true);
        const float text_y = y + px(app, 8.0f) + font_line(app->font_bold);
        float text_w = x + w - pad - text_x;
        if (toast->retry != RETRY_NONE) {
            const char *label = i == 0U ? "F2 RETRY" : "RETRY";
            const float button_w = pixel_width(app, label) + px(app, 16.0f);
            const float button_h = px(app, 24.0f);
            const float button_x = x + w - pad - button_w;
            const float button_y = y + h - button_h - px(app, 12.0f);
            draw_button(app, button_x, button_y, button_w, button_h, label, C_ACCENT);
            add_hit(app, button_x, button_y, button_w, button_h, HIT_TOAST_RETRY, 0, i);
            text_w = button_x - text_x - px(app, 8.0f);
        }
        const SDL_Rect clip = {(int)text_x, (int)text_y, (int)text_w, (int)ceilf(line * 2.0f)};
        SDL_SetRenderClipRect(app->renderer, &clip);
        (void)rich_layout(app, app->font_small, toast->text, text_w, text_x, text_y, C_TEXT, true, NULL);
        SDL_SetRenderClipRect(app->renderer, NULL);
        const uint64_t age = now > toast->tick ? now - toast->tick : 0U;
        const float left = app->demo_mode || toast->lifetime == 0U ? 0.7f :
                           fmaxf(0.0f, 1.0f - (float)age / (float)toast->lifetime);
        fill(app, x + edge + 2.0f, y + h - px(app, 5.0f), (w - edge - 4.0f) * left, px(app, 3.0f), error ? C_DANGER : C_ACCENT);
        bottom = y - px(app, 12.0f);
    }
}
