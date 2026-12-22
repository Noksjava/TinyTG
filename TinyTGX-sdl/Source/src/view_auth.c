#include "view_auth.h"
#include "text.h"
#include "ui.h"
#include "view_chats.h"

void draw_auth(App *app, float width, float height)
{
    const ChatLayout layout = app->layout;
    fill(app, 0.0f, 0.0f, width, height, C_BG);
    draw_status_bar(app, &layout);
    const float card_w = fminf(px(app, 460.0f), width - px(app, 40.0f));
    const bool qr_mode = app->qr_code != NULL &&
        strcmp(app->auth_state, "authorizationStateWaitOtherDeviceConfirmation") == 0;
    const float card_h = fminf(height - layout.status.h - layout.footer.h - px(app, 24.0f), px(app, qr_mode ? 420.0f : 300.0f));
    const float card_x = (width - card_w) * 0.5f;
    const float card_y = layout.status.h + (height - layout.status.h - layout.footer.h - card_h) * 0.5f;
    const Box body = draw_window(app, card_x, card_y, card_w, card_h, "TINYTG \xC2\xB7 SIGN IN", true, px(app, 6.0f));
    fill(app, body.x, body.y, body.w, body.h, C_CANVAS);
    const char *instruction = "Waiting for Telegram authorization";
    const char *placeholder = "No input required at this step";
    if (strcmp(app->auth_state, "authorizationStateWaitPhoneNumber") == 0) {
        instruction = "Enter your phone number with country code";
        placeholder = "+1234567890";
    } else if (strcmp(app->auth_state, "authorizationStateWaitCode") == 0) {
        instruction = "Enter the code Telegram sent you";
        placeholder = "Login code";
    } else if (strcmp(app->auth_state, "authorizationStateWaitPassword") == 0) {
        instruction = "Enter your two-step verification password";
        placeholder = "Password";
    } else if (strcmp(app->auth_state, "authorizationStateWaitOtherDeviceConfirmation") == 0) {
        instruction = "Scan with Telegram > Settings > Devices";
        placeholder = "Waiting for Telegram confirmation";
    }
    const float pad = px(app, 16.0f);
    draw_fitted(app, app->font_bold, instruction, body.x + pad, body.y + pad, body.w - pad * 2.0f, C_TEXT, false);
    if (qr_mode) {
        const int total_modules = app->qr_code->width + 8;
        const float wanted = fminf(body.w - pad * 2.0f, body.h - px(app, 90.0f));
        int module_size = (int)(wanted / (float)total_modules);
        if (module_size < 2) module_size = 2;
        const float qr_size = (float)(total_modules * module_size);
        const float qr_x = body.x + (body.w - qr_size) * 0.5f;
        const float qr_y = body.y + pad + px(app, 30.0f);
        shadowed_panel(app, qr_x - 2.0f, qr_y - 2.0f, qr_size + 4.0f, qr_size + 4.0f, C_WHITE, px(app, 4.0f));
        SDL_SetRenderDrawColor(app->renderer, 0, 0, 0, 255);
        for (int y = 0; y < app->qr_code->width; ++y) {
            for (int x = 0; x < app->qr_code->width; ++x) {
                if ((app->qr_code->data[y * app->qr_code->width + x] & 1U) == 0U) continue;
                const SDL_FRect pixel = {qr_x + (float)((x + 4) * module_size), qr_y + (float)((y + 4) * module_size),
                                         (float)module_size, (float)module_size};
                SDL_RenderFillRect(app->renderer, &pixel);
            }
        }
        draw_pixel(app, "THE CODE REFRESHES AUTOMATICALLY", body.x + pad, qr_y + qr_size + px(app, 14.0f), C_TEXT);
        draw_footer(app, &layout, "ESC QUIT");
        return;
    }
    const float field_y = body.y + pad + px(app, 30.0f);
    const float field_h = px(app, 32.0f);
    boxed(app, body.x + pad, field_y, body.w - pad * 2.0f, field_h, C_SEARCH);
    char password_mask[96];
    const bool password_mode = strcmp(app->auth_state, "authorizationStateWaitPassword") == 0;
    const char *visible_input = app->input;
    if (password_mode && app->input[0] != '\0') {
        const size_t amount = SDL_min(strlen(app->input), sizeof(password_mask) - 1U);
        memset(password_mask, '*', amount);
        password_mask[amount] = '\0';
        visible_input = password_mask;
    }
    draw_fitted(app, app->font, app->input[0] ? visible_input : placeholder, body.x + pad + px(app, 10.0f),
                field_y + (field_h - font_line(app->font)) * 0.5f, body.w - pad * 2.0f - px(app, 20.0f),
                app->input[0] ? C_TEXT : C_SOFT, false);
    add_hit(app, body.x + pad, field_y, body.w - pad * 2.0f, field_h, HIT_AUTH_FIELD, 0, 0U);
    if (app->auth_selected == 0U) focus_outline(app, body.x + pad, field_y, body.w - pad * 2.0f, field_h);
    const float button_y = field_y + field_h + px(app, 14.0f);
    const float continue_w = px(app, 120.0f);
    draw_pixel(app, "\xE2\x8F\x8E CONTINUE", body.x + pad, button_y + px(app, 10.0f), C_TEXT);
    draw_button(app, body.x + body.w - pad - continue_w, button_y, continue_w, px(app, 28.0f), "CONTINUE", C_ACCENT);
    add_hit(app, body.x + body.w - pad - continue_w, button_y, continue_w, px(app, 28.0f), HIT_AUTH_CONTINUE, 0, 0U);
    if (app->auth_selected == 1U) focus_outline(app, body.x + body.w - pad - continue_w, button_y, continue_w, px(app, 28.0f));
    float status_y = button_y + px(app, 44.0f);
    if (strcmp(app->auth_state, "authorizationStateWaitPhoneNumber") == 0) {
        draw_button(app, body.x + pad, status_y, body.w - pad * 2.0f, px(app, 30.0f), "USE QR LOGIN  (Q)", C_PANEL);
        add_hit(app, body.x + pad, status_y, body.w - pad * 2.0f, px(app, 30.0f), HIT_AUTH_QR, 0, 0U);
        if (app->auth_selected == 2U) focus_outline(app, body.x + pad, status_y, body.w - pad * 2.0f, px(app, 30.0f));
        status_y += px(app, 44.0f);
    }
    if (app->status[0] != '\0')
        draw_fitted(app, app->font_small, app->status, body.x + pad, status_y, body.w - pad * 2.0f, C_TEXT, true);
    draw_footer(app, &layout, "\xE2\x8F\x8E CONTINUE   \xE2\x86\x91\xE2\x86\x93 MOVE   Q QR LOGIN   ESC QUIT");
}
