#include "state.h"
#include "layout.h"
#include "media.h"
#include "requests.h"
#include "threads.h"

static bool chat_matches(const App *app, const Chat *chat);
static const JsonValue *message_media_file(const JsonValue *content);
static void request_photo(App *app, Message *message, const JsonValue *file);
static int base64_value(char c);
static void decode_waveform(Message *message, const char *encoded);
static size_t decode_base64(const char *encoded, uint8_t *out, size_t capacity);
static void parse_mini(Message *message, const JsonValue *mini);
static bool drawable_thumbnail(const JsonValue *thumbnail);
static void parse_media_details(Message *message, const JsonValue *content, const char *type);
static const char *formatted_or_plain(const JsonValue *value);
static void parse_forward_origin(App *app, Message *message, const JsonValue *info);

void copy_text(char *destination, size_t capacity, const char *source)
{
    if (capacity == 0U) return;
    if (source == NULL) source = "";
    size_t length = SDL_strnlen(source, capacity);
    if (length == capacity) {
        --length;
        while (length > 0U && ((unsigned char)source[length] & 0xC0U) == 0x80U) --length;
    }
    memmove(destination, source, length);
    destination[length] = '\0';
}

void set_message_scroll(App *app, size_t scroll)
{
    app->message_scroll = scroll;
    app->message_offset = 0.0f;
    app->scroll_pending = 0.0f;
    app->scroll_velocity = 0.0f;
}

bool messages_at_bottom(const App *app)
{
    return app->message_scroll == 0U && app->message_offset < 1.0f;
}

uint64_t app_ticks(void)
{
    return SDL_GetTicks();
}

int64_t app_now(const App *app)
{
    return app->fixed_now > 0 ? app->fixed_now : (int64_t)time(NULL);
}

bool json_true(const JsonValue *value)
{
    return value != NULL && value->type == JSON_BOOL && value->text != NULL &&
           strcmp(value->text, "true") == 0;
}

void sort_chats(App *app)
{
    for (size_t i = 1U; i < app->chat_count; ++i) {
        Chat value = app->chats[i];
        int64_t value_order = 0;
        bool value_pinned = false;
        (void)chat_in_current_list(app, &value, &value_order, &value_pinned);
        size_t j = i;
        while (j > 0U) {
            const Chat *previous = &app->chats[j - 1U];
            int64_t previous_order = 0;
            bool previous_pinned = false;
            (void)chat_in_current_list(app, previous, &previous_order, &previous_pinned);
            if (previous_pinned != value_pinned) {
                if (previous_pinned) break;
            } else if (previous_order != value_order) {
                if (previous_order > value_order) break;
            } else if (value_order == 0 && previous->last_message_date != value.last_message_date) {
                if (previous->last_message_date > value.last_message_date) break;
            } else if (previous->id > value.id) break;
            app->chats[j] = app->chats[j - 1U];
            --j;
        }
        app->chats[j] = value;
    }
}

void load_drafts(App *app)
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

void save_drafts(App *app)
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
        Chat *chat = &app->chats[i];
        if (chat->draft[0] == '\0') continue;
        fprintf(file, "%lld\t", (long long)chat->id);
        for (const unsigned char *p = (const unsigned char *)chat->draft; *p != 0U; ++p)
            fprintf(file, "%02x", (unsigned)*p);
        fputc('\n', file);
    }
    if (fclose(file) == 0) app->drafts_dirty = false;
}

typedef struct SettingField {
    const char *key;
    int *value;
    int low;
    int high;
} SettingField;

enum { MAX_SETTING_FIELDS = 32 };

static size_t setting_fields(App *app, SettingField *fields)
{
    size_t count = 0U;
    fields[count++] = (SettingField){"storage_limit_mb", &app->storage_limit_mb, 0, 1 << 30};
    fields[count++] = (SettingField){"storage_max_age_days", &app->storage_max_age_days, 0, 3650};
    fields[count++] = (SettingField){"save_folder", &app->save_folder, 0, 5};
    fields[count++] = (SettingField){"video_volume", &app->video_volume, 0, 100};
    fields[count++] = (SettingField){"preview_before_send", &app->preview_before_send, 0, 1};
    static const char *const events[NOTIFY_EVENTS] = {
        "notify_mentions", "notify_reactions", "notify_pins", "notify_calls", "notify_new_chats", "notify_added"
    };
    for (size_t i = 0U; i < NOTIFY_EVENTS; ++i) fields[count++] = (SettingField){events[i], &app->notify_events[i], 0, 1};
    return count;
}

/* The first line is the format of 0.9; everything newer is key=value, and unknown keys are ignored. */
void load_settings(App *app)
{
    FILE *file = fopen(app->settings_path, "rb");
    if (file == NULL) return;
    int compact = 0;
    int scale = 1;
    int reduced = 0;
    int toasts = 1;
    int sound = 1;
    int cache = 0;
    char line[128];
    const int found = fgets(line, sizeof(line), file) != NULL
        ? sscanf(line, "%d %d %d %d %d %d", &compact, &scale, &reduced, &toasts, &sound, &cache) : 0;
    if (found >= 3) {
        app->compact_rows = compact != 0;
        app->font_scale_index = scale >= 0 && scale <= 2 ? scale : 1;
        app->reduced_motion = reduced != 0;
    }
    if (found >= 6) app->notify_toasts = toasts != 0;
    SettingField fields[MAX_SETTING_FIELDS];
    const size_t count = setting_fields(app, fields);
    bool current = false;
    while (fgets(line, sizeof(line), file) != NULL) {
        char *equals = strchr(line, '=');
        if (equals == NULL) continue;
        *equals = '\0';
        const int value = (int)strtol(equals + 1, NULL, 10);
        current = true;
        if (performance_read(&app->performance, line, value)) continue;
        for (size_t i = 0U; i < count; ++i)
            if (strcmp(line, fields[i].key) == 0 && value >= fields[i].low && value <= fields[i].high) *fields[i].value = value;
    }
    fclose(file);
    /* Sound used to be off unless turned on, so an old file's "off" wasn't a choice. */
    app->notify_sound = current ? sound != 0 : true;
    if (!current && cache >= 32 && cache <= 512) {
        app->performance.preset = PRESET_CUSTOM;
        app->performance.cache_mb = cache;
    }
}

void save_settings(App *app)
{
    if (app->settings_path[0] == '\0') return;
    FILE *file = fopen(app->settings_path, "wb");
    if (file == NULL) return;
    fprintf(file, "%d %d %d %d %d %d\n", app->compact_rows ? 1 : 0,
            app->font_scale_index, app->reduced_motion ? 1 : 0, app->notify_toasts ? 1 : 0,
            app->notify_sound ? 1 : 0, app->performance.cache_mb);
    performance_write(&app->performance, file);
    SettingField fields[MAX_SETTING_FIELDS];
    const size_t count = setting_fields(app, fields);
    for (size_t i = 0U; i < count; ++i) fprintf(file, "%s=%d\n", fields[i].key, *fields[i].value);
    fclose(file);
}

