#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <SDL3_ttf/SDL_ttf.h>
#include <qrencode.h>

#include "json.h"
#include "td_client.h"

#include <stdbool.h>
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum {
    MAX_CHATS = 1000,
    MAX_MESSAGES = 400,
    MAX_SEARCH_RESULTS = 50,
    TEXT_CAPACITY = 4096,
    AUTH_FIELD_Y = 144,
    AUTH_FIELD_HEIGHT = 56,
    AUTH_CONTINUE_Y = 218,
    AUTH_CONTINUE_HEIGHT = 42,
    AUTH_QR_Y = 276,
    AUTH_QR_HEIGHT = 46,
    CHAT_LIST_Y = 136,
    CHAT_ROW_HEIGHT = 66,
    CHAT_COMPOSER_HEIGHT = 50,
    CHAT_SEND_WIDTH = 86
};

typedef struct Chat {
    int64_t id;
    int64_t last_read_inbox_message_id;
    int64_t main_order;
    int64_t archive_order;
    char title[192];
    char preview[256];
    char draft[TEXT_CAPACITY];
    int unread_count;
    bool main_pinned;
    bool main_member;
    bool archive_member;
} Chat;

typedef struct Message {
    int64_t id;
    int64_t date;
    char sender[96];
    char text[TEXT_CAPACITY];
    bool outgoing;
    bool photo_message;
    bool media_caption;
    bool send_pending;
    bool send_failed;
    bool retryable;
    bool can_edit;
    bool can_reply;
    bool can_delete;
    bool can_delete_all;
    bool can_pin;
    bool can_forward;
    bool is_pinned;
    bool download_requested;
    int file_id;
    int full_file_id;
    SDL_Texture *photo;
    float photo_width;
    float photo_height;
    float download_progress;
    char media_path[1024];
    char error_text[192];
    int64_t sender_user_id;
    int64_t sender_chat_id;
    int64_t reply_to_id;
    char reply_sender[96];
    char reply_text[256];
    char reaction_emoji[6][16];
    int reaction_total[6];
    bool reaction_chosen[6];
    size_t reaction_count;
} Message;

typedef struct User {
    int64_t id;
    char name[192];
    bool requested;
} User;

typedef struct SearchResult {
    int64_t message_id;
    char sender[96];
    char text[256];
} SearchResult;

typedef struct StoredDraft {
    int64_t chat_id;
    char text[TEXT_CAPACITY];
} StoredDraft;

typedef struct App {
    SDL_Window *window;
    SDL_Renderer *renderer;
    TTF_Font *font;
    TTF_Font *font_small;
    TTF_Font *font_title;
    SDL_Texture *viewer_texture;
    QRcode *qr_code;
    TdClient *td;
    Chat chats[MAX_CHATS];
    User users[1000];
    Message messages[MAX_MESSAGES];
    SearchResult search_results[MAX_SEARCH_RESULTS];
    StoredDraft drafts[MAX_CHATS];
    size_t chat_count;
    size_t user_count;
    size_t search_result_count;
    size_t search_result_offset;
    size_t draft_count;
    size_t message_count;
    size_t message_scroll;
    size_t selected_chat;
    int64_t active_chat_id;
    int64_t oldest_message_id;
    int64_t search_next_from_id;
    int64_t replying_to_id;
    int64_t editing_message_id;
    bool editing_caption;
    int64_t action_message_id;
    int64_t forwarding_message_id;
    int64_t forwarding_from_chat_id;
    size_t menu_selection;
    int search_total_count;
    Uint32 file_event_type;
    Uint64 draft_save_tick;
    char auth_state[96];
    char qr_link[1024];
    char input[TEXT_CAPACITY];
    char search[256];
    char message_query[256];
    char reply_sender[96];
    char reply_text[256];
    char status[512];
    char draft_path[1024];
    float action_menu_x;
    float action_menu_y;
    int file_send_kind;
    int64_t file_send_chat_id;
    char file_send_caption[TEXT_CAPACITY];
    bool authenticated;
    bool running;
    bool ignore_q_text;
    bool qr_requested;
    bool search_focused;
    bool history_loading;
    bool history_exhausted;
    bool chat_list_loading;
    bool chat_list_exhausted;
    bool message_search_open;
    bool message_search_focused;
    bool message_search_loading;
    bool history_jump_pending;
    bool show_archive;
    bool archive_loading;
    bool archive_exhausted;
    bool drafts_dirty;
    bool delete_confirmation;
    bool message_action_open;
    bool chat_action_open;
    bool forwarding;
    bool photo_viewer_open;
} App;

static const SDL_Color C_BG = {10, 15, 23, 255};
static const SDL_Color C_PANEL = {20, 27, 37, 255};
static const SDL_Color C_ROW = {29, 40, 53, 255};
static const SDL_Color C_LINE = {43, 56, 72, 255};
static const SDL_Color C_ACCENT = {77, 171, 255, 255};
static const SDL_Color C_TEXT = {235, 241, 248, 255};
static const SDL_Color C_MUTED = {148, 165, 184, 255};
static const SDL_Color C_BUBBLE = {27, 39, 51, 255};
static const SDL_Color C_OUTGOING = {34, 79, 105, 255};
static const SDL_Color C_SEARCH = {30, 40, 53, 255};
static const SDL_Color C_CANVAS = {12, 18, 26, 255};

static void send_request(App *app, const char *request);
static void request_older_history(App *app);
static void request_more_chats(App *app, bool archive);
static Chat *find_chat(App *app, int64_t id);
static void forward_message_to_chat(App *app, int64_t destination_id);
static size_t message_action_count(const Message *message);
static int message_action_at(const Message *message, size_t row, const char **label);
static void execute_selected_message_action(App *app);
static void confirm_delete_message(App *app);
static void draw_message_search_panel(App *app, float width, float height, float sidebar);

static void copy_text(char *destination, size_t capacity, const char *source)
{
    if (capacity == 0U) return;
    if (source == NULL) source = "";
    snprintf(destination, capacity, "%s", source);
}

static bool json_true(const JsonValue *value)
{
    return value != NULL && value->type == JSON_BOOL && value->text != NULL &&
           strcmp(value->text, "true") == 0;
}

static void sort_chats(App *app)
{
    for (size_t i = 1U; i < app->chat_count; ++i) {
        Chat value = app->chats[i];
        const int64_t value_order = app->show_archive ? value.archive_order : value.main_order;
        size_t j = i;
        while (j > 0U) {
            const Chat *previous = &app->chats[j - 1U];
            const int64_t previous_order = app->show_archive
                ? previous->archive_order : previous->main_order;
            if (previous_order > value_order ||
                (previous_order == value_order && previous->id > value.id)) break;
            app->chats[j] = app->chats[j - 1U];
            --j;
        }
        app->chats[j] = value;
    }
}

static void load_drafts(App *app)
{
    FILE *file = fopen(app->draft_path, "rb");
    if (file == NULL) return;
    char line[TEXT_CAPACITY * 2U + 64U];
    while (app->draft_count < MAX_CHATS && fgets(line, (int)sizeof(line), file) != NULL) {
        char *separator = strchr(line, '\t');
        if (separator == NULL) continue;
        *separator++ = '\0';
        char *end = NULL;
        const long long id = strtoll(line, &end, 10);
        if (end == line || *end != '\0' || id == 0) continue;
        StoredDraft *draft = &app->drafts[app->draft_count];
        draft->chat_id = (int64_t)id;
        size_t out = 0U;
        while (separator[0] != '\0' && separator[1] != '\0' && out + 1U < sizeof(draft->text)) {
            char pair[3] = {separator[0], separator[1], '\0'};
            char *hex_end = NULL;
            const long value = strtol(pair, &hex_end, 16);
            if (hex_end != pair + 2 || value < 0L || value > 255L) break;
            draft->text[out++] = (char)value;
            separator += 2;
        }
        draft->text[out] = '\0';
        if (out > 0U) ++app->draft_count;
    }
    fclose(file);
}

static void save_drafts(App *app)
{
    if (!app->drafts_dirty || app->draft_path[0] == '\0') return;
    FILE *file = fopen(app->draft_path, "wb");
    if (file == NULL) return;
    for (size_t i = 0U; i < app->draft_count; ++i) {
        if (find_chat(app, app->drafts[i].chat_id) != NULL || app->drafts[i].text[0] == '\0') continue;
        fprintf(file, "%lld\t", (long long)app->drafts[i].chat_id);
        for (const unsigned char *p = (const unsigned char *)app->drafts[i].text; *p != 0U; ++p)
            fprintf(file, "%02x", (unsigned)*p);
        fputc('\n', file);
    }
    for (size_t i = 0U; i < app->chat_count; ++i) {
        const Chat *chat = &app->chats[i];
        if (chat->draft[0] == '\0') continue;
        fprintf(file, "%lld\t", (long long)chat->id);
        for (const unsigned char *p = (const unsigned char *)chat->draft; *p != 0U; ++p)
            fprintf(file, "%02x", (unsigned)*p);
        fputc('\n', file);
    }
    if (fclose(file) == 0) app->drafts_dirty = false;
}

static void remember_active_draft(App *app, bool flush)
{
    Chat *chat = find_chat(app, app->active_chat_id);
    if (chat != NULL && strcmp(chat->draft, app->input) != 0) {
        copy_text(chat->draft, sizeof(chat->draft), app->input);
        app->drafts_dirty = true;
    }
    if (flush) save_drafts(app);
}

static void draw_text(App *app, const char *text, float x, float y, SDL_Color color)
{
    if (app->font == NULL || text == NULL || text[0] == '\0') return;
    SDL_Surface *surface = TTF_RenderText_Blended(app->font, text, strlen(text), color);
    if (surface == NULL) return;
    SDL_Texture *texture = SDL_CreateTextureFromSurface(app->renderer, surface);
    if (texture != NULL) {
        const SDL_FRect destination = {x, y, (float)surface->w, (float)surface->h};
        SDL_RenderTexture(app->renderer, texture, NULL, &destination);
        SDL_DestroyTexture(texture);
    }
    SDL_DestroySurface(surface);
}

static void draw_small(App *app, const char *text, float x, float y, SDL_Color color)
{
    if (app->font_small == NULL || text == NULL || text[0] == '\0') return;
    SDL_Surface *surface = TTF_RenderText_Blended(app->font_small, text, strlen(text), color);
    if (surface == NULL) return;
    SDL_Texture *texture = SDL_CreateTextureFromSurface(app->renderer, surface);
    if (texture != NULL) {
        const SDL_FRect destination = {x, y, (float)surface->w, (float)surface->h};
        SDL_RenderTexture(app->renderer, texture, NULL, &destination);
        SDL_DestroyTexture(texture);
    }
    SDL_DestroySurface(surface);
}

static void draw_title(App *app, const char *text, float x, float y, SDL_Color color)
{
    if (app->font_title == NULL || text == NULL || text[0] == '\0') return;
    SDL_Surface *surface = TTF_RenderText_Blended(app->font_title, text, strlen(text), color);
    if (surface == NULL) return;
    SDL_Texture *texture = SDL_CreateTextureFromSurface(app->renderer, surface);
    if (texture != NULL) {
        const SDL_FRect destination = {x, y, (float)surface->w, (float)surface->h};
        SDL_RenderTexture(app->renderer, texture, NULL, &destination);
        SDL_DestroyTexture(texture);
    }
    SDL_DestroySurface(surface);
}

static void draw_wrapped_text(App *app, const char *text, float x, float y,
                              float width, SDL_Color color)
{
    if (app->font == NULL || text == NULL || text[0] == '\0' || width < 16.0f) return;
    SDL_Surface *surface = TTF_RenderText_Blended_Wrapped(app->font, text, strlen(text), color, (int)width);
    if (surface == NULL) return;
    SDL_Texture *texture = SDL_CreateTextureFromSurface(app->renderer, surface);
    if (texture != NULL) {
        const SDL_FRect destination = {x, y, (float)surface->w, (float)surface->h};
        SDL_RenderTexture(app->renderer, texture, NULL, &destination);
        SDL_DestroyTexture(texture);
    }
    SDL_DestroySurface(surface);
}

