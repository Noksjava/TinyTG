#include "file_picker.h"
#include "requests.h"
#include "state.h"
#include "text.h"
#include "ui.h"
#include "view_chats.h"

static void SDLCALL file_dialog_callback(void *userdata, const char * const *filelist, int filter);
static bool file_choice_is_photo(const char *name);
static SDL_EnumerationResult SDLCALL collect_file_choice(void *userdata, const char *directory, const char *name);
static int compare_file_choices(const void *left, const void *right);
static void load_file_choices(App *app, const char *directory);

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

static bool file_choice_is_photo(const char *name)
{
    const char *extension = strrchr(name, '.');
    if (!extension) return false;
    return SDL_strcasecmp(extension, ".png") == 0 || SDL_strcasecmp(extension, ".jpg") == 0 ||
           SDL_strcasecmp(extension, ".jpeg") == 0 || SDL_strcasecmp(extension, ".webp") == 0 ||
           SDL_strcasecmp(extension, ".bmp") == 0 || SDL_strcasecmp(extension, ".gif") == 0;
}

static SDL_EnumerationResult SDLCALL collect_file_choice(void *userdata, const char *directory, const char *name)
{
    App *app = userdata;
    if (name[0] == '.' || strlen(name) >= sizeof(app->file_choices[0].name)) return SDL_ENUM_CONTINUE;
    char path[1024];
    const int used = snprintf(path, sizeof(path), "%s%s", directory, name);
    SDL_PathInfo info;
    if (used < 0 || (size_t)used >= sizeof(path) || !SDL_GetPathInfo(path, &info)) return SDL_ENUM_CONTINUE;
    if (info.type != SDL_PATHTYPE_DIRECTORY && info.type != SDL_PATHTYPE_FILE) return SDL_ENUM_CONTINUE;
    if (info.type == SDL_PATHTYPE_FILE && app->file_send_kind == 1 && !file_choice_is_photo(name)) return SDL_ENUM_CONTINUE;
    if (app->file_choice_count == app->file_choice_capacity) {
        const size_t capacity = app->file_choice_capacity ? app->file_choice_capacity * 2U : 64U;
        FileChoice *choices = realloc(app->file_choices, capacity * sizeof(*choices));
        if (!choices) return SDL_ENUM_FAILURE;
        app->file_choices = choices;
        app->file_choice_capacity = capacity;
    }
    FileChoice *choice = &app->file_choices[app->file_choice_count++];
    copy_text(choice->name, sizeof(choice->name), name);
    choice->directory = info.type == SDL_PATHTYPE_DIRECTORY;
    return SDL_ENUM_CONTINUE;
}

static int compare_file_choices(const void *left, const void *right)
{
    const FileChoice *a = left, *b = right;
    if (a->directory != b->directory) return a->directory ? -1 : 1;
    return SDL_strcasecmp(a->name, b->name);
}

static void load_file_choices(App *app, const char *directory)
{
    char path[sizeof(app->file_choice_path)];
    copy_text(path, sizeof(path), directory);
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(path, &info) || info.type != SDL_PATHTYPE_DIRECTORY) {
        copy_text(app->file_choice_status, sizeof(app->file_choice_status), "Cannot open this folder");
        return;
    }
    copy_text(app->file_choice_path, sizeof(app->file_choice_path), path);
    app->file_choice_selected = app->file_choice_offset = app->file_choice_count = 0U;
    app->file_choice_status[0] = '\0';
    if (!SDL_EnumerateDirectory(path, collect_file_choice, app))
        copy_text(app->file_choice_status, sizeof(app->file_choice_status), "Could not list all files in this folder");
    if (app->file_choice_count > 1U)
        qsort(app->file_choices, app->file_choice_count, sizeof(app->file_choices[0]), compare_file_choices);
}

void open_parent_folder(App *app)
{
    char path[sizeof(app->file_choice_path)];
    copy_text(path, sizeof(path), app->file_choice_path);
    size_t length = strlen(path);
    while (length > 1U && path[length - 1U] == '/') path[--length] = '\0';
    char *slash = strrchr(path, '/');
    if (!slash || (slash == path && length == 1U)) return;
    if (slash == path) slash[1] = '\0';
    else *slash = '\0';
    load_file_choices(app, path);
}

void activate_file_choice(App *app)
{
    if (app->file_choice_selected >= app->file_choice_count) return;
    const FileChoice *choice = &app->file_choices[app->file_choice_selected];
    char path[1024];
    const size_t length = strlen(app->file_choice_path);
    const int used = snprintf(path, sizeof(path), "%s%s%s", app->file_choice_path,
                              length && app->file_choice_path[length - 1U] == '/' ? "" : "/", choice->name);
    if (used < 0 || (size_t)used >= sizeof(path)) return;
    if (choice->directory) load_file_choices(app, path);
    else {
        app->file_picker_open = false;
        send_media_file(app, path, app->file_send_kind, app->file_send_chat_id, app->file_send_caption);
    }
}