int64_t stored_reading_position(const App *app, int64_t chat_id)
{
    for (size_t i = 0U; i < app->reading_position_count; ++i)
        if (app->reading_positions[i].chat_id == chat_id) return app->reading_positions[i].message_id;
    return 0;
}

void store_reading_position(App *app, int64_t chat_id, int64_t message_id)
{
    if (chat_id == 0) return;
    size_t found = app->reading_position_count;
    for (size_t i = 0U; i < app->reading_position_count; ++i)
        if (app->reading_positions[i].chat_id == chat_id) found = i;
    if (found < app->reading_position_count) {
        if (app->reading_positions[found].message_id == message_id) return;
        memmove(&app->reading_positions[found], &app->reading_positions[found + 1U],
                (app->reading_position_count - found - 1U) * sizeof(app->reading_positions[0]));
        --app->reading_position_count;
    } else if (message_id == 0) return;
    if (message_id != 0) {
        if (app->reading_position_count == MAX_READING_POSITIONS) {
            memmove(&app->reading_positions[0], &app->reading_positions[1],
                    (MAX_READING_POSITIONS - 1U) * sizeof(app->reading_positions[0]));
            --app->reading_position_count;
        }
        app->reading_positions[app->reading_position_count++] = (ReadingPosition){chat_id, message_id};
    }
    app->positions_dirty = true;
}

void load_reading_positions(App *app)
{
    FILE *file = fopen(app->positions_path, "rb");
    if (file == NULL) return;
    long long chat_id = 0;
    long long message_id = 0;
    while (app->reading_position_count < MAX_READING_POSITIONS &&
           fscanf(file, "%lld %lld", &chat_id, &message_id) == 2) {
        if (chat_id == 0 || message_id == 0) continue;
        app->reading_positions[app->reading_position_count++] = (ReadingPosition){(int64_t)chat_id, (int64_t)message_id};
    }
    fclose(file);
}

void save_reading_positions(App *app)
{
    if (!app->positions_dirty || app->positions_path[0] == '\0') return;
    FILE *file = fopen(app->positions_path, "wb");
    if (file == NULL) return;
    for (size_t i = 0U; i < app->reading_position_count; ++i)
        fprintf(file, "%lld %lld\n", (long long)app->reading_positions[i].chat_id,
                (long long)app->reading_positions[i].message_id);
    if (fclose(file) == 0) app->positions_dirty = false;
}

void remember_reading_position(App *app)
{
    if (app->active_chat_id == 0 || app->message_count == 0U) return;
    const int64_t focused = app->messages[focused_message_index(app)].id;
    const bool at_bottom = app->history_at_newest && messages_at_bottom(app) &&
                           focused == app->messages[app->message_count - 1U].id;
    store_reading_position(app, app->active_chat_id, at_bottom ? 0 : focused);
}

void remember_active_draft(App *app, bool flush)
{
    if (app->thread_kind != THREAD_NONE) {
        remember_thread_draft(app);
        if (flush) save_drafts(app);
        return;
    }
    Chat *chat = find_chat(app, app->active_chat_id);
    if (chat != NULL && strcmp(chat->draft, app->input) != 0) {
        copy_text(chat->draft, sizeof(chat->draft), app->input);
        app->drafts_dirty = true;
    }
    if (flush) save_drafts(app);
}

Chat *find_chat(App *app, int64_t id)
{
    for (size_t i = 0U; i < app->chat_count; ++i) {
        if (app->chats[i].id == id) return &app->chats[i];
    }
    return NULL;
}

Chat *ensure_chat(App *app, int64_t id)
{
    if (id == 0) return NULL;
    Chat *chat = find_chat(app, id);
    if (chat) return chat;
    if (app->chat_count >= MAX_CHATS) return NULL;
    chat = &app->chats[app->chat_count++];
    memset(chat, 0, sizeof(*chat));
    chat->id = id;
    return chat;
}

static void set_folder_position(Chat *chat, int folder_id, int64_t order, bool pinned)
{
    if (folder_id == 0) return;
    for (size_t i = 0U; i < chat->folder_count; ++i) {
        if (chat->folders[i].id != folder_id) continue;
        if (order == 0) chat->folders[i] = chat->folders[--chat->folder_count];
        else chat->folders[i] = (ChatFolderPosition){folder_id, order, pinned};
        return;
    }
    if (order != 0 && chat->folder_count < MAX_FOLDERS)
        chat->folders[chat->folder_count++] = (ChatFolderPosition){folder_id, order, pinned};
}

void apply_membership(Chat *chat, const JsonValue *list, bool member)
{
    const char *type = json_string(json_get(list, "@type"));
    if (!type) return;
    if (strcmp(type, "chatListMain") == 0) chat->main_member = member;
    else if (strcmp(type, "chatListArchive") == 0) chat->archive_member = member;
    else if (strcmp(type, "chatListFolder") == 0) {
        const int folder_id = (int)json_integer(json_get(list, "chat_folder_id"), 0);
        bool present = false;
        for (size_t i = 0U; i < chat->folder_count; ++i) present = present || chat->folders[i].id == folder_id;
        if (!member) set_folder_position(chat, folder_id, 0, false);
        else if (!present) set_folder_position(chat, folder_id, 1, false);
    }
}

bool chat_in_current_list(const App *app, const Chat *chat, int64_t *order, bool *pinned)
{
    *order = 0;
    *pinned = false;
    if (app->show_archive) {
        *order = chat->archive_order;
        *pinned = chat->archive_pinned;
        return chat->archive_member;
    }
    if (app->active_folder_id != 0) {
        for (size_t i = 0U; i < chat->folder_count; ++i) {
            if (chat->folders[i].id != app->active_folder_id) continue;
            *order = chat->folders[i].order;
            *pinned = chat->folders[i].pinned;
            return true;
        }
        return false;
    }
    *order = chat->main_order;
    *pinned = chat->main_pinned;
    return chat->main_member && !chat->archive_member;
}

bool chat_muted(const App *app, const Chat *chat)
{
    if (!chat->mute_default) return chat->mute_for > 0;
    const size_t scope = chat->private_user_id != 0 ? 0U : (chat->is_channel ? 2U : 1U);
    return app->scope_mute_for[scope] > 0;
}

void apply_notification_settings(Chat *chat, const JsonValue *settings)
{
    if (settings == NULL) return;
    chat->mute_default = json_true(json_get(settings, "use_default_mute_for"));
    chat->mute_for = (int)json_integer(json_get(settings, "mute_for"), 0);
}

void apply_position(Chat *chat, const JsonValue *position)
{
    const JsonValue *list = json_get(position, "list");
    const char *type = json_string(json_get(list, "@type"));
    if (!type) return;
    const int64_t order = json_integer(json_get(position, "order"), 0);
    if (strcmp(type, "chatListFolder") == 0) {
        set_folder_position(chat, (int)json_integer(json_get(list, "chat_folder_id"), 0), order,
                            order != 0 && json_true(json_get(position, "is_pinned")));
        return;
    }
    if (strcmp(type, "chatListMain") == 0) {
        chat->main_order = order;
        chat->main_pinned = order != 0 && json_true(json_get(position, "is_pinned"));
    } else if (strcmp(type, "chatListArchive") == 0) {
        chat->archive_order = order;
        chat->archive_pinned = order != 0 && json_true(json_get(position, "is_pinned"));
    }
    if (order == 0) apply_membership(chat, list, false);
    else if (!chat->membership_explicit) apply_membership(chat, list, true);
    chat->membership_known = true;
}