static void fill(App *app, float x, float y, float width, float height, SDL_Color color)
{
    const SDL_FRect rect = {x, y, width, height};
    SDL_SetRenderDrawColor(app->renderer, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(app->renderer, &rect);
}

static void rounded_fill(App *app, float x, float y, float width, float height,
                         float radius, SDL_Color color)
{
    if (width <= 0.0f || height <= 0.0f) return;
    const float limit = fminf(width, height) * 0.5f;
    if (radius > limit) radius = limit;
    if (radius < 1.0f) {
        fill(app, x, y, width, height, color);
        return;
    }
    const int rows = (int)ceilf(radius);
    for (int row = 0; row < rows; ++row) {
        const float dy = radius - ((float)row + 0.5f);
        const float inset = radius - sqrtf(fmaxf(0.0f, radius * radius - dy * dy));
        fill(app, x + inset, y + (float)row, width - inset * 2.0f, 1.0f, color);
        fill(app, x + inset, y + height - (float)row - 1.0f,
             width - inset * 2.0f, 1.0f, color);
    }
    fill(app, x, y + radius, width, height - radius * 2.0f, color);
}

static void fill_circle(App *app, float center_x, float center_y, float radius, SDL_Color color)
{
    SDL_SetRenderDrawColor(app->renderer, color.r, color.g, color.b, color.a);
    const int rows = (int)ceilf(radius);
    for (int y = -rows; y <= rows; ++y) {
        const float offset = (float)y;
        const float span = sqrtf(fmaxf(0.0f, radius * radius - offset * offset));
        SDL_RenderLine(app->renderer, center_x - span, center_y + offset,
                       center_x + span, center_y + offset);
    }
}

static void draw_button(App *app, float x, float y, float width, float height,
                        const char *label, SDL_Color color)
{
    rounded_fill(app, x, y, width, height, 9.0f, color);
    draw_text(app, label, x + 14.0f, y + (height - 22.0f) * 0.5f, C_TEXT);
}

static Chat *find_chat(App *app, int64_t id)
{
    for (size_t i = 0U; i < app->chat_count; ++i) {
        if (app->chats[i].id == id) return &app->chats[i];
    }
    return NULL;
}

static Chat *upsert_chat(App *app, const JsonValue *object)
{
    const int64_t id = json_integer(json_get(object, "id"), 0);
    if (id == 0) return NULL;
    Chat *chat = find_chat(app, id);
    if (chat == NULL) {
        if (app->chat_count >= MAX_CHATS) return NULL;
        chat = &app->chats[app->chat_count++];
        memset(chat, 0, sizeof(*chat));
        chat->id = id;
    }
    const char *title = json_string(json_get(object, "title"));
    if (title != NULL) copy_text(chat->title, sizeof(chat->title), title);
    chat->unread_count = (int)json_integer(json_get(object, "unread_count"), chat->unread_count);
    chat->last_read_inbox_message_id = json_integer(json_get(object, "last_read_inbox_message_id"),
                                                    chat->last_read_inbox_message_id);
    const JsonValue *positions = json_get(object, "positions");
    for (size_t i = 0U; i < json_count(positions); ++i) {
        const JsonValue *position = json_at(positions, i);
        const char *list_type = json_string(json_get(json_get(position, "list"), "@type"));
        const int64_t order = json_integer(json_get(position, "order"), 0);
        if (list_type != NULL && strcmp(list_type, "chatListMain") == 0) {
            chat->main_order = order;
            chat->main_member = order != 0;
            const JsonValue *pinned = json_get(position, "is_pinned");
            chat->main_pinned = pinned != NULL && pinned->type == JSON_BOOL &&
                pinned->text != NULL && strcmp(pinned->text, "true") == 0;
        } else if (list_type != NULL && strcmp(list_type, "chatListArchive") == 0) {
            chat->archive_order = order;
            chat->archive_member = order != 0;
        }
    }
    for (size_t i = 0U; i < app->draft_count; ++i) {
        if (app->drafts[i].chat_id == id) {
            copy_text(chat->draft, sizeof(chat->draft), app->drafts[i].text);
            break;
        }
    }
    return chat;
}

static bool contains_casefold(const char *text, const char *query)
{
    if (query[0] == '\0') return true;
    const size_t query_length = strlen(query);
    for (const char *start = text; *start != '\0'; ++start) {
        size_t i = 0U;
        while (i < query_length && start[i] != '\0' &&
               tolower((unsigned char)start[i]) == tolower((unsigned char)query[i])) ++i;
        if (i == query_length) return true;
    }
    return false;
}

static bool chat_matches(const App *app, const Chat *chat)
{
    const bool in_list = app->show_archive ? chat->archive_member : chat->main_member;
    return in_list && (contains_casefold(chat->title, app->search) ||
                       contains_casefold(chat->preview, app->search));
}

static size_t filtered_chat_count(const App *app)
{
    size_t count = 0U;
    for (size_t i = 0U; i < app->chat_count; ++i) if (chat_matches(app, &app->chats[i])) ++count;
    return count;
}

static size_t filtered_chat_index(const App *app, size_t filtered_index)
{
    size_t count = 0U;
    for (size_t i = 0U; i < app->chat_count; ++i) {
        if (!chat_matches(app, &app->chats[i])) continue;
        if (count == filtered_index) return i;
        ++count;
    }
    return app->chat_count;
}

static User *find_user(App *app, int64_t id)
{
    for (size_t i = 0U; i < app->user_count; ++i) {
        if (app->users[i].id == id) return &app->users[i];
    }
    return NULL;
}

static User *upsert_user(App *app, const JsonValue *object)
{
    const int64_t id = json_integer(json_get(object, "id"), 0);
    if (id == 0) return NULL;
    User *user = find_user(app, id);
    if (user == NULL) {
        if (app->user_count >= sizeof(app->users) / sizeof(app->users[0])) return NULL;
        user = &app->users[app->user_count++];
        memset(user, 0, sizeof(*user));
        user->id = id;
    }
    const char *first = json_string(json_get(object, "first_name"));
    const char *last = json_string(json_get(object, "last_name"));
    const char *username = json_string(json_get(object, "username"));
    if (first != NULL && first[0] != '\0' && last != NULL && last[0] != '\0')
        snprintf(user->name, sizeof(user->name), "%s %s", first, last);
    else if (first != NULL && first[0] != '\0') copy_text(user->name, sizeof(user->name), first);
    else if (last != NULL && last[0] != '\0') copy_text(user->name, sizeof(user->name), last);
    else if (username != NULL && username[0] != '\0') snprintf(user->name, sizeof(user->name), "@%s", username);
    else snprintf(user->name, sizeof(user->name), "User %lld", (long long)id);
    return user;
}

static void request_user_profile(App *app, int64_t id)
{
    User *user = find_user(app, id);
    if (user != NULL && user->requested) return;
    if (user == NULL) {
        if (app->user_count >= sizeof(app->users) / sizeof(app->users[0])) return;
        user = &app->users[app->user_count++];
        memset(user, 0, sizeof(*user));
        user->id = id;
        snprintf(user->name, sizeof(user->name), "User %lld", (long long)id);
    }
    user->requested = true;
    char request[128];
    snprintf(request, sizeof(request), "{\"@type\":\"getUser\",\"user_id\":%lld}",
             (long long)id);
    send_request(app, request);
}

static void refresh_message_senders(App *app, int64_t user_id, const char *name)
{
    for (size_t i = 0U; i < app->message_count; ++i) {
        if (app->messages[i].sender_user_id == user_id)
            copy_text(app->messages[i].sender, sizeof(app->messages[i].sender), name);
    }
}

static void set_message_reactions(Message *message, const JsonValue *reactions)
{
    message->reaction_count = 0U;
    for (size_t i = 0U; i < json_count(reactions) && message->reaction_count < 6U; ++i) {
        const JsonValue *reaction = json_at(reactions, i);
        const JsonValue *type = json_get(reaction, "type");
        const char *type_name = json_string(json_get(type, "@type"));
        const char *emoji = json_string(json_get(type, "emoji"));
        if (type_name == NULL || strcmp(type_name, "reactionTypeEmoji") != 0 || emoji == NULL) continue;
        const size_t index = message->reaction_count++;
        copy_text(message->reaction_emoji[index], sizeof(message->reaction_emoji[index]), emoji);
        message->reaction_total[index] = (int)json_integer(json_get(reaction, "total_count"), 0);
        const JsonValue *chosen = json_get(reaction, "is_chosen");
        message->reaction_chosen[index] = chosen != NULL && chosen->type == JSON_BOOL &&
            chosen->text != NULL && strcmp(chosen->text, "true") == 0;
    }
}

static Message *find_message(App *app, int64_t chat_id, int64_t message_id)
{
    if (chat_id != app->active_chat_id) return NULL;
    for (size_t i = 0U; i < app->message_count; ++i) {
        if (app->messages[i].id == message_id) return &app->messages[i];
    }
    return NULL;
}

static const char *message_content_text(const JsonValue *content)
{
    const char *type = json_string(json_get(content, "@type"));
    if (type == NULL) return "";
    if (strcmp(type, "messageText") == 0) {
        return json_string(json_get(json_get(content, "text"), "text"));
    }
    if (strcmp(type, "messagePhoto") == 0) return "[photo]";
    if (strcmp(type, "messageVideo") == 0) return "[video]";
    if (strcmp(type, "messageAnimation") == 0) return "[animation]";
    if (strcmp(type, "messageSticker") == 0) return "[sticker]";
    if (strcmp(type, "messageVoiceNote") == 0) return "[voice message]";
    if (strcmp(type, "messageAudio") == 0) return "[audio]";
    if (strcmp(type, "messageDocument") == 0) return "[file]";
    if (strcmp(type, "messageVideoNote") == 0) return "[video note]";
    return "[message]";
}

static const JsonValue *message_media_file(const JsonValue *content)
{
    const char *type = json_string(json_get(content, "@type"));
    if (type != NULL && strcmp(type, "messagePhoto") != 0) {
        const char *field = NULL;
        if (strcmp(type, "messageVideo") == 0) field = "video";
        else if (strcmp(type, "messageAnimation") == 0) field = "animation";
        else if (strcmp(type, "messageSticker") == 0) field = "sticker";
        else if (strcmp(type, "messageDocument") == 0) field = "document";
        else if (strcmp(type, "messageVideoNote") == 0) field = "video_note";
        if (field != NULL) return json_get(json_get(json_get(content, field), "thumbnail"), "file");
        return NULL;
    }
    const JsonValue *sizes = json_get(json_get(content, "photo"), "sizes");
    const JsonValue *best = NULL;
    int64_t best_area = -1;
    for (size_t i = 0U; i < json_count(sizes); ++i) {
        const JsonValue *size = json_at(sizes, i);
        const int64_t width = json_integer(json_get(size, "width"), 0);
        const int64_t height = json_integer(json_get(size, "height"), 0);
        const int64_t area = width * height;
        if (area > best_area) {
            best = json_get(size, "photo");
            best_area = area;
        }
    }
    return json_get(best, "id") != NULL ? best : NULL;
}

static const char *message_caption(const JsonValue *content)
{
    const char *type = json_string(json_get(content, "@type"));
    if (type == NULL) return NULL;
    const char *field = NULL;
    if (strcmp(type, "messagePhoto") == 0) field = "caption";
    else if (strcmp(type, "messageVideo") == 0) field = "video";
    else if (strcmp(type, "messageAnimation") == 0) field = "animation";
    else if (strcmp(type, "messageDocument") == 0) field = "document";
    if (field == NULL) return NULL;
    return json_string(json_get(json_get(json_get(content, field), "caption"), "text"));
}

static void load_message_photo(App *app, Message *message, const char *path)
{
    if (path == NULL || path[0] == '\0') return;
    if (message->photo != NULL) SDL_DestroyTexture(message->photo);
    message->photo = IMG_LoadTexture(app->renderer, path);
    message->photo_width = 0;
    message->photo_height = 0;
    if (message->photo != NULL) {
        (void)SDL_GetTextureSize(message->photo, &message->photo_width, &message->photo_height);
    }
}

static void request_photo(App *app, Message *message, const JsonValue *file)
{
    if (file == NULL) return;
    message->file_id = (int)json_integer(json_get(file, "id"), 0);
    if (message->file_id <= 0) return;
    const JsonValue *local = json_get(file, "local");
    const char *path = json_string(json_get(local, "path"));
    const JsonValue *complete = json_get(local, "is_downloading_completed");
    if (complete != NULL && complete->type == JSON_BOOL &&
        complete->text != NULL && strcmp(complete->text, "true") == 0 && path != NULL) {
        load_message_photo(app, message, path);
    }
}

static void request_message_photo(App *app, Message *message)
{
    if (message->file_id <= 0 || message->photo != NULL || message->download_requested) return;
    char request[160];
    snprintf(request, sizeof(request),
             "{\"@type\":\"downloadFile\",\"file_id\":%d,\"priority\":16,\"offset\":0,\"limit\":0}",
             message->file_id);
    message->download_requested = true;
    send_request(app, request);
}

static void add_message(App *app, const JsonValue *object, bool older)
{
    const int64_t chat_id = json_integer(json_get(object, "chat_id"), 0);
    if (chat_id != app->active_chat_id || chat_id == 0) return;
    const int64_t id = json_integer(json_get(object, "id"), 0);
    for (size_t i = 0U; i < app->message_count; ++i) {
        if (app->messages[i].id == id) return;
    }
    if (app->message_count == MAX_MESSAGES) {
        if (app->messages[0].photo != NULL) SDL_DestroyTexture(app->messages[0].photo);
        memmove(app->messages, app->messages + 1, (MAX_MESSAGES - 1U) * sizeof(app->messages[0]));
        --app->message_count;
    }
    if (older && app->message_count > 0U) {
        memmove(app->messages + 1, app->messages,
                app->message_count * sizeof(app->messages[0]));
        ++app->message_count;
    }
    const size_t position = older ? 0U : app->message_count;
    Message *message = &app->messages[position];
    if (!older) ++app->message_count;
    memset(message, 0, sizeof(*message));
    message->id = id;
    message->date = json_integer(json_get(object, "date"), 0);
    const JsonValue *sending = json_get(object, "sending_state");
    const char *sending_type = json_string(json_get(sending, "@type"));
    message->outgoing = json_get(object, "is_outgoing") != NULL
        ? json_true(json_get(object, "is_outgoing"))
        : sending_type != NULL;
    message->send_failed = sending_type != NULL &&
        strcmp(sending_type, "messageSendingStateFailed") == 0;
    message->send_pending = sending_type != NULL &&
        strcmp(sending_type, "messageSendingStatePending") == 0;
    message->retryable = message->send_failed && json_true(json_get(sending, "can_retry"));
    message->can_edit = json_true(json_get(object, "can_be_edited"));
    message->can_reply = json_true(json_get(object, "can_be_replied"));
    message->can_delete_all = json_true(json_get(object, "can_be_deleted_for_all_users"));
    message->can_delete = message->can_delete_all ||
        json_true(json_get(object, "can_be_deleted_only_for_self"));
    message->can_pin = json_true(json_get(object, "can_be_pinned"));
    message->can_forward = json_true(json_get(object, "can_be_forwarded"));
    const JsonValue *pinned = json_get(object, "is_pinned");
    message->is_pinned = json_true(pinned);
    const char *text = message_content_text(json_get(object, "content"));
    copy_text(message->text, sizeof(message->text), text);
    const JsonValue *content = json_get(object, "content");
    const char *content_type = json_string(json_get(content, "@type"));
    if (content_type != NULL) {
        message->photo_message = strcmp(content_type, "messagePhoto") == 0;
        const char *caption = message_caption(content);
        if (caption != NULL) {
            copy_text(message->text, sizeof(message->text), caption);
            message->media_caption = strcmp(content_type, "messageText") != 0;
        }
        else if (strcmp(content_type, "messagePhoto") == 0) message->text[0] = '\0';
        request_photo(app, message, message_media_file(content));
        const JsonValue *full_file = NULL;
        if (strcmp(content_type, "messagePhoto") == 0)
            full_file = message_media_file(content);
        else if (strcmp(content_type, "messageVideo") == 0)
            full_file = json_get(json_get(content, "video"), "video");
        else if (strcmp(content_type, "messageAnimation") == 0)
            full_file = json_get(json_get(content, "animation"), "animation");
        else if (strcmp(content_type, "messageDocument") == 0)
            full_file = json_get(json_get(content, "document"), "document");
        else if (strcmp(content_type, "messageAudio") == 0)
            full_file = json_get(json_get(content, "audio"), "audio");
        else if (strcmp(content_type, "messageVoiceNote") == 0)
            full_file = json_get(json_get(content, "voice_note"), "voice");
        message->full_file_id = (int)json_integer(json_get(full_file, "id"), message->file_id);
    }
    const JsonValue *interaction = json_get(object, "interaction_info");
    set_message_reactions(message,
        json_get(json_get(interaction, "reactions"), "reactions"));
    const JsonValue *reply_to = json_get(object, "reply_to");
    const char *reply_type = json_string(json_get(reply_to, "@type"));
    if (reply_type != NULL && strcmp(reply_type, "messageReplyToMessage") == 0) {
        message->reply_to_id = json_integer(json_get(reply_to, "message_id"), 0);
        Message *replied = find_message(app, app->active_chat_id, message->reply_to_id);
        if (replied != NULL) {
            copy_text(message->reply_sender, sizeof(message->reply_sender), replied->sender);
            copy_text(message->reply_text, sizeof(message->reply_text), replied->text);
        } else {
            copy_text(message->reply_sender, sizeof(message->reply_sender), "Reply");
            const char *reply_text = message_content_text(json_get(reply_to, "content"));
            copy_text(message->reply_text, sizeof(message->reply_text), reply_text);
        }
    } else {
        message->reply_to_id = json_integer(json_get(object, "reply_to_message_id"), 0);
        if (message->reply_to_id != 0) {
            copy_text(message->reply_sender, sizeof(message->reply_sender), "Reply");
            copy_text(message->reply_text, sizeof(message->reply_text), "Message reply");
        }
    }
    const JsonValue *sender = json_get(object, "sender_id");
    const char *sender_type = json_string(json_get(sender, "@type"));
    if (sender_type != NULL && strcmp(sender_type, "messageSenderUser") == 0) {
        const int64_t user_id = json_integer(json_get(sender, "user_id"), 0);
        message->sender_user_id = user_id;
        User *user = find_user(app, user_id);
        if (user != NULL) copy_text(message->sender, sizeof(message->sender), user->name);
        else snprintf(message->sender, sizeof(message->sender), "User %lld", (long long)user_id);
        request_user_profile(app, user_id);
    } else if (sender_type != NULL && strcmp(sender_type, "messageSenderChat") == 0) {
        const int64_t sender_id = json_integer(json_get(sender, "chat_id"), 0);
        message->sender_chat_id = sender_id;
        Chat *sender_chat = find_chat(app, sender_id);
        if (sender_chat != NULL && sender_chat->title[0] != '\0')
            copy_text(message->sender, sizeof(message->sender), sender_chat->title);
        else snprintf(message->sender, sizeof(message->sender), "Chat %lld", (long long)sender_id);
    } else {
        copy_text(message->sender, sizeof(message->sender), "Telegram");
    }
    if (json_get(object, "is_outgoing") != NULL) {
        const JsonValue *outgoing = json_get(object, "is_outgoing");
        message->outgoing = outgoing->type == JSON_BOOL && outgoing->text != NULL &&
                            strcmp(outgoing->text, "true") == 0;
    }
    if (app->oldest_message_id == 0 || id < app->oldest_message_id) app->oldest_message_id = id;
}

static void send_request(App *app, const char *request)
{
    if (!td_client_send(app->td, request)) {
        copy_text(app->status, sizeof(app->status), "Could not queue the Telegram request.");
    }
}

static void mark_message_viewed(App *app, int64_t chat_id, int64_t message_id)
{
    char request[192];
    snprintf(request, sizeof(request),
             "{\"@type\":\"viewMessages\",\"chat_id\":%lld,\"message_ids\":[%lld],\"source\":null,\"force_read\":false}",
             (long long)chat_id, (long long)message_id);
    send_request(app, request);
}

static void request_more_chats(App *app, bool archive)
{
    if (archive) {
        if (app->archive_loading || app->archive_exhausted || app->chat_count >= MAX_CHATS) return;
        app->archive_loading = true;
    } else {
        if (app->chat_list_loading || app->chat_list_exhausted || app->chat_count >= MAX_CHATS) return;
        app->chat_list_loading = true;
    }
    char request[192];
    snprintf(request, sizeof(request),
        "{\"@type\":\"loadChats\",\"chat_list\":{\"@type\":\"chatList%s\"},\"limit\":100,\"@extra\":\"%s\"}",
        archive ? "Archive" : "Main", archive ? "chat_list_archive_load" : "chat_list_load");
    send_request(app, request);
}

static void request_chat_list(App *app, bool archive)
{
    char request[160];
    snprintf(request, sizeof(request),
        "{\"@type\":\"getChats\",\"chat_list\":{\"@type\":\"chatList%s\"},\"limit\":100,\"@extra\":\"%s\"}",
        archive ? "Archive" : "Main", archive ? "chat_list_archive" : "chat_list_main");
    send_request(app, request);
}

static void toggle_active_chat_pin(App *app)
{
    Chat *chat = find_chat(app, app->active_chat_id);
    if (chat == NULL || app->show_archive) return;
    char request[192];
    snprintf(request, sizeof(request),
        "{\"@type\":\"toggleChatIsPinned\",\"chat_list\":{\"@type\":\"chatListMain\"},\"chat_id\":%lld,\"is_pinned\":%s}",
        (long long)chat->id, chat->main_pinned ? "false" : "true");
    send_request(app, request);
}

static void move_active_chat_archive(App *app)
{
    if (app->active_chat_id == 0) return;
    remember_active_draft(app, true);
    const bool archived = app->show_archive;
    char request[192];
    snprintf(request, sizeof(request),
        "{\"@type\":\"addChatToList\",\"chat_id\":%lld,\"chat_list\":{\"@type\":\"chatList%s\"}}",
        (long long)app->active_chat_id, archived ? "Main" : "Archive");
    send_request(app, request);
    char close_request[128];
    snprintf(close_request, sizeof(close_request), "{\"@type\":\"closeChat\",\"chat_id\":%lld}",
             (long long)app->active_chat_id);
    send_request(app, close_request);
    copy_text(app->status, sizeof(app->status), archived ? "Chat moved to Main." : "Chat archived.");
    app->active_chat_id = 0;
}

static void request_qr_login(App *app)
{
    if (app->qr_requested) return;
    app->qr_requested = true;
    send_request(app, "{\"@type\":\"requestQrCodeAuthentication\",\"other_user_ids\":[]}");
    app->input[0] = '\0';
    copy_text(app->status, sizeof(app->status), "Requesting Telegram QR code...");
}

static void request_chat_history(App *app, int64_t chat_id)
{
    char request[256];
    snprintf(request, sizeof(request),
             "{\"@type\":\"getChatHistory\",\"chat_id\":%lld,"
             "\"from_message_id\":0,\"offset\":0,\"limit\":40,\"only_local\":false}",
             (long long)chat_id);
    send_request(app, request);
}

static void request_older_history(App *app)
{
    if (app->active_chat_id == 0 || app->oldest_message_id == 0 ||
        app->history_loading || app->history_exhausted) return;
    char request[256];
    snprintf(request, sizeof(request),
             "{\"@type\":\"getChatHistory\",\"chat_id\":%lld,\"from_message_id\":%lld,\"offset\":0,\"limit\":40,\"only_local\":false}",
             (long long)app->active_chat_id, (long long)app->oldest_message_id);
    app->history_loading = true;
    send_request(app, request);
}

static char *quote_json_text(const char *text)
{
    const size_t length = strlen(text);
    char *quoted = malloc(length * 6U + 3U);
    if (quoted == NULL) return NULL;
    size_t out = 0U;
    quoted[out++] = '"';
    for (size_t i = 0U; i < length; ++i) {
        const unsigned char c = (unsigned char)text[i];
        if (c == '"' || c == '\\') {
            quoted[out++] = '\\';
            quoted[out++] = (char)c;
        } else if (c == '\n') {
            quoted[out++] = '\\';
            quoted[out++] = 'n';
        } else if (c == '\r') {
            quoted[out++] = '\\';
            quoted[out++] = 'r';
        } else if (c == '\t') {
            quoted[out++] = '\\';
            quoted[out++] = 't';
        } else if (c < 0x20U) {
            const int written = snprintf(quoted + out, 7U, "\\u%04x", (unsigned)c);
            if (written < 0) { free(quoted); return NULL; }
            out += (size_t)written;
        } else quoted[out++] = (char)c;
    }
    quoted[out++] = '"';
    quoted[out] = '\0';
    return quoted;
}

static void SDLCALL file_dialog_callback(void *userdata, const char * const *filelist, int filter)
{
    (void)filter;
    App *app = userdata;
    if (filelist == NULL || filelist[0] == NULL) return;
    SDL_Event event;
    SDL_zero(event);
    event.type = app->file_event_type;
    event.user.data1 = SDL_strdup(filelist[0]);
    event.user.data2 = (void *)(intptr_t)app->file_send_kind;
    if (event.user.data1 == NULL || !SDL_PushEvent(&event)) SDL_free(event.user.data1);
}

static void open_file_dialog(App *app, int kind)
{
    if (app->file_event_type == UINT32_MAX || app->active_chat_id == 0) return;
    static const SDL_DialogFileFilter filters[] = {
        {"Photos", "png;jpg;jpeg;webp;bmp;gif"},
        {"All files", "*"}
    };
    app->file_send_kind = kind;
    app->file_send_chat_id = app->active_chat_id;
    copy_text(app->file_send_caption, sizeof(app->file_send_caption), app->input);
    SDL_ShowOpenFileDialog(file_dialog_callback, app, app->window, filters,
                           (int)(sizeof(filters) / sizeof(filters[0])), NULL, false);
}

static void send_media_file(App *app, const char *path, int kind, int64_t chat_id,
                            const char *caption_text)
{
    if (chat_id == 0 || path == NULL || path[0] == '\0') return;
    char *file = quote_json_text(path);
    char *caption = quote_json_text(caption_text != NULL ? caption_text : "");
    if (file == NULL || caption == NULL) {
        free(file);
        free(caption);
        return;
    }
    const size_t capacity = strlen(file) + strlen(caption) + 512U;
    char *request = malloc(capacity);
    if (request == NULL) {
        free(file);
        free(caption);
        return;
    }
    if (kind == 1) {
        snprintf(request, capacity,
            "{\"@type\":\"sendMessage\",\"chat_id\":%lld,\"input_message_content\":{"
            "\"@type\":\"inputMessagePhoto\",\"photo\":{\"@type\":\"inputFileLocal\",\"path\":%s},"
            "\"caption\":{\"@type\":\"formattedText\",\"text\":%s,\"entities\":[]},"
            "\"show_caption_above_media\":false,\"self_destruct_type\":null,\"has_spoiler\":false}}}",
            (long long)chat_id, file, caption);
    } else {
        snprintf(request, capacity,
            "{\"@type\":\"sendMessage\",\"chat_id\":%lld,\"input_message_content\":{"
            "\"@type\":\"inputMessageDocument\",\"document\":{\"@type\":\"inputFileLocal\",\"path\":%s},"
            "\"caption\":{\"@type\":\"formattedText\",\"text\":%s,\"entities\":[]}}}",
            (long long)chat_id, file, caption);
    }
    send_request(app, request);
    if (app->active_chat_id == chat_id) {
        app->input[0] = '\0';
        remember_active_draft(app, true);
    }
    free(request);
    free(file);
    free(caption);
}

static void open_media_path(const char *path)
{
    if (path == NULL || path[0] != '/') return;
    const size_t capacity = strlen(path) * 3U + 8U;
    char *uri = malloc(capacity);
    if (uri == NULL) return;
    size_t out = 0U;
    memcpy(uri, "file://", 7U);
    out = 7U;
    static const char hex[] = "0123456789ABCDEF";
    for (const unsigned char *p = (const unsigned char *)path; *p != 0U; ++p) {
        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
            (*p >= '0' && *p <= '9') || *p == '/' || *p == '-' || *p == '_' || *p == '.') {
            uri[out++] = (char)*p;
        } else {
            uri[out++] = '%';
            uri[out++] = hex[*p >> 4U];
            uri[out++] = hex[*p & 15U];
        }
    }
    uri[out] = '\0';
    (void)SDL_OpenURL(uri);
    free(uri);
}