void open_file_dialog(App *app, int kind)
{
    if (app->file_event_type == UINT32_MAX || app->active_chat_id == 0) return;
    static const SDL_DialogFileFilter filters[] = {
        {"Photos", "png;jpg;jpeg;webp;bmp;gif"},
        {"All files", "*"}
    };
    app->file_send_kind = kind;
    app->file_send_chat_id = app->active_chat_id;
    copy_text(app->file_send_caption, sizeof(app->file_send_caption), app->input);
    const char *driver = SDL_GetCurrentVideoDriver();
    if (driver && strcmp(driver, "kmsdrm") == 0) {
        const char *home_dir = getenv("HOME");
        if (!home_dir || home_dir[0] != '/') home_dir = "/";
        app->file_picker_open = true;
        load_file_choices(app, app->file_choice_path[0] ? app->file_choice_path : home_dir);
        return;
    }
    SDL_ShowOpenFileDialog(file_dialog_callback, app, app->window, filters,
                           (int)(sizeof(filters) / sizeof(filters[0])), NULL, false);
}

size_t file_picker_visible(float height)
{
    return (size_t)fmaxf(1.0f, floorf((height - 150.0f) / 30.0f));
}

void reveal_file_choice(App *app, float height)
{
    const size_t visible = file_picker_visible(height);
    if (!app->file_choice_count) { app->file_choice_offset = app->file_choice_selected = 0U; return; }
    if (app->file_choice_selected >= app->file_choice_count) app->file_choice_selected = app->file_choice_count - 1U;
    if (app->file_choice_selected < app->file_choice_offset) app->file_choice_offset = app->file_choice_selected;
    else if (app->file_choice_selected >= app->file_choice_offset + visible)
        app->file_choice_offset = app->file_choice_selected - visible + 1U;
}

void draw_file_picker(App *app, float width, float height)
{
    if (!app->file_picker_open) return;
    const ChatLayout layout = app->layout;
    fill(app, 0.0f, 0.0f, width, height, C_BG);
    draw_status_bar(app, &layout);
    const float panel_w = fminf(720.0f, width - 32.0f);
    const float panel_x = (width - panel_w) * 0.5f;
    const float panel_y = layout.status.h + 8.0f;
    const float panel_h = height - layout.footer.h - 8.0f - panel_y;
    const Box body = draw_window(app, panel_x, panel_y, panel_w, panel_h,
                                 app->file_send_kind == 1 ? "CHOOSE PHOTO" : "CHOOSE FILE", true, 0.0f);
    fill(app, body.x, body.y, body.w, body.h, C_CANVAS);
    const float button_h = 24.0f;
    const float cancel_w = pixel_width(app, "CANCEL") + 18.0f;
    const float parent_w = pixel_width(app, "\xE2\x86\x91 PARENT") + 18.0f;
    draw_button(app, body.x + body.w - 10.0f - cancel_w, body.y + 8.0f, cancel_w, button_h, "CANCEL", C_PANEL);
    add_hit(app, body.x + body.w - 10.0f - cancel_w, body.y + 8.0f, cancel_w, button_h, HIT_PICKER_CANCEL, 0, 0U);
    draw_button(app, body.x + body.w - 16.0f - cancel_w - parent_w, body.y + 8.0f, parent_w, button_h, "\xE2\x86\x91 PARENT", C_PANEL);
    add_hit(app, body.x + body.w - 16.0f - cancel_w - parent_w, body.y + 8.0f, parent_w, button_h, HIT_PICKER_PARENT, 0, 0U);
    draw_fitted(app, app->font_small, app->file_choice_path, body.x + 10.0f, body.y + 12.0f,
                body.w - 40.0f - cancel_w - parent_w, C_TEXT, true);
    reveal_file_choice(app, height);
    const size_t visible = file_picker_visible(height);
    const float list_y = body.y + 42.0f;
    for (size_t row = 0U; row < visible && app->file_choice_offset + row < app->file_choice_count; ++row) {
        const size_t index = app->file_choice_offset + row;
        const FileChoice *choice = &app->file_choices[index];
        const float y = list_y + (float)row * 30.0f;
        const bool selected = index == app->file_choice_selected;
        const bool hovered = pointer_in(app, body.x + 10.0f, y, body.w - 20.0f, 28.0f);
        boxed(app, body.x + 10.0f, y, body.w - 20.0f, 28.0f, selected ? C_ACCENT : (hovered ? C_ROW : C_PANEL));
        draw_pixel(app, choice->directory ? "DIR" : "FILE", body.x + 20.0f, y + (28.0f - pixel_height(app)) * 0.5f, C_TEXT);
        draw_fitted(app, app->font, choice->name, body.x + 62.0f, y + (28.0f - font_line(app->font)) * 0.5f, body.w - 84.0f, C_TEXT, false);
        add_hit(app, body.x + 10.0f, y, body.w - 20.0f, 28.0f, HIT_PICKER_ROW, 0, index);
    }
    if (app->file_choice_status[0]) draw_small(app, app->file_choice_status, body.x + 10.0f, body.y + body.h - 30.0f, C_TEXT);
    else if (!app->file_choice_count) draw_pixel(app, "EMPTY FOLDER", body.x + 20.0f, list_y + 10.0f, C_TEXT);
    if (app->file_choice_count > 0U) {
        const char *label = app->file_choices[app->file_choice_selected].directory ? "OPEN" : "SEND";
        draw_button(app, body.x + body.w - 100.0f, body.y + body.h - 34.0f, 90.0f, 26.0f, label, C_ACCENT);
        add_hit(app, body.x + body.w - 100.0f, body.y + body.h - 34.0f, 90.0f, 26.0f, HIT_PICKER_ACCEPT, 0, 0U);
    }
    draw_footer(app, &layout, "\xE2\x8F\x8E OPEN/SEND   \xE2\x86\x90 PARENT   \xE2\x86\x91\xE2\x86\x93 MOVE   ESC CANCEL");
}