void replace_positions(Chat *chat, const JsonValue *positions)
{
    if (!positions || positions->type != JSON_ARRAY) return;
    chat->main_order = chat->archive_order = 0;
    chat->main_pinned = chat->archive_pinned = false;
    chat->folder_count = 0U;
    if (!chat->membership_explicit) {
        chat->main_member = chat->archive_member = false;
        chat->membership_known = true;
    }
    for (size_t i = 0U; i < json_count(positions); ++i) apply_position(chat, json_at(positions, i));
}

void replace_memberships(Chat *chat, const JsonValue *lists)
{
    if (!lists || lists->type != JSON_ARRAY) return;
    chat->membership_explicit = chat->membership_known = true;
    chat->main_member = chat->archive_member = false;
    for (size_t i = 0U; i < json_count(lists); ++i) apply_membership(chat, json_at(lists, i), true);
}

Chat *upsert_chat(App *app, const JsonValue *object)
{
    const int64_t id = json_integer(json_get(object, "id"), 0);
    Chat *chat = ensure_chat(app, id);
    if (!chat) return NULL;
    const char *title = json_string(json_get(object, "title"));
    if (title != NULL) copy_text(chat->title, sizeof(chat->title), title);
    const JsonValue *chat_type = json_get(object, "type");
    const char *chat_type_name = json_string(json_get(chat_type, "@type"));
    if (chat_type_name != NULL && strcmp(chat_type_name, "chatTypePrivate") == 0) {
        chat->private_user_id = json_integer(json_get(chat_type, "user_id"), 0);
        if (app->my_user_id != 0 && chat->private_user_id == app->my_user_id)
            copy_text(chat->title, sizeof(chat->title), "Saved Messages");
    } else if (chat_type_name != NULL && strcmp(chat_type_name, "chatTypeBasicGroup") == 0) {
        chat->is_group = true;
        chat->basic_group_id = json_integer(json_get(chat_type, "basic_group_id"), 0);
    } else if (chat_type_name != NULL && strcmp(chat_type_name, "chatTypeSupergroup") == 0) {
        chat->supergroup_id = json_integer(json_get(chat_type, "supergroup_id"), 0);
        chat->is_channel = json_true(json_get(chat_type, "is_channel"));
        chat->is_group = !chat->is_channel;
    }
    const JsonValue *small_photo = json_get(json_get(object, "photo"), "small");
    chat->photo_file_id = (int)json_integer(json_get(small_photo, "id"), 0);
    if (small_photo != NULL) media_file_update(app, small_photo);
    chat->unread_count = (int)json_integer(json_get(object, "unread_count"), chat->unread_count);
    chat->last_read_outbox_message_id = json_integer(json_get(object, "last_read_outbox_message_id"),
                                                     chat->last_read_outbox_message_id);
    chat->last_read_inbox_message_id = json_integer(json_get(object, "last_read_inbox_message_id"),
                                                    chat->last_read_inbox_message_id);
    apply_notification_settings(chat, json_get(object, "notification_settings"));
    replace_memberships(chat, json_get(object, "chat_lists"));
    replace_positions(chat, json_get(object, "positions"));
    for (size_t i = 0U; i < app->draft_count; ++i) {
        if (app->drafts[i].chat_id == id) {
            copy_text(chat->draft, sizeof(chat->draft), app->drafts[i].text);
            break;
        }
    }
    return chat;
}

bool contains_casefold(const char *text, const char *query)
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
    if (chat->title[0] == '\0' || (app->my_user_id != 0 && chat->private_user_id == app->my_user_id)) return false;
    int64_t order = 0;
    bool pinned = false;
    const bool in_list = chat_in_current_list(app, chat, &order, &pinned);
    return in_list && (contains_casefold(chat->title, app->search) ||
                       contains_casefold(chat->preview, app->search));
}

size_t filtered_chat_count(const App *app)
{
    size_t count = 0U;
    for (size_t i = 0U; i < app->chat_count; ++i) if (chat_matches(app, &app->chats[i])) ++count;
    return count;
}

size_t filtered_chat_index(const App *app, size_t filtered_index)
{
    size_t count = 0U;
    for (size_t i = 0U; i < app->chat_count; ++i) {
        if (!chat_matches(app, &app->chats[i])) continue;
        if (count == filtered_index) return i;
        ++count;
    }
    return app->chat_count;
}

static bool public_row_visible(const App *app, size_t index)
{
    const int64_t id = app->public_results[index];
    for (size_t i = 0U; i < app->chat_count; ++i) {
        const Chat *chat = &app->chats[i];
        if (chat->id != id) continue;
        return chat->title[0] != '\0' && !chat_matches(app, chat);
    }
    return false;
}

static size_t chat_index_of(const App *app, int64_t id)
{
    for (size_t i = 0U; i < app->chat_count; ++i) if (app->chats[i].id == id) return i;
    return app->chat_count;
}

size_t chat_row_count(const App *app)
{
    size_t count = filtered_chat_count(app);
    if (app->search[0] == '\0') return count;
    for (size_t i = 0U; i < app->public_count; ++i) if (public_row_visible(app, i)) ++count;
    return count + app->found_count;
}

bool chat_row_at(const App *app, size_t row, ChatRow *out)
{
    memset(out, 0, sizeof(*out));
    const size_t local = filtered_chat_count(app);
    if (row < local) {
        out->kind = CHAT_ROW_LOCAL;
        out->chat_index = filtered_chat_index(app, row);
        if (out->chat_index >= app->chat_count) return false;
        out->chat_id = app->chats[out->chat_index].id;
        return true;
    }
    if (app->search[0] == '\0') return false;
    row -= local;
    for (size_t i = 0U; i < app->public_count; ++i) {
        if (!public_row_visible(app, i)) continue;
        if (row-- == 0U) {
            out->kind = CHAT_ROW_PUBLIC;
            out->chat_id = app->public_results[i];
            out->chat_index = chat_index_of(app, out->chat_id);
            return true;
        }
    }
    if (row >= app->found_count) return false;
    out->kind = CHAT_ROW_MESSAGE;
    out->found_index = row;
    out->chat_id = app->found_messages[row].chat_id;
    out->chat_index = chat_index_of(app, out->chat_id);
    return true;
}

User *find_user(App *app, int64_t id)
{
    for (size_t i = 0U; i < app->user_count; ++i) {
        if (app->users[i].id == id) return &app->users[i];
    }
    return NULL;
}

User *upsert_user(App *app, const JsonValue *object)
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
    const JsonValue *small_photo = json_get(json_get(object, "profile_photo"), "small");
    user->photo_file_id = (int)json_integer(json_get(small_photo, "id"), 0);
    if (small_photo != NULL) media_file_update(app, small_photo);
    return user;
}