static void request_message_search(App *app, bool append)
{
    if (app->active_chat_id == 0 || app->message_query[0] == '\0' || app->message_search_loading) return;
    char *query = quote_json_text(app->message_query);
    if (query == NULL) return;
    if (!append) {
        app->search_result_count = 0U;
        app->search_result_offset = 0U;
        app->search_total_count = -1;
        app->search_next_from_id = 0;
    } else if (app->search_next_from_id == 0) {
        free(query);
        return;
    } else app->search_result_offset = app->search_result_count;
    char request[1024];
    snprintf(request, sizeof(request),
             "{\"@type\":\"searchChatMessages\",\"chat_id\":%lld,\"query\":%s,\"from_message_id\":%lld,\"offset\":0,\"limit\":40,\"filter\":null}",
             (long long)app->active_chat_id, query,
             (long long)(append ? app->search_next_from_id : 0));
    free(query);
    app->message_search_loading = true;
    send_request(app, request);
}

static void jump_to_search_result(App *app, int64_t message_id)
{
    if (app->active_chat_id == 0) return;
    for (size_t i = 0U; i < app->message_count; ++i) {
        if (app->messages[i].photo != NULL) SDL_DestroyTexture(app->messages[i].photo);
    }
    app->message_count = 0U;
    app->message_scroll = 10U;
    app->oldest_message_id = 0;
    app->history_loading = false;
    app->history_exhausted = false;
    app->history_jump_pending = true;
    app->message_search_open = false;
    app->message_search_focused = false;
    app->message_query[0] = '\0';
    app->search_result_count = 0U;
    app->search_result_offset = 0U;
    char request[256];
    snprintf(request, sizeof(request),
             "{\"@type\":\"getChatHistory\",\"chat_id\":%lld,\"from_message_id\":%lld,\"offset\":-10,\"limit\":40,\"only_local\":false}",
             (long long)app->active_chat_id, (long long)message_id);
    send_request(app, request);
}

static void handle_chat_object(App *app, const JsonValue *object)
{
    Chat *chat = upsert_chat(app, object);
    if (chat == NULL) return;
    for (size_t i = 0U; i < app->message_count; ++i) {
        if (app->messages[i].sender_chat_id == chat->id)
            copy_text(app->messages[i].sender, sizeof(app->messages[i].sender), chat->title);
    }
    const JsonValue *last = json_get(object, "last_message");
    if (last != NULL) {
        const char *text = message_content_text(json_get(last, "content"));
        copy_text(chat->preview, sizeof(chat->preview), text);
    }
    sort_chats(app);
}

static void apply_chat_position(App *app, int64_t chat_id, const JsonValue *position)
{
    Chat *chat = find_chat(app, chat_id);
    if (chat == NULL) return;
    const char *list_type = json_string(json_get(json_get(position, "list"), "@type"));
    const int64_t order = json_integer(json_get(position, "order"), 0);
    if (list_type != NULL && strcmp(list_type, "chatListMain") == 0) {
        chat->main_order = order;
        chat->main_member = order != 0;
        chat->main_pinned = json_true(json_get(position, "is_pinned"));
    } else if (list_type != NULL && strcmp(list_type, "chatListArchive") == 0) {
        chat->archive_order = order;
        chat->archive_member = order != 0;
    }
    sort_chats(app);
}

static void remove_message(App *app, int64_t chat_id, int64_t message_id)
{
    if (chat_id != app->active_chat_id) return;
    for (size_t i = 0U; i < app->message_count; ++i) {
        if (app->messages[i].id != message_id) continue;
        if (app->messages[i].photo != NULL) SDL_DestroyTexture(app->messages[i].photo);
        memmove(&app->messages[i], &app->messages[i + 1U],
                (app->message_count - i - 1U) * sizeof(app->messages[0]));
        --app->message_count;
        if (app->message_scroll > app->message_count) app->message_scroll = app->message_count;
        return;
    }
}

static void reconcile_send_update(App *app, const JsonValue *object,
                                  int64_t old_message_id, bool failed,
                                  const JsonValue *error)
{
    const int64_t chat_id = json_integer(json_get(object, "chat_id"), 0);
    const int64_t new_message_id = json_integer(json_get(object, "id"), 0);
    if (chat_id != app->active_chat_id || new_message_id == 0) return;
    Message *message = find_message(app, chat_id, old_message_id);
    if (message == NULL) message = find_message(app, chat_id, new_message_id);
    if (message == NULL) {
        add_message(app, object, false);
        message = find_message(app, chat_id, new_message_id);
    }
    if (message == NULL) return;
    message->id = new_message_id;
    message->date = json_integer(json_get(object, "date"), message->date);
    message->outgoing = true;
    const JsonValue *sending = json_get(object, "sending_state");
    message->send_failed = failed;
    message->send_pending = !failed &&
        strcmp(json_string(json_get(sending, "@type")) != NULL
            ? json_string(json_get(sending, "@type")) : "", "messageSendingStatePending") == 0;
    message->retryable = failed && json_true(json_get(sending, "can_retry"));
    if (error != NULL) {
        const char *error_text = json_string(json_get(error, "message"));
        copy_text(message->error_text, sizeof(message->error_text), error_text);
    } else message->error_text[0] = '\0';
}