void request_user_profile(App *app, int64_t id)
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

void refresh_message_senders(App *app, int64_t user_id, const char *name)
{
    for (size_t i = 0U; i < app->message_count; ++i) {
        if (app->messages[i].sender_user_id == user_id)
            copy_text(app->messages[i].sender, sizeof(app->messages[i].sender), name);
        if (app->messages[i].reply_user_id == user_id)
            copy_text(app->messages[i].reply_sender, sizeof(app->messages[i].reply_sender), name);
        if (app->messages[i].forward_user_id == user_id)
            copy_text(app->messages[i].forward_from, sizeof(app->messages[i].forward_from), name);
    }
}

void set_message_reactions(Message *message, const JsonValue *reactions)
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

Message *find_message(App *app, int64_t chat_id, int64_t message_id)
{
    if (chat_id != app->active_chat_id) return NULL;
    for (size_t i = 0U; i < app->message_count; ++i) {
        if (app->messages[i].id == message_id) return &app->messages[i];
    }
    return NULL;
}

const char *user_display_name(App *app, int64_t user_id)
{
    if (user_id == 0) return "someone";
    User *user = find_user(app, user_id);
    if (user != NULL && user->name[0] != '\0') return user->name;
    request_user_profile(app, user_id);
    return "someone";
}

static const char *formatted_or_plain(const JsonValue *value)
{
    if (value == NULL) return "";
    if (value->type == JSON_STRING) return json_string(value);
    const char *text = json_string(json_get(value, "text"));
    return text != NULL ? text : "";
}

static void parse_forward_origin(App *app, Message *message, const JsonValue *info)
{
    const JsonValue *origin = json_get(info, "origin");
    const char *type = json_string(json_get(origin, "@type"));
    if (type == NULL) return;
    if (strcmp(type, "messageOriginUser") == 0) {
        message->forward_user_id = json_integer(json_get(origin, "sender_user_id"), 0);
        copy_text(message->forward_from, sizeof(message->forward_from), user_display_name(app, message->forward_user_id));
    } else if (strcmp(type, "messageOriginHiddenUser") == 0) {
        copy_text(message->forward_from, sizeof(message->forward_from), json_string(json_get(origin, "sender_name")));
    } else {
        const int64_t chat_id = json_integer(json_get(origin, strcmp(type, "messageOriginChannel") == 0 ? "chat_id" : "sender_chat_id"), 0);
        const Chat *chat = find_chat(app, chat_id);
        message->forward_message_id = json_integer(json_get(origin, "message_id"), 0);
        if (message->forward_message_id != 0) message->forward_chat_id = chat_id;
        copy_text(message->forward_from, sizeof(message->forward_from),
                  chat != NULL && chat->title[0] ? chat->title : "a channel");
    }
    const JsonValue *source = json_get(info, "source");
    if (message->forward_chat_id == 0 && json_integer(json_get(source, "message_id"), 0) != 0) {
        message->forward_chat_id = json_integer(json_get(source, "chat_id"), 0);
        message->forward_message_id = json_integer(json_get(source, "message_id"), 0);
    }
    if (message->forward_from[0] == '\0') copy_text(message->forward_from, sizeof(message->forward_from), "someone");
}

bool service_text(App *app, const JsonValue *content, const char *sender, bool outgoing, char *out, size_t capacity)
{
    const char *type = json_string(json_get(content, "@type"));
    if (type == NULL) return false;
    if (sender == NULL || sender[0] == '\0') sender = "Someone";
    if (strcmp(type, "messageChatAddMembers") == 0) {
        const JsonValue *members = json_get(content, "member_user_ids");
        const size_t count = json_count(members);
        if (count == 1U) {
            const char *name = user_display_name(app, json_integer(json_at(members, 0U), 0));
            if (strcmp(name, sender) == 0) snprintf(out, capacity, "%s joined the group", sender);
            else snprintf(out, capacity, "%s added %s", sender, name);
        } else {
            size_t used = (size_t)snprintf(out, capacity, "%s added ", sender);
            for (size_t i = 0U; i < count && used < capacity; ++i) {
                used += (size_t)snprintf(out + used, capacity - used, "%s%s", i == 0U ? "" : (i + 1U == count ? " and " : ", "),
                                         user_display_name(app, json_integer(json_at(members, i), 0)));
            }
        }
    } else if (strcmp(type, "messageChatJoinByLink") == 0) snprintf(out, capacity, "%s joined via invite link", sender);
    else if (strcmp(type, "messageChatJoinByRequest") == 0) snprintf(out, capacity, "%s joined the group", sender);
    else if (strcmp(type, "messageChatDeleteMember") == 0) {
        const char *name = user_display_name(app, json_integer(json_get(content, "user_id"), 0));
        if (strcmp(name, sender) == 0) snprintf(out, capacity, "%s left the group", sender);
        else snprintf(out, capacity, "%s removed %s", sender, name);
    } else if (strcmp(type, "messageChatChangeTitle") == 0)
        snprintf(out, capacity, "%s changed the title to \xE2\x80\x9C%s\xE2\x80\x9D", sender, json_string(json_get(content, "title")));
    else if (strcmp(type, "messageChatChangePhoto") == 0) snprintf(out, capacity, "%s changed the group photo", sender);
    else if (strcmp(type, "messageChatDeletePhoto") == 0) snprintf(out, capacity, "%s removed the group photo", sender);
    else if (strcmp(type, "messagePinMessage") == 0) snprintf(out, capacity, "%s pinned a message", sender);
    else if (strcmp(type, "messageBasicGroupChatCreate") == 0 || strcmp(type, "messageSupergroupChatCreate") == 0)
        snprintf(out, capacity, "%s created \xE2\x80\x9C%s\xE2\x80\x9D", sender, json_string(json_get(content, "title")));
    else if (strcmp(type, "messageChatUpgradeTo") == 0 || strcmp(type, "messageChatUpgradeFrom") == 0)
        snprintf(out, capacity, "The group was upgraded to a supergroup");
    else if (strcmp(type, "messageContactRegistered") == 0) snprintf(out, capacity, "%s joined Telegram", sender);
    else if (strcmp(type, "messageScreenshotTaken") == 0) snprintf(out, capacity, "%s took a screenshot", sender);
    else if (strcmp(type, "messageChatSetTheme") == 0 || strcmp(type, "messageChatSetBackground") == 0)
        snprintf(out, capacity, "%s changed the chat theme", sender);
    else if (strcmp(type, "messageForumTopicCreated") == 0)
        snprintf(out, capacity, "%s created the topic \xE2\x80\x9C%s\xE2\x80\x9D", sender, json_string(json_get(content, "name")));
    else if (strcmp(type, "messageVideoChatStarted") == 0) snprintf(out, capacity, "%s started a video chat", sender);
    else if (strcmp(type, "messageVideoChatEnded") == 0) snprintf(out, capacity, "Video chat ended");
    else if (strcmp(type, "messageChatSetMessageAutoDeleteTime") == 0) {
        const int64_t seconds = json_integer(json_get(content, "message_auto_delete_time"), 0);
        if (seconds <= 0) snprintf(out, capacity, "%s turned off auto-delete", sender);
        else if (seconds % 86400 == 0) snprintf(out, capacity, "%s set messages to auto-delete after %lld days", sender, (long long)(seconds / 86400));
        else snprintf(out, capacity, "%s set messages to auto-delete after %lld hours", sender, (long long)(seconds / 3600));
    } else if (strcmp(type, "messageCall") == 0) {
        const char *reason = json_string(json_get(json_get(content, "discard_reason"), "@type"));
        const int64_t duration = json_integer(json_get(content, "duration"), 0);
        const char *kind = json_true(json_get(content, "is_video")) ? "video call" : "call";
        if (reason != NULL && strcmp(reason, "callDiscardReasonMissed") == 0)
            snprintf(out, capacity, outgoing ? "Cancelled %s" : "Missed %s", kind);
        else if (reason != NULL && strcmp(reason, "callDiscardReasonDeclined") == 0)
            snprintf(out, capacity, "Declined %s", kind);
        else snprintf(out, capacity, "%s %s \xC2\xB7 %lld:%02lld", outgoing ? "Outgoing" : "Incoming", kind,
                      (long long)(duration / 60), (long long)(duration % 60));
    } else return false;
    return true;
}

bool content_summary(const JsonValue *content, char *out, size_t capacity)
{
    const char *type = json_string(json_get(content, "@type"));
    if (type == NULL) return false;
    if (strcmp(type, "messagePoll") == 0)
        snprintf(out, capacity, "\xF0\x9F\x93\x8A %s", formatted_or_plain(json_get(json_get(content, "poll"), "question")));
    else if (strcmp(type, "messageLocation") == 0) snprintf(out, capacity, "\xF0\x9F\x93\x8D Location");
    else if (strcmp(type, "messageVenue") == 0)
        snprintf(out, capacity, "\xF0\x9F\x93\x8D %s", json_string(json_get(json_get(content, "venue"), "title")));
    else if (strcmp(type, "messageContact") == 0) {
        const JsonValue *contact = json_get(content, "contact");
        snprintf(out, capacity, "\xF0\x9F\x91\xA4 %s %s %s", json_string(json_get(contact, "first_name")),
                 json_string(json_get(contact, "last_name")), json_string(json_get(contact, "phone_number")));
    } else if (strcmp(type, "messageDice") == 0)
        snprintf(out, capacity, "%s %lld", json_string(json_get(content, "emoji")), (long long)json_integer(json_get(content, "value"), 0));
    else if (strcmp(type, "messageGame") == 0)
        snprintf(out, capacity, "\xF0\x9F\x8E\xAE %s", json_string(json_get(json_get(content, "game"), "title")));
    else if (strcmp(type, "messageStory") == 0) snprintf(out, capacity, "Story");
    else if (strcmp(type, "messageInvoice") == 0) snprintf(out, capacity, "Invoice");
    else if (strcmp(type, "messageExpiredPhoto") == 0) snprintf(out, capacity, "Photo has expired");
    else if (strcmp(type, "messageExpiredVideo") == 0) snprintf(out, capacity, "Video has expired");
    else if (strcmp(type, "messageUnsupported") == 0) snprintf(out, capacity, "This message is not supported by TinyTG yet");
    else return false;
    return true;
}

void message_preview_text(App *app, const JsonValue *message, char *out, size_t capacity)
{
    const JsonValue *content = json_get(message, "content");
    char sender[96] = "";
    const JsonValue *sender_id = json_get(message, "sender_id");
    const int64_t user_id = json_integer(json_get(sender_id, "user_id"), 0);
    if (user_id != 0) copy_text(sender, sizeof(sender), user_display_name(app, user_id));
    else {
        const Chat *chat = find_chat(app, json_integer(json_get(sender_id, "chat_id"), 0));
        if (chat != NULL) copy_text(sender, sizeof(sender), chat->title);
    }
    if (service_text(app, content, sender, json_true(json_get(message, "is_outgoing")), out, capacity)) return;
    if (content_summary(content, out, capacity)) return;
    copy_text(out, capacity, message_content_text(content));
}

static size_t utf16_to_byte(const char *text, size_t length, int64_t units)
{
    size_t index = 0U;
    int64_t counted = 0;
    while (index < length && counted < units) {
        const unsigned char lead = (unsigned char)text[index];
        size_t step = 1U;
        if (lead >= 0xF0U) step = 4U;
        else if (lead >= 0xE0U) step = 3U;
        else if (lead >= 0xC0U) step = 2U;
        counted += step == 4U ? 2 : 1;
        index += step;
    }
    return index > length ? length : index;
}

static void add_link(Message *message, TextSpan *span, const char *url)
{
    span->link = -1;
    if (url == NULL || url[0] == '\0' || message->link_count >= MAX_MESSAGE_LINKS) return;
    copy_text(message->links[message->link_count].url, sizeof(message->links[0].url), url);
    span->link = (int8_t)message->link_count++;
}

void apply_text_entities(Message *message, const JsonValue *content)
{
    message->span_count = 0U;
    message->link_count = 0U;
    message->spoiler_revealed = false;
    const char *type = json_string(json_get(content, "@type"));
    if (type == NULL) return;
    const JsonValue *formatted = json_get(content, strcmp(type, "messageText") == 0 ? "text" : "caption");
    const char *source = json_string(json_get(formatted, "text"));
    if (source == NULL || strcmp(source, message->text) != 0) return;
    const size_t length = strlen(message->text);
    const JsonValue *entities = json_get(formatted, "entities");
    for (size_t i = 0U; i < json_count(entities) && message->span_count < MAX_TEXT_SPANS; ++i) {
        const JsonValue *entity = json_at(entities, i);
        const int64_t offset = json_integer(json_get(entity, "offset"), 0);
        const int64_t units = json_integer(json_get(entity, "length"), 0);
        const JsonValue *entity_type = json_get(entity, "type");
        const char *kind = json_string(json_get(entity_type, "@type"));
        if (kind == NULL || units <= 0 || offset < 0) continue;
        const size_t start = utf16_to_byte(message->text, length, offset);
        const size_t end = utf16_to_byte(message->text, length, offset + units);
        if (end <= start || end > UINT16_MAX) continue;
        TextSpan span = {(uint16_t)start, (uint16_t)end, 0U, -1};
        char piece[200];
        const size_t piece_length = SDL_min(end - start, sizeof(piece) - 1U);
        memcpy(piece, message->text + start, piece_length);
        piece[piece_length] = '\0';
        if (strcmp(kind, "textEntityTypeBold") == 0) span.style = STYLE_BOLD;
        else if (strcmp(kind, "textEntityTypeItalic") == 0 || strcmp(kind, "textEntityTypeBlockQuote") == 0 ||
                 strcmp(kind, "textEntityTypeExpandableBlockQuote") == 0) span.style = STYLE_ITALIC;
        else if (strcmp(kind, "textEntityTypeCode") == 0 || strcmp(kind, "textEntityTypePre") == 0 ||
                 strcmp(kind, "textEntityTypePreCode") == 0) span.style = STYLE_CODE;
        else if (strcmp(kind, "textEntityTypeUnderline") == 0) span.style = STYLE_UNDERLINE;
        else if (strcmp(kind, "textEntityTypeStrikethrough") == 0) span.style = STYLE_STRIKE;
        else if (strcmp(kind, "textEntityTypeSpoiler") == 0) span.style = STYLE_SPOILER;
        else if (strcmp(kind, "textEntityTypeUrl") == 0 || strcmp(kind, "textEntityTypeMention") == 0) {
            span.style = STYLE_LINK;
            add_link(message, &span, piece);
        } else if (strcmp(kind, "textEntityTypeTextUrl") == 0) {
            span.style = STYLE_LINK;
            add_link(message, &span, json_string(json_get(entity_type, "url")));
        } else if (strcmp(kind, "textEntityTypeMentionName") == 0) {
            char url[64];
            snprintf(url, sizeof(url), "tg://user?id=%lld", (long long)json_integer(json_get(entity_type, "user_id"), 0));
            span.style = STYLE_LINK;
            add_link(message, &span, url);
        } else if (strcmp(kind, "textEntityTypeEmailAddress") == 0) {
            char url[220];
            snprintf(url, sizeof(url), "mailto:%s", piece);
            span.style = STYLE_LINK;
            add_link(message, &span, url);
        } else continue;
        message->spans[message->span_count++] = span;
    }
}