static void handle_update(App *app, const JsonValue *root)
{
    const char *type = json_string(json_get(root, "@type"));
    if (type == NULL) return;
    if (strcmp(type, "tinyError") == 0) {
        copy_text(app->status, sizeof(app->status), json_string(json_get(root, "message")));
        return;
    }
    if (strcmp(type, "error") == 0) {
        const char *message = json_string(json_get(root, "message"));
        const char *extra = json_string(json_get(root, "@extra"));
        if (extra != NULL && strcmp(extra, "chat_list_load") == 0) {
            app->chat_list_loading = false;
            if (json_integer(json_get(root, "code"), 0) == 404) app->chat_list_exhausted = true;
        } else if (extra != NULL && strcmp(extra, "chat_list_archive_load") == 0) {
            app->archive_loading = false;
            if (json_integer(json_get(root, "code"), 0) == 404) app->archive_exhausted = true;
        }
        if (app->message_search_loading) app->message_search_loading = false;
        copy_text(app->status, sizeof(app->status), message != NULL ? message : "Telegram request failed.");
        return;
    }
    if (strcmp(type, "ok") == 0) {
        const char *extra = json_string(json_get(root, "@extra"));
        if (extra != NULL && strcmp(extra, "chat_list_load") == 0) app->chat_list_loading = false;
        if (extra != NULL && strcmp(extra, "chat_list_archive_load") == 0) app->archive_loading = false;
        return;
    }
    if (strcmp(type, "updateAuthorizationState") == 0) {
        const JsonValue *authorization = json_get(root, "authorization_state");
        const char *state = json_string(json_get(authorization, "@type"));
        if (state != NULL) {
            copy_text(app->auth_state, sizeof(app->auth_state), state);
            if (strcmp(state, "authorizationStateWaitOtherDeviceConfirmation") == 0) {
                app->input[0] = '\0';
                const char *link = json_string(json_get(authorization, "link"));
                if (link != NULL && strcmp(link, app->qr_link) != 0) {
                    copy_text(app->qr_link, sizeof(app->qr_link), link);
                    if (app->qr_code != NULL) QRcode_free(app->qr_code);
                    app->qr_code = QRcode_encodeString8bit(link, 0, QR_ECLEVEL_M);
                    if (app->qr_code == NULL) {
                        copy_text(app->status, sizeof(app->status), "Could not generate the Telegram QR code.");
                        app->qr_link[0] = '\0';
                    } else {
                        app->status[0] = '\0';
                    }
                }
            } else if (app->qr_code != NULL) {
                QRcode_free(app->qr_code);
                app->qr_code = NULL;
                app->qr_link[0] = '\0';
            }
            if (strcmp(state, "authorizationStateReady") == 0) {
                app->authenticated = true;
                if (app->qr_code != NULL) {
                    QRcode_free(app->qr_code);
                    app->qr_code = NULL;
                }
                app->qr_link[0] = '\0';
                copy_text(app->status, sizeof(app->status), "Connected to Telegram.");
                request_chat_list(app, false);
                request_chat_list(app, true);
            } else if (strcmp(state, "authorizationStateWaitPhoneNumber") == 0) {
                const char *qr_login = getenv("TINYTG_QR_LOGIN");
                if (!app->qr_requested && qr_login != NULL && strcmp(qr_login, "0") != 0) {
                    request_qr_login(app);
                }
            }
        }
    } else if (strcmp(type, "updateNewChat") == 0) {
        handle_chat_object(app, json_get(root, "chat"));
    } else if (strcmp(type, "updateChatTitle") == 0) {
        const int64_t id = json_integer(json_get(root, "chat_id"), 0);
        Chat *chat = find_chat(app, id);
        const char *title = json_string(json_get(root, "title"));
        if (chat != NULL && title != NULL) {
            copy_text(chat->title, sizeof(chat->title), title);
            for (size_t i = 0U; i < app->message_count; ++i) {
                if (app->messages[i].sender_chat_id == id)
                    copy_text(app->messages[i].sender, sizeof(app->messages[i].sender), title);
            }
        }
    } else if (strcmp(type, "updateChatPosition") == 0) {
        apply_chat_position(app, json_integer(json_get(root, "chat_id"), 0),
                            json_get(root, "position"));
    } else if (strcmp(type, "updateChatLastMessage") == 0) {
        const int64_t id = json_integer(json_get(root, "chat_id"), 0);
        Chat *chat = find_chat(app, id);
        const char *text = message_content_text(json_get(json_get(root, "last_message"), "content"));
        if (chat != NULL) copy_text(chat->preview, sizeof(chat->preview), text);
    } else if (strcmp(type, "updateChatUnreadCount") == 0 ||
               strcmp(type, "updateChatReadInbox") == 0) {
        const int64_t id = json_integer(json_get(root, "chat_id"), 0);
        Chat *chat = find_chat(app, id);
        if (chat != NULL) {
            chat->unread_count = (int)json_integer(json_get(root, "unread_count"), 0);
            if (strcmp(type, "updateChatReadInbox") == 0)
                chat->last_read_inbox_message_id = json_integer(json_get(root, "last_read_inbox_message_id"),
                                                                chat->last_read_inbox_message_id);
        }
    } else if (strcmp(type, "updateNewMessage") == 0) {
        const JsonValue *message = json_get(root, "message");
        add_message(app, message, false);
        const int64_t chat_id = json_integer(json_get(message, "chat_id"), 0);
        Chat *chat = find_chat(app, chat_id);
        if (chat != NULL) copy_text(chat->preview, sizeof(chat->preview), message_content_text(json_get(message, "content")));
        const JsonValue *outgoing = json_get(message, "is_outgoing");
        if (chat_id == app->active_chat_id && app->message_scroll == 0U &&
            outgoing != NULL && outgoing->type == JSON_BOOL &&
            outgoing->text != NULL && strcmp(outgoing->text, "true") != 0)
            mark_message_viewed(app, chat_id, json_integer(json_get(message, "id"), 0));
    } else if (strcmp(type, "updateMessageSendSucceeded") == 0) {
        reconcile_send_update(app, json_get(root, "message"),
            json_integer(json_get(root, "old_message_id"), 0), false, NULL);
    } else if (strcmp(type, "updateMessageSendFailed") == 0) {
        reconcile_send_update(app, json_get(root, "message"),
            json_integer(json_get(root, "old_message_id"), 0), true, json_get(root, "error"));
    } else if (strcmp(type, "updateMessageContent") == 0) {
        const int64_t chat_id = json_integer(json_get(root, "chat_id"), 0);
        Message *message = find_message(app, chat_id, json_integer(json_get(root, "message_id"), 0));
        const JsonValue *content = json_get(root, "new_content");
        if (message != NULL) {
            copy_text(message->text, sizeof(message->text), message_content_text(content));
            const char *caption = message_caption(content);
            message->media_caption = caption != NULL;
            if (caption != NULL) copy_text(message->text, sizeof(message->text), caption);
            else if (strcmp(json_string(json_get(content, "@type")) != NULL
                         ? json_string(json_get(content, "@type")) : "", "messagePhoto") == 0)
                message->text[0] = '\0';
        }
    } else if (strcmp(type, "updateDeleteMessages") == 0) {
        const int64_t chat_id = json_integer(json_get(root, "chat_id"), 0);
        const JsonValue *ids = json_get(root, "message_ids");
        for (size_t i = 0U; i < json_count(ids); ++i)
            remove_message(app, chat_id, json_integer(json_at(ids, i), 0));
    } else if (strcmp(type, "updateMessageIsPinned") == 0) {
        const int64_t chat_id = json_integer(json_get(root, "chat_id"), 0);
        Message *message = find_message(app, chat_id, json_integer(json_get(root, "message_id"), 0));
        if (message != NULL) message->is_pinned = json_true(json_get(root, "is_pinned"));
    } else if (strcmp(type, "chats") == 0) {
        const char *extra = json_string(json_get(root, "@extra"));
        const bool archive = extra != NULL && strcmp(extra, "chat_list_archive") == 0;
        if (archive) app->archive_loading = false;
        else app->chat_list_loading = false;
        const JsonValue *ids = json_get(root, "chat_ids");
        int64_t rank = 0;
        for (size_t i = 0U; i < json_count(ids); ++i) {
            const int64_t id = json_integer(json_at(ids, i), 0);
            Chat *chat = find_chat(app, id);
            if (chat == NULL && id != 0 && app->chat_count < MAX_CHATS) {
                chat = &app->chats[app->chat_count++];
                memset(chat, 0, sizeof(*chat));
                chat->id = id;
            }
            if (chat != NULL) {
                const int64_t current = archive ? chat->archive_order : chat->main_order;
                if (current != 0 && (rank == 0 || current < rank)) rank = current;
            }
        }
        rank = rank == 0 ? 1 : rank - 1;
        for (size_t i = 0U; i < json_count(ids); ++i) {
            const int64_t id = json_integer(json_at(ids, i), 0);
            Chat *chat = find_chat(app, id);
            if (chat == NULL && id != 0 && app->chat_count < MAX_CHATS) {
                chat = &app->chats[app->chat_count++];
                memset(chat, 0, sizeof(*chat));
                chat->id = id;
            }
            if (chat != NULL) {
                if (archive) {
                    chat->archive_member = true;
                    if (chat->archive_order == 0) chat->archive_order = rank - (int64_t)i;
                } else {
                    chat->main_member = true;
                    if (chat->main_order == 0) chat->main_order = rank - (int64_t)i;
                }
            }
            char request[128];
            snprintf(request, sizeof(request), "{\"@type\":\"getChat\",\"chat_id\":%lld}", (long long)id);
            send_request(app, request);
        }
        request_more_chats(app, archive);
    } else if (strcmp(type, "chat") == 0) {
        handle_chat_object(app, root);
    } else if (strcmp(type, "user") == 0) {
        User *user = upsert_user(app, root);
        if (user != NULL) refresh_message_senders(app, user->id, user->name);
    } else if (strcmp(type, "updateUser") == 0) {
        const JsonValue *user_object = json_get(root, "user");
        User *user = upsert_user(app, user_object);
        if (user != NULL) refresh_message_senders(app, user->id, user->name);
    } else if (strcmp(type, "messages") == 0) {
        const JsonValue *messages = json_get(root, "messages");
        const size_t amount = json_count(messages);
        const bool older = app->history_loading;
        const bool jumped = app->history_jump_pending;
        app->history_loading = false;
        app->history_jump_pending = false;
        if (amount < 40U) app->history_exhausted = true;
        for (size_t i = amount; i > 0U; --i) add_message(app, json_at(messages, i - 1U), older);
        if (older) app->message_scroll += amount;
        else if (jumped) app->message_scroll = 10U;
        else {
            app->message_scroll = 0U;
            Chat *active_chat = find_chat(app, app->active_chat_id);
            if (amount > 0U && (active_chat == NULL || active_chat->unread_count == 0)) {
                const JsonValue *latest = json_at(messages, 0U);
                mark_message_viewed(app, app->active_chat_id,
                                    json_integer(json_get(latest, "id"), 0));
            }
        }
    } else if (strcmp(type, "foundChatMessages") == 0) {
        const JsonValue *results = json_get(root, "messages");
        app->search_total_count = (int)json_integer(json_get(root, "total_count"), -1);
        for (size_t i = 0U; i < json_count(results) &&
             app->search_result_count < MAX_SEARCH_RESULTS; ++i) {
            const JsonValue *message = json_at(results, i);
            SearchResult *result = &app->search_results[app->search_result_count++];
            result->message_id = json_integer(json_get(message, "id"), 0);
            const JsonValue *sender = json_get(message, "sender_id");
            const char *sender_type = json_string(json_get(sender, "@type"));
            if (sender_type != NULL && strcmp(sender_type, "messageSenderUser") == 0) {
                const int64_t user_id = json_integer(json_get(sender, "user_id"), 0);
                User *user = find_user(app, user_id);
                if (user != NULL) copy_text(result->sender, sizeof(result->sender), user->name);
                else snprintf(result->sender, sizeof(result->sender), "User %lld", (long long)user_id);
                request_user_profile(app, user_id);
            } else copy_text(result->sender, sizeof(result->sender), "Telegram");
            copy_text(result->text, sizeof(result->text),
                      message_content_text(json_get(message, "content")));
        }
        app->search_next_from_id = json_integer(json_get(root, "next_from_message_id"), 0);
        app->message_search_loading = false;
    } else if (strcmp(type, "updateFile") == 0) {
        const JsonValue *file = json_get(root, "file");
        const int file_id = (int)json_integer(json_get(file, "id"), 0);
        const JsonValue *local = json_get(file, "local");
        const JsonValue *complete = json_get(local, "is_downloading_completed");
        const char *path = json_string(json_get(local, "path"));
        const int64_t total = json_integer(json_get(file, "size"), 0);
        const int64_t current = json_integer(json_get(local, "downloaded_prefix_size"), 0);
        for (size_t i = 0U; i < app->message_count; ++i) {
            Message *message = &app->messages[i];
            if (message->full_file_id != file_id && message->file_id != file_id) continue;
            if (total > 0) message->download_progress = fminf(1.0f, (float)current / (float)total);
            if (file_id == message->full_file_id && path != NULL)
                copy_text(message->media_path, sizeof(message->media_path), path);
            if (file_id == message->file_id && complete != NULL && json_true(complete) && path != NULL)
                load_message_photo(app, message, path);
        }
        if (complete != NULL && complete->type == JSON_BOOL && complete->text != NULL &&
            strcmp(complete->text, "true") == 0 && path != NULL) {
            for (size_t i = 0U; i < app->message_count; ++i) {
                if (app->messages[i].file_id == file_id) load_message_photo(app, &app->messages[i], path);
            }
        }
    } else if (strcmp(type, "updateMessageInteractionInfo") == 0) {
        const int64_t chat_id = json_integer(json_get(root, "chat_id"), 0);
        const int64_t message_id = json_integer(json_get(root, "message_id"), 0);
        Message *message = find_message(app, chat_id, message_id);
        const JsonValue *interaction = json_get(root, "interaction_info");
        if (message != NULL)
            set_message_reactions(message,
                json_get(json_get(interaction, "reactions"), "reactions"));
    } else if (strcmp(type, "updateMessageReactions") == 0) {
        const int64_t chat_id = json_integer(json_get(root, "chat_id"), 0);
        const int64_t message_id = json_integer(json_get(root, "message_id"), 0);
        Message *message = find_message(app, chat_id, message_id);
        if (message != NULL) set_message_reactions(message, json_get(root, "reactions"));
    }
}

static void process_td_events(App *app)
{
    char *event = NULL;
    while ((event = td_client_pop_event(app->td)) != NULL) {
        JsonValue *root = json_parse(event);
        if (root != NULL) {
            handle_update(app, root);
            json_destroy(root);
        }
        free(event);
    }
}