const char *message_content_text(const JsonValue *content)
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

static const JsonValue *photo_size_file(const JsonValue *content, bool largest)
{
    const JsonValue *sizes = json_get(json_get(content, "photo"), "sizes");
    const JsonValue *best = NULL;
    const JsonValue *card = NULL;
    int64_t best_area = -1;
    int64_t card_area = -1;
    for (size_t i = 0U; i < json_count(sizes); ++i) {
        const JsonValue *size = json_at(sizes, i);
        const int64_t width = json_integer(json_get(size, "width"), 0);
        const int64_t height = json_integer(json_get(size, "height"), 0);
        const int64_t area = width * height;
        if (area > best_area) {
            best = json_get(size, "photo");
            best_area = area;
        }
        if ((width >= 480 || height >= 480) && (card_area < 0 || area < card_area)) {
            card = json_get(size, "photo");
            card_area = area;
        }
    }
    const JsonValue *chosen = largest || card == NULL ? best : card;
    return json_get(chosen, "id") != NULL ? chosen : NULL;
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
        const JsonValue *thumbnail = field != NULL ? json_get(json_get(content, field), "thumbnail") : NULL;
        return drawable_thumbnail(thumbnail) ? json_get(thumbnail, "file") : NULL;
    }
    return photo_size_file(content, false);
}

const char *message_caption(const JsonValue *content)
{
    const char *type = json_string(json_get(content, "@type"));
    if (type == NULL) return NULL;
    static const char *captioned[] = {"messagePhoto", "messageVideo", "messageAnimation", "messageDocument",
                                      "messageAudio", "messageVoiceNote"};
    for (size_t i = 0U; i < sizeof(captioned) / sizeof(captioned[0]); ++i)
        if (strcmp(type, captioned[i]) == 0) return json_string(json_get(json_get(content, "caption"), "text"));
    return NULL;
}

static void request_photo(App *app, Message *message, const JsonValue *file)
{
    if (file == NULL) return;
    message->file_id = (int)json_integer(json_get(file, "id"), 0);
    if (message->file_id > 0) media_file_update(app, file);
}

static int base64_value(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+' || c == '-') return 62;
    if (c == '/' || c == '_') return 63;
    return -1;
}

static size_t decode_base64(const char *encoded, uint8_t *out, size_t capacity)
{
    size_t used = 0U;
    uint32_t bits = 0U;
    int count = 0;
    for (; encoded != NULL && *encoded != '\0'; ++encoded) {
        const int value = base64_value(*encoded);
        if (value < 0) continue;
        bits = (bits << 6) | (uint32_t)value;
        if (++count % 4 == 1) continue;
        if (used == capacity) return 0U;
        out[used++] = (uint8_t)(bits >> (6 - 2 * ((count - 1) % 4)));
    }
    return used;
}

static void parse_mini(Message *message, const JsonValue *mini)
{
    message->mini_size = (uint16_t)decode_base64(json_string(json_get(mini, "data")), message->mini, sizeof(message->mini));
}

/* Some GIF and video thumbnails are videos themselves; those can't be drawn as a picture. */
static bool drawable_thumbnail(const JsonValue *thumbnail)
{
    const char *format = json_string(json_get(json_get(thumbnail, "format"), "@type"));
    return thumbnail != NULL && (format == NULL || strcmp(format, "thumbnailFormatJpeg") == 0 ||
                                 strcmp(format, "thumbnailFormatPng") == 0 || strcmp(format, "thumbnailFormatWebp") == 0);
}

/* H.264 only: every machine can decode it, and old ones often have it in hardware. */
static void parse_video_copies(Message *message, const JsonValue *list)
{
    const JsonValue *copy;
    message->copy_count = 0U;
    for (size_t i = 0U; (copy = json_at(list, i)) != NULL && message->copy_count < MAX_VIDEO_COPIES; ++i) {
        const char *codec = json_string(json_get(copy, "codec"));
        const int file = (int)json_integer(json_get(json_get(copy, "video"), "id"), 0);
        if (codec == NULL || strcmp(codec, "h264") != 0 || file <= 0) continue;
        const int width = (int)json_integer(json_get(copy, "width"), 0);
        const int height = (int)json_integer(json_get(copy, "height"), 0);
        message->copies[message->copy_count++] = (VideoCopy){file, SDL_min(width, height)};
    }
}

static void decode_waveform(Message *message, const char *encoded)
{
    message->waveform_count = 0U;
    if (encoded == NULL) return;
    unsigned char bytes[256];
    size_t byte_count = 0U;
    unsigned buffer = 0U;
    int bits = 0;
    for (const char *p = encoded; *p != '\0' && byte_count < sizeof(bytes); ++p) {
        const int value = base64_value(*p);
        if (value < 0) continue;
        buffer = (buffer << 6) | (unsigned)value;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            bytes[byte_count++] = (unsigned char)((buffer >> bits) & 0xffU);
        }
    }
    const size_t samples = byte_count * 8U / 5U;
    if (samples == 0U) return;
    const size_t buckets = sizeof(message->waveform);
    for (size_t bucket = 0U; bucket < buckets; ++bucket) {
        const size_t first = bucket * samples / buckets;
        size_t last = (bucket + 1U) * samples / buckets;
        if (last <= first) last = first + 1U;
        unsigned peak = 0U;
        for (size_t sample = first; sample < last && sample < samples; ++sample) {
            const size_t bit = sample * 5U;
            const size_t index = bit / 8U;
            unsigned value = bytes[index];
            if (index + 1U < byte_count) value |= (unsigned)bytes[index + 1U] << 8;
            value = (value >> (bit % 8U)) & 31U;
            if (value > peak) peak = value;
        }
        message->waveform[bucket] = (unsigned char)peak;
    }
    message->waveform_count = buckets;
}

static void parse_media_details(Message *message, const JsonValue *content, const char *type)
{
    const JsonValue *media = NULL;
    const JsonValue *file = NULL;
    if (strcmp(type, "messagePhoto") == 0) {
        message->media_kind = MEDIA_PHOTO;
        const JsonValue *sizes = json_get(json_get(content, "photo"), "sizes");
        int64_t best_area = -1;
        for (size_t i = 0U; i < json_count(sizes); ++i) {
            const JsonValue *size = json_at(sizes, i);
            const int64_t width = json_integer(json_get(size, "width"), 0);
            const int64_t height = json_integer(json_get(size, "height"), 0);
            if (width * height > best_area) {
                best_area = width * height;
                message->media_width = (int)width;
                message->media_height = (int)height;
                file = json_get(size, "photo");
            }
        }
        parse_mini(message, json_get(json_get(content, "photo"), "minithumbnail"));
        copy_text(message->media_name, sizeof(message->media_name), "PHOTO.JPG");
    } else if (strcmp(type, "messageVideo") == 0) {
        message->media_kind = MEDIA_VIDEO;
        media = json_get(content, "video");
        file = json_get(media, "video");
        parse_video_copies(message, json_get(content, "alternative_videos"));
    } else if (strcmp(type, "messageAnimation") == 0) {
        message->media_kind = MEDIA_ANIMATION;
        media = json_get(content, "animation");
        file = json_get(media, "animation");
    } else if (strcmp(type, "messageSticker") == 0) {
        message->media_kind = MEDIA_STICKER;
        media = json_get(content, "sticker");
        file = json_get(media, "sticker");
        copy_text(message->media_name, sizeof(message->media_name), "STICKER");
        const char *format = json_string(json_get(json_get(media, "format"), "@type"));
        message->sticker_format = format != NULL && strcmp(format, "stickerFormatTgs") == 0 ? STICKER_LOTTIE :
                                  (format != NULL && strcmp(format, "stickerFormatWebm") == 0 ? STICKER_VIDEO : STICKER_STATIC);
        message->sticker_set_id = json_integer(json_get(media, "set_id"), 0);
    } else if (strcmp(type, "messageVoiceNote") == 0) {
        message->media_kind = MEDIA_VOICE;
        media = json_get(content, "voice_note");
        file = json_get(media, "voice");
        decode_waveform(message, json_string(json_get(media, "waveform")));
    } else if (strcmp(type, "messageAudio") == 0) {
        message->media_kind = MEDIA_AUDIO;
        media = json_get(content, "audio");
        file = json_get(media, "audio");
        const char *title = json_string(json_get(media, "title"));
        const char *performer = json_string(json_get(media, "performer"));
        if (title && title[0])
            snprintf(message->media_name, sizeof(message->media_name), "%s%s%s",
                     performer && performer[0] ? performer : "", performer && performer[0] ? " - " : "", title);
    } else if (strcmp(type, "messageDocument") == 0) {
        message->media_kind = MEDIA_DOCUMENT;
        media = json_get(content, "document");
        file = json_get(media, "document");
        const JsonValue *thumbnail = json_get(media, "thumbnail");
        message->media_width = (int)json_integer(json_get(thumbnail, "width"), 0);
        message->media_height = (int)json_integer(json_get(thumbnail, "height"), 0);
    } else if (strcmp(type, "messageVideoNote") == 0) {
        message->media_kind = MEDIA_VIDEO_NOTE;
        media = json_get(content, "video_note");
        file = json_get(media, "video");
        const int length = (int)json_integer(json_get(media, "length"), 240);
        message->media_width = message->media_height = length;
    } else return;
    if (media != NULL) {
        parse_mini(message, json_get(media, "minithumbnail"));
        if (message->media_width == 0) message->media_width = (int)json_integer(json_get(media, "width"), 0);
        if (message->media_height == 0) message->media_height = (int)json_integer(json_get(media, "height"), 0);
        message->media_duration = (int)json_integer(json_get(media, "duration"), 0);
        const char *name = json_string(json_get(media, "file_name"));
        message->media_named = name != NULL && name[0] != '\0';
        if (name && name[0] && message->media_name[0] == '\0') copy_text(message->media_name, sizeof(message->media_name), name);
    }
    message->media_size = json_integer(json_get(file, "size"), 0);
    if (message->media_size == 0) message->media_size = json_integer(json_get(file, "expected_size"), 0);
    if (message->media_name[0] == '\0') {
        static const char *names[] = {"", "PHOTO.JPG", "VIDEO.MP4", "ANIM.GIF", "STICKER", "VOICE.OGG", "AUDIO", "FILE", "ROUND.MP4"};
        copy_text(message->media_name, sizeof(message->media_name), names[message->media_kind]);
    }
}

const char *media_kind_label(int kind)
{
    static const char *labels[] = {"Message", "Photo", "Video", "GIF", "Sticker", "Voice message", "Audio", "File", "Video message"};
    return kind >= 0 && (size_t)kind < sizeof(labels) / sizeof(labels[0]) ? labels[kind] : labels[0];
}

static bool quote_content(App *app, const JsonValue *content, const char *sender, bool outgoing, char *out, size_t capacity)
{
    const char *type = json_string(json_get(content, "@type"));
    if (type == NULL) return false;
    const char *caption = message_caption(content);
    if (caption != NULL && caption[0] != '\0') { copy_text(out, capacity, caption); return true; }
    static const struct { const char *type; int kind; } kinds[] = {
        {"messagePhoto", MEDIA_PHOTO}, {"messageVideo", MEDIA_VIDEO}, {"messageAnimation", MEDIA_ANIMATION},
        {"messageSticker", MEDIA_STICKER}, {"messageVoiceNote", MEDIA_VOICE}, {"messageAudio", MEDIA_AUDIO},
        {"messageDocument", MEDIA_DOCUMENT}, {"messageVideoNote", MEDIA_VIDEO_NOTE}
    };
    for (size_t i = 0U; i < sizeof(kinds) / sizeof(kinds[0]); ++i) {
        if (strcmp(type, kinds[i].type) != 0) continue;
        copy_text(out, capacity, media_kind_label(kinds[i].kind));
        return true;
    }
    if (strcmp(type, "messageText") == 0) { copy_text(out, capacity, message_content_text(content)); return true; }
    if (service_text(app, content, sender, outgoing, out, capacity) || content_summary(content, out, capacity)) return true;
    copy_text(out, capacity, "Message");
    return true;
}