static void send_auth_input(App *app)
{
    char *escaped = malloc(strlen(app->input) * 6U + 3U);
    if (escaped == NULL) return;
    size_t out = 0U;
    escaped[out++] = '"';
    for (size_t i = 0U; app->input[i] != '\0'; ++i) {
        const char c = app->input[i];
        if (c == '"' || c == '\\') escaped[out++] = '\\';
        escaped[out++] = c;
    }
    escaped[out++] = '"';
    escaped[out] = '\0';
    char request[TEXT_CAPACITY + 160];
    if (strcmp(app->auth_state, "authorizationStateWaitPhoneNumber") == 0) {
        snprintf(request, sizeof(request), "{\"@type\":\"setAuthenticationPhoneNumber\",\"phone_number\":%s}", escaped);
    } else if (strcmp(app->auth_state, "authorizationStateWaitCode") == 0) {
        snprintf(request, sizeof(request), "{\"@type\":\"checkAuthenticationCode\",\"code\":%s}", escaped);
    } else if (strcmp(app->auth_state, "authorizationStateWaitPassword") == 0) {
        snprintf(request, sizeof(request), "{\"@type\":\"checkAuthenticationPassword\",\"password\":%s}", escaped);
    } else {
        free(escaped);
        return;
    }
    send_request(app, request);
    app->input[0] = '\0';
    free(escaped);
}

static bool load_font(App *app)
{
    const char *configured = getenv("TINYTG_FONT");
    const char *selected = NULL;
    if (configured != NULL && configured[0] != '\0' &&
        (app->font = TTF_OpenFont(configured, 16.0f)) != NULL) selected = configured;
    static const char *paths[] = {
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/liberation2/LiberationSans-Regular.ttf",
        "/usr/share/fonts/truetype/freefont/FreeSans.ttf"
    };
    for (size_t i = 0U; selected == NULL && i < sizeof(paths) / sizeof(paths[0]); ++i) {
        app->font = TTF_OpenFont(paths[i], 16.0f);
        if (app->font != NULL) selected = paths[i];
    }
    if (selected != NULL) {
        app->font_small = TTF_OpenFont(selected, 13.0f);
        app->font_title = TTF_OpenFont(selected, 23.0f);
        return app->font_small != NULL && app->font_title != NULL;
    }
    copy_text(app->status, sizeof(app->status), "Install DejaVu Sans, Liberation Sans, or set TINYTG_FONT.");
    return false;
}

static bool app_init(App *app)
{
    memset(app, 0, sizeof(*app));
    app->running = true;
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
    app->window = SDL_CreateWindow("TinyTG", 1280, 800,
                                   SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (app->window == NULL) {
        SDL_Log("Window creation failed: %s", SDL_GetError());
        TTF_Quit();
        SDL_Quit();
        return false;
    }
    app->file_event_type = SDL_RegisterEvents(1);
    char *preferences = SDL_GetPrefPath("TinyTG", "SDL");
    if (preferences != NULL) {
        snprintf(app->draft_path, sizeof(app->draft_path), "%sdrafts.dat", preferences);
        SDL_free(preferences);
        load_drafts(app);
    }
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
    (void)SDL_ShowCursor();
    (void)SDL_SetRenderVSync(app->renderer, 1);
    (void)load_font(app);
    app->td = td_client_start();
    if (app->td == NULL) {
        copy_text(app->status, sizeof(app->status), "Could not start the TDLib worker thread.");
        return false;
    }
    SDL_StartTextInput(app->window);
    return true;
}

static void draw_auth(App *app, float width, float height)
{
    const float card_width = width < 700.0f ? width - 48.0f : 560.0f;
    const float card_x = (width - card_width) * 0.5f;
    const float card_y = height * 0.22f;
    fill(app, card_x, card_y, card_width, height * 0.52f, C_PANEL);
    fill(app, card_x + 28.0f, card_y + 28.0f, 8.0f, 30.0f, C_ACCENT);
    draw_text(app, "TinyTG", card_x + 52.0f, card_y + 27.0f, C_TEXT);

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
    draw_text(app, instruction, card_x + 32.0f, card_y + 96.0f, C_TEXT);
    if (app->qr_code != NULL &&
        strcmp(app->auth_state, "authorizationStateWaitOtherDeviceConfirmation") == 0) {
        const int total_modules = app->qr_code->width + 8;
        const float wanted = fminf(card_width - 96.0f, height * 0.30f);
        int module_size = (int)(wanted / (float)total_modules);
        if (module_size < 2) module_size = 2;
        const float qr_size = (float)(total_modules * module_size);
        const float qr_x = (width - qr_size) * 0.5f;
        const float qr_y = card_y + 116.0f;
        fill(app, qr_x, qr_y, qr_size, qr_size, (SDL_Color){255, 255, 255, 255});
        SDL_SetRenderDrawColor(app->renderer, 0, 0, 0, 255);
        for (int y = 0; y < app->qr_code->width; ++y) {
            for (int x = 0; x < app->qr_code->width; ++x) {
                if ((app->qr_code->data[y * app->qr_code->width + x] & 1U) != 0U) {
                    const SDL_FRect pixel = {
                        qr_x + (float)((x + 4) * module_size),
                        qr_y + (float)((y + 4) * module_size),
                        (float)module_size,
                        (float)module_size
                    };
                    SDL_RenderFillRect(app->renderer, &pixel);
                }
            }
        }
        draw_text(app, "The code refreshes automatically", card_x + 32.0f,
                  qr_y + qr_size + 12.0f, C_MUTED);
        if (app->status[0] != '\0') {
            draw_text(app, app->status, card_x + 32.0f, qr_y + qr_size + 36.0f, C_ACCENT);
        }
    } else {
        fill(app, card_x + 32.0f, card_y + (float)AUTH_FIELD_Y,
             card_width - 64.0f, (float)AUTH_FIELD_HEIGHT, C_BG);
        char password_mask[96];
        const bool password_mode = strcmp(app->auth_state, "authorizationStateWaitPassword") == 0;
        const char *visible_input = app->input;
        if (password_mode && app->input[0] != '\0') {
            const size_t amount = strlen(app->input) < sizeof(password_mask) - 1U
                ? strlen(app->input) : sizeof(password_mask) - 1U;
            memset(password_mask, '*', amount);
            password_mask[amount] = '\0';
            visible_input = password_mask;
        }
        draw_text(app, app->input[0] != '\0' ? visible_input : placeholder,
                  card_x + 48.0f, card_y + (float)AUTH_FIELD_Y + 16.0f,
                  app->input[0] != '\0' ? C_TEXT : C_MUTED);
        draw_text(app, "Press Enter", card_x + 32.0f,
                  card_y + (float)AUTH_CONTINUE_Y + 12.0f, C_MUTED);
        draw_button(app, card_x + card_width - 150.0f,
                    card_y + (float)AUTH_CONTINUE_Y, 118.0f,
                    (float)AUTH_CONTINUE_HEIGHT, "Continue", C_ACCENT);
        if (strcmp(app->auth_state, "authorizationStateWaitPhoneNumber") == 0) {
            draw_button(app, card_x + 32.0f, card_y + (float)AUTH_QR_Y,
                        card_width - 64.0f, (float)AUTH_QR_HEIGHT,
                        "Use QR login  (Q)", C_ROW);
            if (app->status[0] != '\0') {
                draw_text(app, app->status, card_x + 32.0f,
                          card_y + (float)AUTH_QR_Y + (float)AUTH_QR_HEIGHT + 18.0f, C_ACCENT);
            }
        }
    }
    if (app->status[0] != '\0' && app->qr_code == NULL &&
        strcmp(app->auth_state, "authorizationStateWaitPhoneNumber") != 0) {
        draw_text(app, app->status, card_x + 32.0f, card_y + 284.0f, C_ACCENT);
    }
}

static void draw_chat_ui(App *app, float width, float height)
{
    const float sidebar = fminf(380.0f, fmaxf(280.0f, width * 0.29f));
    const float list_top = (float)CHAT_LIST_Y;
    fill(app, 0.0f, 0.0f, width, height, C_BG);
    fill(app, 0.0f, 0.0f, sidebar, height, C_PANEL);
    fill(app, sidebar, 0.0f, 1.0f, height, C_LINE);
    draw_title(app, "TinyTG", 24.0f, 16.0f, C_TEXT);
    draw_button(app, 18.0f, 72.0f, 76.0f, 28.0f, "Main",
                app->show_archive ? C_ROW : C_ACCENT);
    draw_button(app, 102.0f, 72.0f, 82.0f, 28.0f, "Archive",
                app->show_archive ? C_ACCENT : C_ROW);
    char list_state[96];
    if (!app->authenticated) copy_text(list_state, sizeof(list_state), "Not connected");
    else if (app->show_archive ? app->archive_loading : app->chat_list_loading)
        copy_text(list_state, sizeof(list_state), "Loading conversations...");
    else if (app->chat_count == 0U) copy_text(list_state, sizeof(list_state), "No conversations loaded");
    else snprintf(list_state, sizeof(list_state), "%zu conversations", filtered_chat_count(app));
    draw_small(app, list_state, 20.0f, 108.0f, C_MUTED);

    const size_t visible = height > list_top + 50.0f
        ? (size_t)((height - list_top - 48.0f) / 72.0f) : 1U;
    const size_t match_count = filtered_chat_count(app);
    if (match_count > 0U && app->selected_chat >= match_count) app->selected_chat = match_count - 1U;
    if (app->search[0] == '\0' && match_count > 0U &&
        app->selected_chat + visible + 3U >= match_count) request_more_chats(app, app->show_archive);
    const size_t start = app->selected_chat >= visible ? app->selected_chat - visible + 1U : 0U;
    size_t rendered = 0U;
    for (size_t fi = start; fi < match_count && rendered < visible; ++fi, ++rendered) {
        const size_t i = filtered_chat_index(app, fi);
        if (i >= app->chat_count) break;
        const Chat *chat = &app->chats[i];
        const float y = list_top + (float)rendered * 72.0f;
        if (fi == app->selected_chat) rounded_fill(app, 10.0f, y, sidebar - 20.0f, 66.0f, 12.0f, C_ROW);
        const unsigned hash = (unsigned)(chat->id ^ (chat->id >> 32));
        const SDL_Color avatar = {(Uint8)(65U + hash % 80U), (Uint8)(90U + (hash >> 5) % 90U),
                                  (Uint8)(125U + (hash >> 11) % 100U), 255};
        fill_circle(app, 45.0f, y + 32.0f, 23.0f, avatar);
        char initials[3] = {0, 0, 0};
        initials[0] = chat->title[0] != '\0' ? (char)toupper((unsigned char)chat->title[0]) : 'T';
        for (size_t k = 1U; chat->title[k] != '\0'; ++k) {
            if (chat->title[k - 1U] == ' ' && isalpha((unsigned char)chat->title[k])) {
                initials[1] = (char)toupper((unsigned char)chat->title[k]);
                break;
            }
        }
        draw_text(app, initials, 34.0f, y + 22.0f, C_TEXT);
        draw_text(app, chat->title[0] != '\0' ? chat->title : "Telegram chat",
                  82.0f, y + 8.0f, C_TEXT);
        draw_small(app, chat->preview[0] != '\0' ? chat->preview : "No recent message",
                   82.0f, y + 36.0f, C_MUTED);
        if (chat->main_pinned && !app->show_archive)
            draw_small(app, "PIN", sidebar - 86.0f, y + 10.0f, C_ACCENT);
        if (chat->unread_count > 0) {
            char unread[24];
            snprintf(unread, sizeof(unread), "%d", chat->unread_count);
            rounded_fill(app, sidebar - 48.0f, y + 37.0f, 30.0f, 22.0f, 11.0f, C_ACCENT);
            draw_small(app, unread, sidebar - 40.0f, y + 40.0f, C_TEXT);
        }
    }
    if (app->chat_list_loading && rendered < visible)
        draw_text(app, "Loading more chats...", 24.0f, list_top + (float)rendered * 72.0f + 18.0f, C_MUTED);

    Chat *active = find_chat(app, app->active_chat_id);
    if (active != NULL) {
        fill(app, sidebar + 1.0f, 0.0f, width - sidebar, height, C_CANVAS);
        fill(app, sidebar, 0.0f, width - sidebar, 76.0f, C_PANEL);
        draw_title(app, active->title, sidebar + 30.0f, 12.0f, C_TEXT);
        draw_small(app, app->status[0] != '\0' && strcmp(app->status, "Connected to Telegram.") != 0
                   ? app->status : "Telegram chat", sidebar + 32.0f, 43.0f, C_MUTED);
        draw_button(app, width - 324.0f, 14.0f, 88.0f, 42.0f,
                    app->show_archive ? "Unarchive" : "Archive", C_ROW);
        if (!app->show_archive)
            draw_button(app, width - 226.0f, 14.0f, 88.0f, 42.0f,
                        active->main_pinned ? "Unpin" : "Pin", C_ROW);
        draw_button(app, width - 132.0f, 14.0f, 104.0f, 42.0f, "Search", C_ROW);
        fill(app, sidebar, 75.0f, width - sidebar, 1.0f, C_LINE);
        const size_t max_visible = height > 160.0f ? (size_t)((height - 200.0f) / 96.0f) : 1U;
        const size_t msg_end = app->message_count > app->message_scroll
            ? app->message_count - app->message_scroll : 0U;
        size_t msg_start = msg_end > max_visible ? msg_end - max_visible : 0U;
        float message_y = 96.0f;
        if (app->message_count == 0U) {
            draw_text(app, "No messages in this conversation", sidebar + 30.0f,
                      height * 0.48f, C_MUTED);
        }
        if (app->history_loading) draw_text(app, "Loading older messages...", sidebar + 32.0f, 86.0f, C_MUTED);
        else if (app->message_scroll > 0U && msg_start == 0U && app->history_exhausted)
            draw_text(app, "Beginning of conversation", sidebar + 32.0f, 86.0f, C_MUTED);
        bool unread_divider_drawn = false;
        SDL_Rect message_clip = {(int)sidebar, 76, (int)fmaxf(1.0f, width - sidebar),
                                 (int)fmaxf(1.0f, height - 168.0f)};
        (void)SDL_SetRenderClipRect(app->renderer, &message_clip);
        for (size_t i = msg_start; i < msg_end; ++i) {
            const Message *message = &app->messages[i];
            if (!unread_divider_drawn && active->unread_count > 0 &&
                active->last_read_inbox_message_id > 0 &&
                message->id > active->last_read_inbox_message_id) {
                rounded_fill(app, sidebar + 32.0f, message_y, width - sidebar - 64.0f,
                             28.0f, 10.0f, C_ROW);
                draw_small(app, "NEW MESSAGES", sidebar + 46.0f, message_y + 7.0f, C_ACCENT);
                message_y += 36.0f;
                unread_divider_drawn = true;
            }
            request_message_photo(app, &app->messages[i]);
            const float max_width = fmaxf(180.0f, width - sidebar - 96.0f);
            const float bubble_width = message->photo != NULL
                ? fminf(420.0f, max_width * 0.62f) : fminf(680.0f, max_width * 0.74f);
            const float x = message->outgoing ? width - bubble_width - 28.0f : sidebar + 28.0f;
            const float image_height = message->photo != NULL ? 210.0f : 0.0f;
            const float caption_height = message->text[0] != '\0' ? 52.0f : 0.0f;
            const float reply_height = message->reply_to_id != 0 ? 44.0f : 0.0f;
            const float bubble_height = 48.0f + reply_height + image_height + caption_height + 34.0f;
            rounded_fill(app, x, message_y, bubble_width, bubble_height, 15.0f,
                         message->outgoing ? C_OUTGOING : C_BUBBLE);
            draw_small(app, message->sender, x + 16.0f, message_y + 9.0f, C_ACCENT);
            if (message->date > 0) {
                const time_t timestamp = (time_t)message->date;
                const struct tm *local = localtime(&timestamp);
                char time_label[16];
                if (local != NULL && strftime(time_label, sizeof(time_label), "%H:%M", local) > 0U)
                    draw_small(app, time_label, x + bubble_width - 62.0f, message_y + 9.0f, C_MUTED);
            }
            draw_button(app, x + bubble_width - 218.0f, message_y + 4.0f,
                        60.0f, 24.0f, "More", C_ROW);
            float content_y = message_y + 34.0f;
            if (message->reply_to_id != 0) {
                rounded_fill(app, x + 12.0f, content_y, bubble_width - 24.0f, 38.0f, 8.0f, C_PANEL);
                draw_small(app, message->reply_sender, x + 20.0f, content_y + 2.0f, C_ACCENT);
                draw_wrapped_text(app, message->reply_text, x + 20.0f, content_y + 20.0f,
                                  bubble_width - 40.0f, C_MUTED);
                content_y += 44.0f;
            }
            if (message->photo != NULL) {
                const float source_width = message->photo_width > 0.0f ? message->photo_width : 1.0f;
                const float source_height = message->photo_height > 0.0f ? message->photo_height : 1.0f;
                const float scale = fminf((bubble_width - 24.0f) / source_width, 210.0f / source_height);
                const float image_width = source_width * scale;
                const float image_draw_height = source_height * scale;
                SDL_FRect destination = {x + 12.0f, content_y, image_width, image_draw_height};
                (void)SDL_RenderTexture(app->renderer, message->photo, NULL, &destination);
                content_y += image_draw_height + 8.0f;
            } else if (message->full_file_id > 0) {
                char media_label[64];
                if (message->media_path[0] != '\0') copy_text(media_label, sizeof(media_label), "Open media");
                else snprintf(media_label, sizeof(media_label), "Download media  %d%%",
                              (int)(message->download_progress * 100.0f));
                draw_small(app, media_label, x + 16.0f, content_y + 4.0f, C_ACCENT);
            } else if (message->file_id > 0) {
                draw_small(app, "Loading preview...", x + 16.0f, content_y + 4.0f, C_MUTED);
            }
            if (message->text[0] != '\0')
                draw_wrapped_text(app, message->text, x + 16.0f, content_y,
                                  bubble_width - 32.0f, C_TEXT);
            const float reaction_y = message_y + bubble_height - 30.0f;
            const size_t shown_reactions = message->reaction_count < 3U ? message->reaction_count : 3U;
            for (size_t reaction = 0U; reaction < shown_reactions; ++reaction) {
                char label[32];
                snprintf(label, sizeof(label), "%s %d", message->reaction_emoji[reaction],
                         message->reaction_total[reaction]);
                const float reaction_x = x + 12.0f + (float)reaction * 70.0f;
                rounded_fill(app, reaction_x, reaction_y, 66.0f, 24.0f, 9.0f,
                             message->reaction_chosen[reaction] ? C_ACCENT : C_LINE);
                draw_small(app, label, reaction_x + 5.0f, reaction_y + 4.0f, C_TEXT);
            }
            draw_button(app, x + bubble_width - 92.0f, reaction_y, 80.0f, 24.0f,
                        message->send_failed && message->retryable ? "Retry" : "React +", C_ROW);
            if (message->send_failed) {
                draw_small(app, message->error_text[0] != '\0' ? message->error_text : "Message failed to send",
                           x + 16.0f, reaction_y + 4.0f, (SDL_Color){255, 151, 151, 255});
            } else if (message->send_pending) {
                draw_small(app, "Sending...", x + 16.0f, reaction_y + 4.0f, C_MUTED);
            }
            message_y += bubble_height + 12.0f;
        }
        (void)SDL_SetRenderClipRect(app->renderer, NULL);
        draw_message_search_panel(app, width, height, sidebar);
        if (app->message_scroll > 0U)
            draw_button(app, width - 190.0f, height - 156.0f, 166.0f, 38.0f,
                        active->unread_count > 0 ? "Jump to new messages" : "Jump to latest", C_ACCENT);
        if (app->message_action_open) {
            Message *target = find_message(app, app->active_chat_id, app->action_message_id);
            if (target != NULL) {
                const size_t rows = message_action_count(target);
                const float panel_width = 184.0f;
                const float panel_height = (float)rows * 34.0f + 12.0f;
                const float panel_x = fminf(app->action_menu_x, width - panel_width - 8.0f);
                const float panel_y = fminf(app->action_menu_y, height - panel_height - 8.0f);
                rounded_fill(app, panel_x, panel_y, panel_width, panel_height, 12.0f, C_PANEL);
                for (size_t row = 0U; row < rows; ++row) {
                    const char *label = "";
                    (void)message_action_at(target, row, &label);
                    if (row == app->menu_selection)
                        rounded_fill(app, panel_x + 5.0f, panel_y + 4.0f + (float)row * 34.0f,
                                     panel_width - 10.0f, 32.0f, 8.0f, C_ROW);
                    draw_small(app, label, panel_x + 14.0f, panel_y + 8.0f + (float)row * 34.0f,
                               row == app->menu_selection ? C_ACCENT : C_TEXT);
                }
            }
        }
        if (app->forwarding)
            draw_button(app, sidebar + 24.0f, height - 78.0f,
                        fminf(420.0f, width - sidebar - 48.0f), 42.0f,
                        "Choose a chat to forward this message", C_ACCENT);
        if (app->delete_confirmation) {
            const float modal_width = 360.0f;
            const float modal_x = (width - modal_width) * 0.5f;
            const float modal_y = height * 0.42f;
            rounded_fill(app, modal_x, modal_y, modal_width, 142.0f, 14.0f, C_PANEL);
            draw_text(app, "Delete this message?", modal_x + 24.0f, modal_y + 22.0f, C_TEXT);
            draw_button(app, modal_x + 24.0f, modal_y + 82.0f, 128.0f, 40.0f, "Cancel", C_ROW);
            draw_button(app, modal_x + 176.0f, modal_y + 82.0f, 160.0f, 40.0f, "Delete", C_ACCENT);
        }
        const float composer_y = height - 84.0f;
        const float composer_width = width - sidebar - 48.0f;
        if (app->replying_to_id != 0) {
            rounded_fill(app, sidebar + 20.0f, height - 126.0f, composer_width, 32.0f, 10.0f, C_PANEL);
            char reply_label[384];
            snprintf(reply_label, sizeof(reply_label), "Replying to %s: %.250s",
                     app->reply_sender, app->reply_text);
            draw_text(app, reply_label, sidebar + 32.0f, height - 120.0f, C_TEXT);
            draw_text(app, "Cancel", width - 102.0f, height - 120.0f, C_MUTED);
        }
        rounded_fill(app, sidebar + 20.0f, composer_y, composer_width, 56.0f, 14.0f, C_PANEL);
        draw_button(app, sidebar + 24.0f, composer_y + 4.0f, 66.0f, 48.0f, "Photo", C_ROW);
        draw_button(app, sidebar + 96.0f, composer_y + 4.0f, 56.0f, 48.0f, "File", C_ROW);
        draw_text(app, app->input[0] == '\0' ? "Type a message and press Enter" : app->input,
                  sidebar + 164.0f, composer_y + 18.0f, app->input[0] == '\0' ? C_MUTED : C_TEXT);
        draw_button(app, width - 116.0f, composer_y + 4.0f, 84.0f, 48.0f,
                    app->editing_message_id != 0 ? "Save" : "Send", C_ACCENT);
    } else {
        fill(app, sidebar + 1.0f, 0.0f, width - sidebar, height, C_CANVAS);
        draw_text(app, match_count == 0U
                  ? "No conversations in this list" : "Select a conversation to start messaging",
                  sidebar + 36.0f, height * 0.48f, C_MUTED);
        if (app->status[0] != '\0' && strcmp(app->status, "Connected to Telegram.") != 0)
            draw_small(app, app->status, sidebar + 36.0f, height * 0.53f, C_ACCENT);
    }
}

static void render(App *app)
{
    int width = 0;
    int height = 0;
    SDL_GetRenderOutputSize(app->renderer, &width, &height);
    const float w = (float)width;
    const float h = (float)height;
    SDL_SetRenderDrawColor(app->renderer, C_BG.r, C_BG.g, C_BG.b, C_BG.a);
    SDL_RenderClear(app->renderer);
    if (app->authenticated) draw_chat_ui(app, w, h);
    else draw_auth(app, w, h);
    if (app->photo_viewer_open && app->viewer_texture != NULL) {
        SDL_SetRenderDrawBlendMode(app->renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(app->renderer, 0, 0, 0, 238);
        const SDL_FRect backdrop = {0.0f, 0.0f, w, h};
        SDL_RenderFillRect(app->renderer, &backdrop);
        float source_width = 1.0f;
        float source_height = 1.0f;
        (void)SDL_GetTextureSize(app->viewer_texture, &source_width, &source_height);
        const float scale = fminf((w - 48.0f) / source_width, (h - 96.0f) / source_height);
        const float image_width = source_width * scale;
        const float image_height = source_height * scale;
        const SDL_FRect destination = {(w - image_width) * 0.5f, (h - image_height) * 0.5f,
                                       image_width, image_height};
        (void)SDL_RenderTexture(app->renderer, app->viewer_texture, NULL, &destination);
        draw_small(app, "Esc or click to close", 20.0f, 18.0f, C_TEXT);
        SDL_SetRenderDrawBlendMode(app->renderer, SDL_BLENDMODE_NONE);
    }
    SDL_RenderPresent(app->renderer);
}

static void draw_message_search_panel(App *app, float width, float height, float sidebar)
{
    if (!app->message_search_open) return;
    const float panel_x = sidebar + 18.0f;
    const float panel_y = 88.0f;
    const float panel_width = fminf(width - sidebar - 36.0f, 560.0f);
    const float panel_height = fminf(height - 156.0f, 470.0f);
    fill(app, panel_x, panel_y, panel_width, panel_height, C_PANEL);
    draw_text(app, "Search messages in this chat", panel_x + 18.0f, panel_y + 14.0f, C_TEXT);
    fill(app, panel_x + 14.0f, panel_y + 46.0f, panel_width - 124.0f, 42.0f, C_SEARCH);
    draw_text(app, app->message_query[0] != '\0' ? app->message_query : "Words or phrase",
              panel_x + 26.0f, panel_y + 58.0f,
              app->message_query[0] != '\0' ? C_TEXT : C_MUTED);
    if (app->message_search_focused)
        fill(app, panel_x + 14.0f, panel_y + 86.0f, panel_width - 124.0f, 2.0f, C_ACCENT);
    draw_button(app, panel_x + panel_width - 102.0f, panel_y + 46.0f, 88.0f, 42.0f,
                "Search", C_ACCENT);
    char summary[96];
    if (app->message_search_loading) copy_text(summary, sizeof(summary), "Searching Telegram messages...");
    else if (app->search_total_count >= 0)
        snprintf(summary, sizeof(summary), "%d matching messages", app->search_total_count);
    else copy_text(summary, sizeof(summary), "Enter a phrase to search this conversation");
    draw_text(app, summary, panel_x + 18.0f, panel_y + 98.0f, C_MUTED);
    const float results_top = panel_y + 126.0f;
    const size_t visible = panel_height > 170.0f ? (size_t)((panel_height - 170.0f) / 48.0f) : 1U;
    size_t end = app->search_result_offset + visible;
    if (end > app->search_result_count) end = app->search_result_count;
    for (size_t i = app->search_result_offset; i < end; ++i) {
        const SearchResult *result = &app->search_results[i];
        const float row_y = results_top + (float)(i - app->search_result_offset) * 48.0f;
        fill(app, panel_x + 12.0f, row_y, panel_width - 24.0f, 44.0f, C_ROW);
        draw_text(app, result->sender, panel_x + 24.0f, row_y + 5.0f, C_ACCENT);
        draw_wrapped_text(app, result->text, panel_x + 24.0f, row_y + 24.0f,
                          panel_width - 48.0f, C_TEXT);
    }
    if (app->search_result_count == 0U && !app->message_search_loading &&
        app->search_total_count == 0)
        draw_text(app, "No matches found", panel_x + 18.0f, results_top + 12.0f, C_MUTED);
    if (app->search_result_offset > 0U)
        draw_button(app, panel_x + 14.0f, panel_y + panel_height - 38.0f, 84.0f, 28.0f,
                    "Previous", C_ROW);
    if (app->search_next_from_id != 0 && end < app->search_result_count)
        draw_button(app, panel_x + panel_width - 102.0f, panel_y + panel_height - 38.0f,
                    88.0f, 28.0f, "More", C_ROW);
    else if (app->search_next_from_id != 0 && !app->message_search_loading)
        draw_button(app, panel_x + panel_width - 102.0f, panel_y + panel_height - 38.0f,
                    88.0f, 28.0f, "More", C_ROW);
}

static void open_selected_chat(App *app)
{
    const size_t chat_index = filtered_chat_index(app, app->selected_chat);
    if (chat_index >= app->chat_count) return;
    remember_active_draft(app, true);
    app->active_chat_id = app->chats[chat_index].id;
    app->status[0] = '\0';
    for (size_t i = 0U; i < app->message_count; ++i) {
        if (app->messages[i].photo != NULL) SDL_DestroyTexture(app->messages[i].photo);
    }
    app->message_count = 0U;
    app->message_scroll = 0U;
    app->oldest_message_id = 0;
    app->history_loading = false;
    app->history_exhausted = false;
    app->message_search_open = false;
    app->message_search_focused = false;
    app->message_search_loading = false;
    app->message_query[0] = '\0';
    app->search_result_count = 0U;
    app->search_result_offset = 0U;
    app->replying_to_id = 0;
    app->editing_message_id = 0;
    app->editing_caption = false;
    app->message_action_open = false;
    app->reply_sender[0] = '\0';
    app->reply_text[0] = '\0';
    copy_text(app->input, sizeof(app->input), app->chats[chat_index].draft);
    char request[128];
    snprintf(request, sizeof(request), "{\"@type\":\"openChat\",\"chat_id\":%lld}",
             (long long)app->active_chat_id);
    send_request(app, request);
    request_chat_history(app, app->active_chat_id);
}

static void send_text_message(App *app)
{
    if (app->active_chat_id == 0 || app->input[0] == '\0') return;
    const bool was_editing = app->editing_message_id != 0;
    const size_t capacity = strlen(app->input) * 6U + 512U;
    char *request = malloc(capacity);
    if (request == NULL) return;
    char *quoted = malloc(strlen(app->input) * 6U + 3U);
    if (quoted == NULL) { free(request); return; }
    size_t j = 0U;
    quoted[j++] = '"';
    for (size_t i = 0U; app->input[i] != '\0'; ++i) {
        const unsigned char c = (unsigned char)app->input[i];
        if (c == '"' || c == '\\') { quoted[j++] = '\\'; quoted[j++] = (char)c; }
        else if (c == '\n') { quoted[j++] = '\\'; quoted[j++] = 'n'; }
        else if (c == '\r') { quoted[j++] = '\\'; quoted[j++] = 'r'; }
        else if (c < 0x20U) continue;
        else quoted[j++] = (char)c;
    }
    quoted[j++] = '"';
    quoted[j] = '\0';
    if (app->replying_to_id != 0) {
        snprintf(request, capacity,
            "{\"@type\":\"sendMessage\",\"chat_id\":%lld,\"topic_id\":null,"
            "\"reply_to\":{\"@type\":\"inputMessageReplyToMessage\",\"message_id\":%lld,\"quote\":null,\"checklist_task_id\":0},"
            "\"options\":null,\"reply_markup\":null,\"input_message_content\":{"
            "\"@type\":\"inputMessageText\",\"text\":{\"@type\":\"formattedText\",\"text\":%s,\"entities\":[]}}}",
            (long long)app->active_chat_id, (long long)app->replying_to_id, quoted);
    } else if (app->editing_message_id != 0) {
        if (app->editing_caption) {
            snprintf(request, capacity,
                "{\"@type\":\"editMessageCaption\",\"chat_id\":%lld,\"message_id\":%lld,"
                "\"reply_markup\":null,\"caption\":{\"@type\":\"formattedText\",\"text\":%s,\"entities\":[]},"
                "\"show_caption_above_media\":false}",
                (long long)app->active_chat_id, (long long)app->editing_message_id, quoted);
        } else {
            snprintf(request, capacity,
                "{\"@type\":\"editMessageText\",\"chat_id\":%lld,\"message_id\":%lld,"
                "\"input_message_content\":{\"@type\":\"inputMessageText\","
                "\"text\":{\"@type\":\"formattedText\",\"text\":%s,\"entities\":[]}}}",
                (long long)app->active_chat_id, (long long)app->editing_message_id, quoted);
        }
    } else {
        snprintf(request, capacity,
            "{\"@type\":\"sendMessage\",\"chat_id\":%lld,\"input_message_content\":{"
            "\"@type\":\"inputMessageText\",\"text\":{\"@type\":\"formattedText\",\"text\":%s,\"entities\":[]}}}",
            (long long)app->active_chat_id, quoted);
    }
    send_request(app, request);
    app->input[0] = '\0';
    app->replying_to_id = 0;
    app->editing_message_id = 0;
    app->editing_caption = false;
    app->reply_sender[0] = '\0';
    app->reply_text[0] = '\0';
    if (was_editing) {
        Chat *chat = find_chat(app, app->active_chat_id);
        copy_text(app->input, sizeof(app->input), chat != NULL ? chat->draft : "");
    } else remember_active_draft(app, true);
    free(quoted);
    free(request);
}

static void append_input(App *app, const char *text)
{
    const size_t used = strlen(app->input);
    const size_t incoming = strlen(text);
    if (used + incoming + 1U < sizeof(app->input)) memcpy(app->input + used, text, incoming + 1U);
}

static void handle_key(App *app, SDL_Keycode key)
{
    if (key == SDLK_ESCAPE && app->photo_viewer_open) {
        app->photo_viewer_open = false;
        app->viewer_texture = NULL;
    } else if (key == SDLK_ESCAPE && app->delete_confirmation) {
        app->delete_confirmation = false;
    } else if (key == SDLK_ESCAPE && app->message_action_open) {
        app->message_action_open = false;
    } else if (key == SDLK_ESCAPE && app->forwarding) {
        app->forwarding = false;
        app->forwarding_message_id = 0;
        app->forwarding_from_chat_id = 0;
    } else if ((key == SDLK_UP || key == SDLK_DOWN) && app->message_action_open) {
        Message *message = find_message(app, app->active_chat_id, app->action_message_id);
        if (message != NULL) {
            const size_t count = message_action_count(message);
            if (count > 0U) {
                if (key == SDLK_UP) app->menu_selection = app->menu_selection > 0U
                    ? app->menu_selection - 1U : count - 1U;
                else app->menu_selection = (app->menu_selection + 1U) % count;
            }
        }
    } else if ((key == SDLK_RETURN || key == SDLK_KP_ENTER) && app->delete_confirmation) {
        confirm_delete_message(app);
    } else if ((key == SDLK_RETURN || key == SDLK_KP_ENTER) && app->message_action_open) {
        execute_selected_message_action(app);
    } else if (key == SDLK_Q && !app->authenticated &&
        strcmp(app->auth_state, "authorizationStateWaitPhoneNumber") == 0) {
        app->qr_requested = false;
        request_qr_login(app);
        app->ignore_q_text = true;
    } else if (key == SDLK_ESCAPE && app->message_search_open) {
        app->message_search_open = false;
        app->message_search_focused = false;
    } else if (key == SDLK_ESCAPE && app->replying_to_id != 0) {
        app->replying_to_id = 0;
        app->reply_sender[0] = '\0';
        app->reply_text[0] = '\0';
    } else if (key == SDLK_ESCAPE && app->editing_message_id != 0) {
        app->editing_message_id = 0;
        app->editing_caption = false;
        Chat *chat = find_chat(app, app->active_chat_id);
        copy_text(app->input, sizeof(app->input), chat != NULL ? chat->draft : "");
    } else if (key == SDLK_ESCAPE && app->search_focused) {
        app->search_focused = false;
    } else if (key == SDLK_ESCAPE) {
        if (app->active_chat_id != 0) {
            remember_active_draft(app, true);
            char request[128];
            snprintf(request, sizeof(request), "{\"@type\":\"closeChat\",\"chat_id\":%lld}",
                     (long long)app->active_chat_id);
            send_request(app, request);
            app->active_chat_id = 0;
            app->input[0] = '\0';
        } else app->running = false;
    } else if (key == SDLK_UP && app->active_chat_id == 0 && app->selected_chat > 0U) {
        --app->selected_chat;
    } else if (key == SDLK_DOWN && app->active_chat_id == 0 &&
               app->selected_chat + 1U < filtered_chat_count(app)) {
        ++app->selected_chat;
    } else if (key == SDLK_PAGEUP && app->active_chat_id != 0) {
        if (app->message_search_open) {
            app->search_result_offset = app->search_result_offset > 6U
                ? app->search_result_offset - 6U : 0U;
        } else {
            app->message_scroll += 8U;
            if (app->message_scroll >= app->message_count) app->message_scroll = app->message_count;
            if (app->message_scroll + 8U >= app->message_count) request_older_history(app);
        }
    } else if (key == SDLK_PAGEDOWN && app->active_chat_id != 0) {
        if (app->message_search_open) {
            if (app->search_result_offset + 6U < app->search_result_count)
                app->search_result_offset += 6U;
            else if (app->search_next_from_id != 0) request_message_search(app, true);
        } else app->message_scroll = app->message_scroll > 8U ? app->message_scroll - 8U : 0U;
    } else if (key == SDLK_BACKSPACE) {
        char *target = app->message_search_focused ? app->message_query
            : (app->search_focused ? app->search : app->input);
        size_t used = strlen(target);
        while (used > 0U && (((unsigned char)target[used - 1U] & 0xc0U) == 0x80U)) --used;
        if (used > 0U) --used;
        target[used] = '\0';
    } else if (key == SDLK_RETURN || key == SDLK_KP_ENTER) {
        if (app->message_search_focused) {
            app->message_search_focused = false;
            request_message_search(app, false);
        } else if (app->search_focused) app->search_focused = false;
        else if (!app->authenticated) send_auth_input(app);
        else if (app->active_chat_id == 0 && app->forwarding) {
            const size_t index = filtered_chat_index(app, app->selected_chat);
            if (index < app->chat_count) forward_message_to_chat(app, app->chats[index].id);
        } else if (app->active_chat_id == 0) open_selected_chat(app);
        else send_text_message(app);
    }
}

static void toggle_quick_reaction(App *app, Message *message)
{
    bool chosen = false;
    for (size_t i = 0U; i < message->reaction_count; ++i) {
        if (strcmp(message->reaction_emoji[i], "👍") == 0 && message->reaction_chosen[i]) chosen = true;
    }
    char request[256];
    if (chosen) {
        snprintf(request, sizeof(request),
                 "{\"@type\":\"removeMessageReaction\",\"chat_id\":%lld,\"message_id\":%lld,\"reaction_type\":{\"@type\":\"reactionTypeEmoji\",\"emoji\":\"👍\"}}",
                 (long long)app->active_chat_id, (long long)message->id);
    } else {
        snprintf(request, sizeof(request),
                 "{\"@type\":\"addMessageReaction\",\"chat_id\":%lld,\"message_id\":%lld,\"reaction_type\":{\"@type\":\"reactionTypeEmoji\",\"emoji\":\"👍\"},\"is_big\":false,\"update_recent_reactions\":true}",
                 (long long)app->active_chat_id, (long long)message->id);
    }
    send_request(app, request);
}

enum {
    ACTION_RETRY = 1,
    ACTION_REPLY,
    ACTION_FORWARD,
    ACTION_EDIT,
    ACTION_PIN,
    ACTION_DELETE
};

static size_t message_action_count(const Message *message)
{
    size_t count = message->can_reply ? 1U : 0U;
    if (message->send_failed && message->retryable) ++count;
    if (message->can_forward) ++count;
    if (message->can_edit) ++count;
    if (message->can_pin) ++count;
    if (message->can_delete) ++count;
    return count;
}

static int message_action_at(const Message *message, size_t row, const char **label)
{
    size_t current = 0U;
    if (message->send_failed && message->retryable) {
        if (row == current) { *label = "Retry send"; return ACTION_RETRY; }
        ++current;
    }
    if (message->can_reply) {
        if (row == current) { *label = "Reply"; return ACTION_REPLY; }
        ++current;
    }
    if (message->can_forward) {
        if (row == current) { *label = "Forward"; return ACTION_FORWARD; }
        ++current;
    }
    if (message->can_edit) {
        if (row == current) { *label = "Edit"; return ACTION_EDIT; }
        ++current;
    }
    if (message->can_pin) {
        if (row == current) { *label = message->is_pinned ? "Unpin message" : "Pin message"; return ACTION_PIN; }
        ++current;
    }
    if (message->can_delete && row == current) {
        *label = "Delete message";
        return ACTION_DELETE;
    }
    *label = "";
    return 0;
}

static void execute_message_action(App *app, int action)
{
    Message *message = find_message(app, app->active_chat_id, app->action_message_id);
    if (message == NULL) {
        app->message_action_open = false;
        return;
    }
    if (action == ACTION_RETRY && message->retryable) {
        char request[192];
        snprintf(request, sizeof(request),
            "{\"@type\":\"resendMessages\",\"chat_id\":%lld,\"message_ids\":[%lld],\"quote\":null,\"paid_message_star_count\":0}",
            (long long)app->active_chat_id, (long long)message->id);
        send_request(app, request);
        message->send_failed = false;
        message->send_pending = true;
        message->retryable = false;
    } else if (action == ACTION_REPLY && message->can_reply) {
        app->replying_to_id = message->id;
        copy_text(app->reply_sender, sizeof(app->reply_sender), message->sender);
        copy_text(app->reply_text, sizeof(app->reply_text),
                  message->text[0] != '\0' ? message->text : "Media message");
    } else if (action == ACTION_FORWARD && message->can_forward) {
        remember_active_draft(app, true);
        app->forwarding = true;
        app->forwarding_message_id = message->id;
        app->forwarding_from_chat_id = app->active_chat_id;
        char request[128];
        snprintf(request, sizeof(request), "{\"@type\":\"closeChat\",\"chat_id\":%lld}",
                 (long long)app->active_chat_id);
        send_request(app, request);
        app->active_chat_id = 0;
        copy_text(app->status, sizeof(app->status), "Choose a destination chat to forward this message.");
    } else if (action == ACTION_EDIT && message->can_edit) {
        remember_active_draft(app, true);
        app->editing_message_id = message->id;
        app->editing_caption = message->media_caption;
        app->replying_to_id = 0;
        copy_text(app->input, sizeof(app->input), message->text);
    } else if (action == ACTION_PIN && message->can_pin) {
        char request[224];
        if (message->is_pinned) {
            snprintf(request, sizeof(request),
                "{\"@type\":\"unpinChatMessage\",\"chat_id\":%lld,\"message_id\":%lld}",
                (long long)app->active_chat_id, (long long)message->id);
        } else {
            snprintf(request, sizeof(request),
                "{\"@type\":\"pinChatMessage\",\"chat_id\":%lld,\"message_id\":%lld,\"disable_notification\":true,\"only_for_self\":false}",
                (long long)app->active_chat_id, (long long)message->id);
        }
        send_request(app, request);
    } else if (action == ACTION_DELETE && message->can_delete) {
        app->delete_confirmation = true;
    }
    app->message_action_open = false;
}

static void execute_selected_message_action(App *app)
{
    Message *message = find_message(app, app->active_chat_id, app->action_message_id);
    if (message == NULL) {
        app->message_action_open = false;
        return;
    }
    const char *label = "";
    const int action = message_action_at(message, app->menu_selection, &label);
    (void)label;
    execute_message_action(app, action);
}

static void confirm_delete_message(App *app)
{
    Message *message = find_message(app, app->active_chat_id, app->action_message_id);
    if (message != NULL && message->can_delete) {
        char request[192];
        snprintf(request, sizeof(request),
            "{\"@type\":\"deleteMessages\",\"chat_id\":%lld,\"message_ids\":[%lld],\"revoke\":%s}",
            (long long)app->active_chat_id, (long long)message->id,
            message->can_delete_all ? "true" : "false");
        send_request(app, request);
    }
    app->delete_confirmation = false;
}

static void forward_message_to_chat(App *app, int64_t destination_id)
{
    if (!app->forwarding || destination_id == 0) return;
    char request[320];
    snprintf(request, sizeof(request),
        "{\"@type\":\"forwardMessages\",\"chat_id\":%lld,\"topic_id\":null,\"from_chat_id\":%lld,"
        "\"message_ids\":[%lld],\"options\":null,\"send_copy\":false,\"remove_caption\":false}",
        (long long)destination_id, (long long)app->forwarding_from_chat_id,
        (long long)app->forwarding_message_id);
    send_request(app, request);
    app->forwarding = false;
    app->forwarding_message_id = 0;
    app->forwarding_from_chat_id = 0;
    copy_text(app->status, sizeof(app->status), "Message forwarded.");
}

static bool handle_reaction_click(App *app, float x, float y, float width, float height)
{
    if (app->active_chat_id == 0) return false;
    if (y < 76.0f || y >= height - 92.0f) return false;
    const float sidebar = fminf(380.0f, fmaxf(280.0f, width * 0.29f));
    const size_t max_visible = height > 160.0f ? (size_t)((height - 200.0f) / 96.0f) : 1U;
    const size_t msg_end = app->message_count > app->message_scroll
        ? app->message_count - app->message_scroll : 0U;
    const size_t msg_start = msg_end > max_visible ? msg_end - max_visible : 0U;
    Chat *active = find_chat(app, app->active_chat_id);
    float message_y = 96.0f;
    bool unread_divider_drawn = false;
    for (size_t i = msg_start; i < msg_end; ++i) {
        Message *message = &app->messages[i];
        if (!unread_divider_drawn && active != NULL && active->unread_count > 0 &&
            active->last_read_inbox_message_id > 0 &&
            message->id > active->last_read_inbox_message_id) {
            message_y += 36.0f;
            unread_divider_drawn = true;
        }
        const float max_width = fmaxf(180.0f, width - sidebar - 96.0f);
        const float bubble_width = message->photo != NULL
            ? fminf(420.0f, max_width * 0.62f) : fminf(680.0f, max_width * 0.74f);
        const float bubble_x = message->outgoing ? width - bubble_width - 28.0f : sidebar + 28.0f;
        const float image_height = message->photo != NULL ? 210.0f : 0.0f;
        const float caption_height = message->text[0] != '\0' ? 52.0f : 0.0f;
        const float reply_height = message->reply_to_id != 0 ? 44.0f : 0.0f;
        const float bubble_height = 48.0f + reply_height + image_height + caption_height + 34.0f;
        const float reaction_y = message_y + bubble_height - 30.0f;
        if (y >= message_y + 4.0f && y < message_y + 30.0f &&
            x >= bubble_x + bubble_width - 218.0f && x < bubble_x + bubble_width - 158.0f) {
            app->action_message_id = message->id;
            app->message_action_open = true;
            app->menu_selection = 0U;
            app->action_menu_x = x;
            app->action_menu_y = y;
            return true;
        }
        if (x >= bubble_x + bubble_width - 92.0f && x < bubble_x + bubble_width - 12.0f &&
            y >= reaction_y && y < reaction_y + 24.0f) {
            if (message->send_failed && message->retryable) {
                app->action_message_id = message->id;
                execute_message_action(app, ACTION_RETRY);
            } else toggle_quick_reaction(app, message);
            return true;
        }
        if (message->full_file_id > 0 && x >= bubble_x + 8.0f &&
            x < bubble_x + bubble_width - 8.0f && y >= message_y + 32.0f &&
            y < message_y + bubble_height - 32.0f) {
            if (message->photo_message && message->photo != NULL) {
                app->viewer_texture = message->photo;
                app->photo_viewer_open = true;
            } else if (message->media_path[0] != '\0') {
                open_media_path(message->media_path);
            } else {
                char request[160];
                snprintf(request, sizeof(request),
                    "{\"@type\":\"downloadFile\",\"file_id\":%d,\"priority\":32,\"offset\":0,\"limit\":0}",
                    message->full_file_id);
                message->download_requested = true;
                send_request(app, request);
                copy_text(app->status, sizeof(app->status), "Downloading media...");
            }
            return true;
        }
        message_y += bubble_height + 12.0f;
    }
    return false;
}

static bool handle_message_search_click(App *app, float x, float y, float width, float height)
{
    if (!app->message_search_open || app->active_chat_id == 0) return false;
    const float sidebar = fminf(380.0f, fmaxf(280.0f, width * 0.29f));
    const float panel_x = sidebar + 18.0f;
    const float panel_y = 88.0f;
    const float panel_width = fminf(width - sidebar - 36.0f, 560.0f);
    const float panel_height = fminf(height - 156.0f, 470.0f);
    if (x < panel_x || x >= panel_x + panel_width || y < panel_y || y >= panel_y + panel_height) {
        app->message_search_open = false;
        app->message_search_focused = false;
        return false;
    }
    if (x >= panel_x + 14.0f && x < panel_x + panel_width - 110.0f &&
        y >= panel_y + 46.0f && y < panel_y + 88.0f) {
        app->message_search_focused = true;
        return true;
    }
    if (x >= panel_x + panel_width - 102.0f && y >= panel_y + 46.0f && y < panel_y + 88.0f) {
        app->message_search_focused = false;
        request_message_search(app, false);
        return true;
    }
    const float results_top = panel_y + 126.0f;
    const size_t visible = panel_height > 170.0f ? (size_t)((panel_height - 170.0f) / 48.0f) : 1U;
    if (y >= results_top && y < results_top + (float)visible * 48.0f) {
        const size_t row = (size_t)((y - results_top) / 48.0f);
        const size_t index = app->search_result_offset + row;
        if (index < app->search_result_count) {
            jump_to_search_result(app, app->search_results[index].message_id);
            return true;
        }
    }
    if (y >= panel_y + panel_height - 38.0f) {
        if (x < panel_x + 110.0f && app->search_result_offset > 0U) {
            app->search_result_offset = app->search_result_offset > visible
                ? app->search_result_offset - visible : 0U;
            return true;
        }
        if (x >= panel_x + panel_width - 102.0f && app->search_next_from_id != 0) {
            const size_t end = app->search_result_offset + visible;
            if (end < app->search_result_count) app->search_result_offset += visible;
            else request_message_search(app, true);
            return true;
        }
    }
    return true;
}

static void handle_mouse_button(App *app, const SDL_MouseButtonEvent *button)
{
    if (button->button != SDL_BUTTON_LEFT) return;
    int render_width = 0;
    int render_height = 0;
    SDL_GetRenderOutputSize(app->renderer, &render_width, &render_height);
    float x = 0.0f;
    float y = 0.0f;
    int window_width = 0;
    int window_height = 0;
    SDL_GetWindowSize(app->window, &window_width, &window_height);
    if (window_width <= 0 || window_height <= 0 || render_width <= 0 || render_height <= 0) return;
    x = button->x * (float)render_width / (float)window_width;
    y = button->y * (float)render_height / (float)window_height;
    const float width = (float)render_width;
    const float height = (float)render_height;

    if (app->photo_viewer_open) {
        app->photo_viewer_open = false;
        app->viewer_texture = NULL;
        return;
    }
    if (app->delete_confirmation) {
        const float modal_width = 360.0f;
        const float modal_x = (width - modal_width) * 0.5f;
        const float modal_y = height * 0.42f;
        if (x >= modal_x + 176.0f && x < modal_x + 336.0f &&
            y >= modal_y + 82.0f && y < modal_y + 122.0f) {
                confirm_delete_message(app);
        } else if (x >= modal_x + 24.0f && x < modal_x + 152.0f &&
                   y >= modal_y + 82.0f && y < modal_y + 122.0f) {
            app->delete_confirmation = false;
        }
        return;
    }
    if (app->message_action_open) {
        Message *target = find_message(app, app->active_chat_id, app->action_message_id);
        if (target != NULL) {
            const size_t rows = message_action_count(target);
            const float panel_width = 184.0f;
            const float panel_height = (float)rows * 34.0f + 12.0f;
            const float panel_x = fminf(app->action_menu_x, width - panel_width - 8.0f);
            const float panel_y = fminf(app->action_menu_y, height - panel_height - 8.0f);
            if (x >= panel_x && x < panel_x + panel_width && y >= panel_y + 4.0f &&
                y < panel_y + panel_height - 4.0f) {
                const size_t row = (size_t)((y - panel_y - 4.0f) / 34.0f);
                if (row >= rows) return;
                app->menu_selection = row;
                execute_selected_message_action(app);
                return;
            }
            app->message_action_open = false;
        }
    }

    if (handle_message_search_click(app, x, y, width, height)) return;
    if (app->replying_to_id != 0 && y >= height - 126.0f && y < height - 94.0f &&
        x >= width - 112.0f && x < width - 20.0f) {
        app->replying_to_id = 0;
        app->reply_sender[0] = '\0';
        app->reply_text[0] = '\0';
        return;
    }
    if (handle_reaction_click(app, x, y, width, height)) return;

    if (!app->authenticated) {
        const float card_width = width < 700.0f ? width - 48.0f : 560.0f;
        const float card_x = (width - card_width) * 0.5f;
        const float card_y = height * 0.22f;
        if (strcmp(app->auth_state, "authorizationStateWaitPhoneNumber") == 0 &&
            x >= card_x + 32.0f && x < card_x + card_width - 32.0f &&
            y >= card_y + (float)AUTH_QR_Y &&
            y < card_y + (float)AUTH_QR_Y + (float)AUTH_QR_HEIGHT) {
            handle_key(app, SDLK_Q);
            return;
        }
        if (x >= card_x + card_width - 150.0f && x < card_x + card_width - 32.0f &&
            y >= card_y + (float)AUTH_CONTINUE_Y &&
            y < card_y + (float)AUTH_CONTINUE_Y + (float)AUTH_CONTINUE_HEIGHT) {
            send_auth_input(app);
        }
        return;
    }

    const float sidebar = fminf(380.0f, fmaxf(280.0f, width * 0.29f));
    if (app->active_chat_id != 0 && x >= width - 132.0f && y >= 14.0f && y < 56.0f) {
        app->message_search_open = true;
        app->message_search_focused = true;
        return;
    }
    if (app->active_chat_id != 0 && app->message_scroll > 0U &&
        x >= width - 190.0f && x < width - 24.0f &&
        y >= height - 156.0f && y < height - 118.0f) {
        app->message_scroll = 0U;
        Chat *chat = find_chat(app, app->active_chat_id);
        if (chat != NULL && app->message_count > 0U)
            mark_message_viewed(app, app->active_chat_id, app->messages[app->message_count - 1U].id);
        return;
    }
    if (x < sidebar && y >= 72.0f && y < 104.0f) {
        if (x < 96.0f) app->show_archive = false;
        else if (x < 190.0f) app->show_archive = true;
        app->selected_chat = 0U;
        sort_chats(app);
        request_more_chats(app, app->show_archive);
        return;
    }
    if (x < sidebar && y >= (float)CHAT_LIST_Y) {
        const size_t visible = height > (float)CHAT_LIST_Y + 48.0f
            ? (size_t)((height - (float)CHAT_LIST_Y - 48.0f) / 72.0f) : 1U;
        const size_t start = app->selected_chat >= visible
            ? app->selected_chat - visible + 1U : 0U;
        const size_t row = (size_t)((y - (float)CHAT_LIST_Y) / 72.0f);
        const size_t filtered_index = start + row;
        if (row < visible && filtered_index < filtered_chat_count(app)) {
            app->selected_chat = filtered_index;
            app->search_focused = false;
            if (app->forwarding) {
                const size_t destination = filtered_chat_index(app, filtered_index);
                if (destination < app->chat_count) forward_message_to_chat(app, app->chats[destination].id);
                return;
            }
            open_selected_chat(app);
            return;
        }
    }

    if (app->active_chat_id != 0 && y >= height - 84.0f && y < height - 28.0f &&
        x >= sidebar + 20.0f && x < sidebar + 92.0f) {
        open_file_dialog(app, 1);
        return;
    }
    if (app->active_chat_id != 0 && y >= height - 84.0f && y < height - 28.0f &&
        x >= sidebar + 92.0f && x < sidebar + 160.0f) {
        open_file_dialog(app, 2);
        return;
    }
    if (app->active_chat_id != 0 && x >= width - 324.0f && x < width - 236.0f &&
        y >= 14.0f && y < 56.0f) {
        move_active_chat_archive(app);
        return;
    }
    if (app->active_chat_id != 0 && x >= width - 226.0f && x < width - 138.0f &&
        y >= 14.0f && y < 56.0f) {
        toggle_active_chat_pin(app);
        return;
    }
    if (app->active_chat_id != 0 && y >= height - 84.0f && y < height - 28.0f &&
        x >= width - 116.0f && x < width - 32.0f) {
        send_text_message(app);
    }
}

static void app_run(App *app)
{
    while (app->running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) app->running = false;
            else if (event.type == app->file_event_type) {
                send_media_file(app, event.user.data1,
                    (int)(intptr_t)event.user.data2, app->file_send_chat_id,
                    app->file_send_caption);
                SDL_free(event.user.data1);
            }
            else if (event.type == SDL_EVENT_TEXT_INPUT) {
                const bool is_q = strcmp(event.text.text, "q") == 0 ||
                                  strcmp(event.text.text, "Q") == 0;
                if (app->message_search_focused) {
                    const size_t used = strlen(app->message_query);
                    const size_t incoming = strlen(event.text.text);
                    if (used + incoming < sizeof(app->message_query))
                        memcpy(app->message_query + used, event.text.text, incoming + 1U);
                } else if (app->search_focused) {
                    const size_t used = strlen(app->search);
                    const size_t incoming = strlen(event.text.text);
                    if (used + incoming < sizeof(app->search))
                        memcpy(app->search + used, event.text.text, incoming + 1U);
                } else if (!app->ignore_q_text || !is_q) {
                    append_input(app, event.text.text);
                    remember_active_draft(app, false);
                }
                app->ignore_q_text = false;
            }
            else if (event.type == SDL_EVENT_KEY_DOWN) handle_key(app, event.key.key);
            else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN)
                handle_mouse_button(app, &event.button);
            else if (event.type == SDL_EVENT_MOUSE_WHEEL && app->active_chat_id != 0) {
                if (event.wheel.y > 0.0f) {
                    app->message_scroll += 3U;
                    if (app->message_scroll >= app->message_count) app->message_scroll = app->message_count;
                    if (app->message_scroll + 3U >= app->message_count) request_older_history(app);
                } else if (event.wheel.y < 0.0f) {
                    app->message_scroll = app->message_scroll > 3U ? app->message_scroll - 3U : 0U;
                }
            }
        }
        process_td_events(app);
        if (app->drafts_dirty && SDL_GetTicks() - app->draft_save_tick > 1000U) {
            save_drafts(app);
            app->draft_save_tick = SDL_GetTicks();
        }
        render(app);
        SDL_Delay(8U);
    }
}

static void app_destroy(App *app)
{
    remember_active_draft(app, true);
    if (app->td != NULL) td_client_stop(app->td);
    for (size_t i = 0U; i < app->message_count; ++i) {
        if (app->messages[i].photo != NULL) SDL_DestroyTexture(app->messages[i].photo);
    }
    if (app->qr_code != NULL) QRcode_free(app->qr_code);
    if (app->viewer_texture != NULL) app->viewer_texture = NULL;
    if (app->font != NULL) TTF_CloseFont(app->font);
    if (app->font_small != NULL) TTF_CloseFont(app->font_small);
    if (app->font_title != NULL) TTF_CloseFont(app->font_title);
    if (app->renderer != NULL) SDL_DestroyRenderer(app->renderer);
    if (app->window != NULL) SDL_DestroyWindow(app->window);
    TTF_Quit();
    SDL_Quit();
}

int main(void)
{
    App *app = calloc(1U, sizeof(*app));
    if (app == NULL) return 1;
    if (!app_init(app)) {
        app_destroy(app);
        free(app);
        return 1;
    }
    app_run(app);
    app_destroy(app);
    free(app);
    return 0;
}