static void parse_reply_quote(App *app, Message *message, const JsonValue *reply_to)
{
    message->reply_to_id = json_integer(json_get(reply_to, "message_id"), 0);
    message->reply_chat_id = json_integer(json_get(reply_to, "chat_id"), 0);
    if (message->reply_chat_id == app->active_chat_id) message->reply_chat_id = 0;
    const char *quote = json_string(json_get(json_get(json_get(reply_to, "quote"), "text"), "text"));
    message->reply_quoted = quote != NULL && quote[0] != '\0';
    if (message->reply_quoted) copy_text(message->reply_text, sizeof(message->reply_text), quote);
    const JsonValue *origin = json_get(reply_to, "origin");
    if (json_string(json_get(origin, "@type")) != NULL) {
        Message named;
        memset(&named, 0, sizeof(named));
        parse_forward_origin(app, &named, origin);
        copy_text(message->reply_sender, sizeof(message->reply_sender), named.forward_from);
        message->reply_user_id = named.forward_user_id;
    }
    const bool content = !message->reply_quoted &&
        quote_content(app, json_get(reply_to, "content"), message->reply_sender, false, message->reply_text, sizeof(message->reply_text));
    const bool complete = message->reply_sender[0] != '\0' && (content || message->reply_quoted);
    message->reply_state = complete || message->reply_to_id == 0 ? QUOTE_READY : QUOTE_NEEDED;
    if (message->reply_sender[0] == '\0') copy_text(message->reply_sender, sizeof(message->reply_sender), "Reply");
    if (message->reply_text[0] == '\0')
        copy_text(message->reply_text, sizeof(message->reply_text), message->reply_to_id != 0 ? "Loading\xE2\x80\xA6" : "Message");
}

void resolve_reply_quotes(App *app)
{
    for (size_t i = 0U; i < app->message_count; ++i) {
        Message *message = &app->messages[i];
        if (message->reply_state != QUOTE_NEEDED) continue;
        const Message *replied = message->reply_chat_id == 0 ? find_message(app, app->active_chat_id, message->reply_to_id) : NULL;
        if (replied != NULL) {
            copy_text(message->reply_sender, sizeof(message->reply_sender), replied->sender);
            message->reply_user_id = replied->sender_user_id;
            if (!message->reply_quoted)
                copy_text(message->reply_text, sizeof(message->reply_text),
                          replied->text[0] ? replied->text : media_kind_label(replied->media_kind));
            message->reply_state = QUOTE_READY;
            continue;
        }
        char request[224];
        snprintf(request, sizeof(request), "{\"@type\":\"getRepliedMessage\",\"chat_id\":%lld,\"message_id\":%lld,\"@extra\":\"quote:%lld:%lld\"}",
                 (long long)app->active_chat_id, (long long)message->id, (long long)app->active_chat_id, (long long)message->id);
        message->reply_state = QUOTE_REQUESTED;
        send_request(app, request);
    }
}

bool reply_quote_response(App *app, const JsonValue *root, const char *type)
{
    const char *extra = json_string(json_get(root, "@extra"));
    if (extra == NULL || strncmp(extra, "quote:", 6U) != 0) return false;
    char *end = NULL;
    const int64_t chat_id = strtoll(extra + 6, &end, 10);
    Message *message = end != NULL && *end == ':' ? find_message(app, chat_id, strtoll(end + 1, NULL, 10)) : NULL;
    if (message == NULL || chat_id != app->active_chat_id) return true;
    message->reply_state = QUOTE_READY;
    if (strcmp(type, "message") != 0) {
        if (!message->reply_quoted) copy_text(message->reply_text, sizeof(message->reply_text), "Message unavailable");
        return true;
    }
    const JsonValue *sender = json_get(root, "sender_id");
    const int64_t user_id = json_integer(json_get(sender, "user_id"), 0);
    const Chat *sender_chat = find_chat(app, json_integer(json_get(sender, "chat_id"), 0));
    message->reply_user_id = user_id;
    if (user_id != 0) copy_text(message->reply_sender, sizeof(message->reply_sender), user_display_name(app, user_id));
    else if (sender_chat != NULL) copy_text(message->reply_sender, sizeof(message->reply_sender), sender_chat->title);
    if (!message->reply_quoted)
        (void)quote_content(app, json_get(root, "content"), message->reply_sender, json_true(json_get(root, "is_outgoing")),
                            message->reply_text, sizeof(message->reply_text));
    return true;
}

void add_message(App *app, const JsonValue *object, bool older)
{
    const int64_t chat_id = json_integer(json_get(object, "chat_id"), 0);
    if (chat_id != app->active_chat_id || chat_id == 0) return;
    const int64_t id = json_integer(json_get(object, "id"), 0);
    for (size_t i = 0U; i < app->message_count; ++i) {
        if (app->messages[i].id == id) return;
    }
    if (app->message_count == MAX_MESSAGES) {
        if (older) { app->history_exhausted = true; return; }
        memmove(app->messages, app->messages + 1, (MAX_MESSAGES - 1U) * sizeof(app->messages[0]));
        --app->message_count;
    }
    if (older) {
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
            full_file = photo_size_file(content, true);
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
        else if (strcmp(content_type, "messageSticker") == 0)
            full_file = json_get(json_get(content, "sticker"), "sticker");
        else if (strcmp(content_type, "messageVideoNote") == 0)
            full_file = json_get(json_get(content, "video_note"), "video");
        message->full_file_id = (int)json_integer(json_get(full_file, "id"), message->file_id);
        if (message->file_id <= 0 && strcmp(content_type, "messageSticker") == 0) message->file_id = message->full_file_id;
        if (full_file != NULL) media_file_update(app, full_file);
        parse_media_details(message, content, content_type);
        if (message->media_kind != MEDIA_NONE && !message->media_caption) message->text[0] = '\0';
    }
    message->edit_date = json_integer(json_get(object, "edit_date"), 0);
    const JsonValue *interaction = json_get(object, "interaction_info");
    set_message_reactions(message,
        json_get(json_get(interaction, "reactions"), "reactions"));
    set_message_replies(app, message, interaction);
    const JsonValue *reply_to = json_get(object, "reply_to");
    const char *reply_type = json_string(json_get(reply_to, "@type"));
    if (reply_type != NULL && strcmp(reply_type, "messageReplyToMessage") == 0) {
        parse_reply_quote(app, message, reply_to);
    } else {
        message->reply_to_id = json_integer(json_get(object, "reply_to_message_id"), 0);
        if (message->reply_to_id != 0) {
            message->reply_state = QUOTE_NEEDED;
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
    parse_forward_origin(app, message, json_get(object, "forward_info"));
    char summary[TEXT_CAPACITY];
    if (service_text(app, json_get(object, "content"), message->sender, message->outgoing, summary, sizeof(summary))) {
        message->service = true;
        message->media_kind = MEDIA_NONE;
        message->file_id = message->full_file_id = 0;
        copy_text(message->text, sizeof(message->text), summary);
    } else if (content_summary(json_get(object, "content"), summary, sizeof(summary))) {
        copy_text(message->text, sizeof(message->text), summary);
    }
    if (!message->service) apply_text_entities(message, json_get(object, "content"));
    if (message->media_kind == MEDIA_PHOTO || message->media_kind == MEDIA_VIDEO)
        message->album_id = json_integer(json_get(object, "media_album_id"), 0);
    if (app->oldest_message_id == 0 || id < app->oldest_message_id) app->oldest_message_id = id;
}
