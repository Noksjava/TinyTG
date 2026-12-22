#ifdef __linux__
#define _GNU_SOURCE
#endif
#include "demo.h"
#include "notify.h"
#include "forward.h"
#include "motion.h"
#include "compose.h"
#include "threads.h"
#include "audio.h"
#include "playback.h"

#ifdef __linux__
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#include <zlib.h>
#include "chat_actions.h"
#include "profile.h"
#include "media.h"
#include "actions.h"
#include "input.h"
#include "layout.h"
#include "state.h"
#include "text.h"
#include "updates.h"

static void demo_feed(App *app, const char *json);
static void demo_chat(App *app, int64_t id, const char *title, const char *type, int unread, int64_t order,
                      bool archived, bool pinned, const char *preview, int64_t date);
static void demo_message(char *json, size_t capacity, size_t *used, int64_t id, int64_t chat, int64_t sender,
                         bool outgoing, int64_t date, const char *content, const char *extra);
static SDL_Texture *demo_desk_texture(App *app);
static bool load_thread_demo(App *app, const char *state, int64_t now);
static bool load_language_demo(App *app, const char *state, int64_t now);

static bool load_language_demo(App *app, const char *state, int64_t now)
{
    if (strcmp(state, "languages") != 0) return false;
    demo_feed(app, "{\"@type\":\"updateUser\",\"user\":{\"id\":120,\"first_name\":\"Анна\",\"last_name\":\"Петрова\"}}");
    demo_feed(app, "{\"@type\":\"updateUser\",\"user\":{\"id\":121,\"first_name\":\"Νίκος\"}}");
    demo_feed(app, "{\"@type\":\"updateUser\",\"user\":{\"id\":122,\"first_name\":\"سارة\"}}");
    demo_feed(app, "{\"@type\":\"updateUser\",\"user\":{\"id\":123,\"first_name\":\"דוד\"}}");
    demo_feed(app, "{\"@type\":\"updateUser\",\"user\":{\"id\":124,\"first_name\":\"ნინო\"}}");
    demo_feed(app, "{\"@type\":\"updateUser\",\"user\":{\"id\":125,\"first_name\":\"Đức\"}}");
    demo_feed(app, "{\"@type\":\"updateUser\",\"user\":{\"id\":126,\"first_name\":\"さくら\"}}");
    demo_chat(app, 30, "Мир языков 🌍", "{\"@type\":\"chatTypeSupergroup\",\"supergroup_id\":31,\"is_channel\":false}", 4, 970,
              false, false, "Анна: Привет всем! Как дела?", now - 60);
    open_chat_by_id(app, 30);
    static char json[8192];
    size_t used = (size_t)snprintf(json, sizeof(json), "{\"@type\":\"messages\",\"@extra\":%lld,\"messages\":[", (long long)app->history_generation);
    static const struct { int64_t id; int64_t sender; bool out; const char *text; } lines[] = {
        {3008, 126, false, "こんにちは、元気ですか？ 你好"},
        {3007, 125, false, "Xin chào, tôi là Đức. Tiếng Việt có dấu."},
        {3006, 124, false, "გამარჯობა! ქართული ანბანი."},
        {3005, 123, false, "שלום לכולם, מה שלומכם?"},
        {3004, 122, false, "مرحبا بالجميع، كيف حالكم؟"},
        {3003, 999, true, "Ça va? Größe, Łódź, Ærø, İstanbul."},
        {3002, 121, false, "Γεια σας! Τι κάνετε;"},
        {3001, 120, false, "Привет всем! Как дела? Ёжик в тумане."}
    };
    for (size_t i = 0U; i < sizeof(lines) / sizeof(lines[0]); ++i) {
        char content[512];
        snprintf(content, sizeof(content), "{\"@type\":\"messageText\",\"text\":{\"text\":\"%s\"}}", lines[i].text);
        demo_message(json, sizeof(json), &used, lines[i].id, 30, lines[i].sender, lines[i].out, now - 60 * (int64_t)(10 - i), content, NULL);
    }
    snprintf(json + used, sizeof(json) - used, "]}");
    demo_feed(app, json);
    app->focused_message_id = 3001;
    copy_text(app->input, sizeof(app->input), "Пишу ответ…");
    return true;
}

static bool load_thread_demo(App *app, const char *state, int64_t now)
{
    const bool topics = strcmp(state, "topics") == 0 || strcmp(state, "topic-open") == 0;
    const bool comments = strcmp(state, "comments") == 0 || strcmp(state, "comments-open") == 0;
    if (!topics && !comments) return false;
    static char json[8192];
    size_t used = 0U;
    if (topics) {
        demo_feed(app, "{\"@type\":\"updateSupergroup\",\"supergroup\":{\"id\":11,\"is_forum\":true,\"is_channel\":false,"
                       "\"status\":{\"@type\":\"chatMemberStatusMember\"}}}");
        demo_chat(app, 10, "retro forum", "{\"@type\":\"chatTypeSupergroup\",\"supergroup_id\":11,\"is_channel\":false}", 12, 950,
                  false, false, "hardware: found a 486 in the attic", now - 300);
        open_chat_by_id(app, 10);
        static const struct { int id; const char *name; long color; bool general; bool pinned; bool closed; int unread; int age; const char *last; } list[] = {
            {1, "General", 7322096L, true, true, false, 0, 3600, "welcome! read the pinned rules first"},
            {20, "hardware", 16766590L, false, false, false, 9, 300, "found a 486 in the attic"},
            {21, "software releases", 13338331L, false, false, true, 0, 7200, "v0.9.9 is out, changelog inside"},
            {22, "off-topic", 9367192L, false, false, false, 3, 900, "who has a spare PS/2 keyboard"},
            {23, "buy / sell", 16749490L, false, false, false, 0, 86400, "selling a box of IDE cables"}
        };
        used = (size_t)snprintf(json, sizeof(json), "{\"@type\":\"forumTopics\",\"@extra\":\"topics:%d\",\"total_count\":5,\"topics\":[",
                                app->topics_generation);
        for (size_t i = 0U; i < sizeof(list) / sizeof(list[0]); ++i)
            used += (size_t)snprintf(json + used, sizeof(json) - used,
                "%s{\"@type\":\"forumTopic\",\"info\":{\"chat_id\":10,\"forum_topic_id\":%d,\"name\":\"%s\",\"icon\":{\"color\":%ld},"
                "\"is_general\":%s,\"is_closed\":%s},\"is_pinned\":%s,\"unread_count\":%d,\"last_message\":{\"id\":%d,\"chat_id\":10,"
                "\"date\":%lld,\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"%s\"}}}}",
                i ? "," : "", list[i].id, list[i].name, list[i].color, list[i].general ? "true" : "false",
                list[i].closed ? "true" : "false", list[i].pinned ? "true" : "false", list[i].unread, 5000 + list[i].id,
                (long long)(now - list[i].age), list[i].last);
        snprintf(json + used, sizeof(json) - used, "],\"next_offset_date\":0,\"next_offset_message_id\":0,\"next_offset_forum_topic_id\":0}");
        demo_feed(app, json);
        app->topic_selected = 1U;
        if (strcmp(state, "topic-open") != 0) return true;
        open_topic_row(app, 1U);
        const char *topic = ",\"topic_id\":{\"@type\":\"messageTopicForum\",\"forum_topic_id\":20}";
        used = (size_t)snprintf(json, sizeof(json), "{\"@type\":\"messages\",\"@extra\":%lld,\"messages\":[", (long long)app->history_generation);
        demo_message(json, sizeof(json), &used, 5020, 10, 102, false, now - 300,
                     "{\"@type\":\"messageText\",\"text\":{\"text\":\"found a 486 in the attic\"}}", topic);
        demo_message(json, sizeof(json), &used, 5019, 10, 999, true, now - 600,
                     "{\"@type\":\"messageText\",\"text\":{\"text\":\"does the turbo button still work?\"}}", topic);
        demo_message(json, sizeof(json), &used, 5018, 10, 103, false, now - 900,
                     "{\"@type\":\"messageText\",\"text\":{\"text\":\"recapped my amiga 500 this weekend\"}}", topic);
        snprintf(json + used, sizeof(json) - used, "]}");
        demo_feed(app, json);
        app->focused_message_id = 5020;
        return true;
    }
    demo_chat(app, 11, "the wire", "{\"@type\":\"chatTypeSupergroup\",\"supergroup_id\":12,\"is_channel\":true}", 0, 960,
              false, false, "tinytg 0.10 is coming", now - 200);
    demo_chat(app, 12, "the wire chat", "{\"@type\":\"chatTypeSupergroup\",\"supergroup_id\":13,\"is_channel\":false}", 0, 100,
              true, false, "", now - 200);
    open_chat_by_id(app, 11);
    used = (size_t)snprintf(json, sizeof(json), "{\"@type\":\"messages\",\"@extra\":%lld,\"messages\":[", (long long)app->history_generation);
    demo_message(json, sizeof(json), &used, 702, 11, -11, false, now - 200,
                 "{\"@type\":\"messageText\",\"text\":{\"text\":\"tinytg 0.10 is coming: threads, forum topics and moderation, all on a 2 GB netbook.\"}}",
                 ",\"interaction_info\":{\"view_count\":412,\"reply_info\":{\"reply_count\":3,\"recent_replier_ids\":[]}}");
    demo_message(json, sizeof(json), &used, 701, 11, -11, false, now - 7200,
                 "{\"@type\":\"messageText\",\"text\":{\"text\":\"weekly build notes are up. no comments yet, be the first.\"}}",
                 ",\"interaction_info\":{\"view_count\":208,\"reply_info\":{\"reply_count\":0,\"recent_replier_ids\":[]}}");
    snprintf(json + used, sizeof(json) - used, "]}");
    demo_feed(app, json);
    app->focused_message_id = 702;
    Message *post = find_message(app, 11, 702);
    if (strcmp(state, "comments-open") != 0 || post == NULL) return true;
    open_comments(app, post);
    used = (size_t)snprintf(json, sizeof(json), "{\"@type\":\"messageThreadInfo\",\"@extra\":\"thread:%d\",\"chat_id\":12,"
                            "\"message_thread_id\":600,\"unread_message_count\":0,\"messages\":[", app->thread_generation);
    demo_message(json, sizeof(json), &used, 600, 12, -11, false, now - 200,
                 "{\"@type\":\"messageText\",\"text\":{\"text\":\"tinytg 0.10 is coming: threads, forum topics and moderation, all on a 2 GB netbook.\"}}",
                 NULL);
    snprintf(json + used, sizeof(json) - used, "]}");
    demo_feed(app, json);
    const char *thread = ",\"topic_id\":{\"@type\":\"messageTopicThread\",\"message_thread_id\":600}";
    used = (size_t)snprintf(json, sizeof(json), "{\"@type\":\"messages\",\"@extra\":%lld,\"messages\":[", (long long)app->history_generation);
    demo_message(json, sizeof(json), &used, 603, 12, 101, false, now - 60,
                 "{\"@type\":\"messageText\",\"text\":{\"text\":\"does it run on the eee pc 701?\"}}", thread);
    demo_message(json, sizeof(json), &used, 602, 12, 103, false, now - 100,
                 "{\"@type\":\"messageText\",\"text\":{\"text\":\"forum topics!! finally\"}}", thread);
    demo_message(json, sizeof(json), &used, 601, 12, 102, false, now - 150,
                 "{\"@type\":\"messageText\",\"text\":{\"text\":\"first\"}}", thread);
    snprintf(json + used, sizeof(json) - used, "]}");
    demo_feed(app, json);
    app->focused_message_id = 603;
    return true;
}

static void demo_feed(App *app, const char *json)
{
    JsonValue *root = json_parse(json);
    if (root == NULL) { SDL_Log("Demo JSON rejected: %.80s", json); return; }
    handle_update(app, root);
    json_destroy(root);
}

static void demo_chat(App *app, int64_t id, const char *title, const char *type, int unread, int64_t order,
                      bool archived, bool pinned, const char *preview, int64_t date)
{
    char json[1536];
    snprintf(json, sizeof(json),
             "{\"@type\":\"updateNewChat\",\"chat\":{\"id\":%lld,\"title\":\"%s\",\"type\":%s,\"unread_count\":%d,"
             "\"last_read_inbox_message_id\":%d,\"last_read_outbox_message_id\":9000,\"positions\":[{\"@type\":\"chatPosition\",\"list\":{\"@type\":\"%s\"},"
             "\"order\":\"%lld\",\"is_pinned\":%s}],\"chat_lists\":[{\"@type\":\"%s\"}],"
             "\"last_message\":{\"id\":9000,\"date\":%lld,\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"%s\"}}}}}",
             (long long)id, title, type, unread, unread > 0 ? 8000 : 9000, archived ? "chatListArchive" : "chatListMain",
             (long long)order, pinned ? "true" : "false", archived ? "chatListArchive" : "chatListMain",
             (long long)date, preview);
    demo_feed(app, json);
}

static void demo_message(char *json, size_t capacity, size_t *used, int64_t id, int64_t chat, int64_t sender,
                         bool outgoing, int64_t date, const char *content, const char *extra)
{
    *used += (size_t)snprintf(json + *used, capacity - *used,
        "%s{\"@type\":\"message\",\"id\":%lld,\"chat_id\":%lld,\"date\":%lld,\"is_outgoing\":%s,"
        "\"sender_id\":{\"@type\":\"%s\",\"%s\":%lld},\"can_be_replied\":true,"
        "\"can_be_forwarded\":true,\"can_be_edited\":%s,\"can_be_pinned\":true,\"can_be_deleted_only_for_self\":true,"
        "\"can_be_deleted_for_all_users\":%s,\"content\":%s%s}",
        json[*used - 1U] != '[' ? "," : "", (long long)id, (long long)chat, (long long)date, outgoing ? "true" : "false",
        sender < 0 ? "messageSenderChat" : "messageSenderUser", sender < 0 ? "chat_id" : "user_id",
        (long long)(sender < 0 ? -sender : sender), outgoing ? "true" : "false", outgoing ? "true" : "false",
        content, extra ? extra : "");
}

static SDL_Texture *demo_desk_texture(App *app)
{
    SDL_Surface *surface = SDL_CreateSurface(320, 240, SDL_PIXELFORMAT_RGBA32);
    if (!surface) return NULL;
    const SDL_PixelFormatDetails *format = SDL_GetPixelFormatDetails(surface->format);
    for (int y = 0; y < 240; ++y) {
        for (int x = 0; x < 320; ++x) {
            Uint8 r = 150, g = 176, b = 198;
            if (((x / 4) + (y / 4)) % 2 == 0) { r = 136; g = 162; b = 186; }
            if (y > 170) { r = 120; g = 86; b = 56; if ((x + y) % 9 == 0) { r = 104; g = 74; b = 48; } }
            if (x > 88 && x < 232 && y > 48 && y < 150) { r = 20; g = 20; b = 20; }
            if (x > 96 && x < 224 && y > 56 && y < 142) { r = 46; g = 46; b = 50; }
            if (x > 130 && x < 190 && y >= 150 && y < 172) { r = 30; g = 30; b = 30; }
            if (x > 70 && x < 250 && y > 186 && y < 202) { r = 222; g = 218; b = 206; }
            const int dx = x - 276, dy = y - 70;
            if (dx * dx + dy * dy < 22 * 22) { r = 251; g = 168; b = 44; }
            ((Uint32 *)surface->pixels)[y * (surface->pitch / 4) + x] = SDL_MapRGBA(format, NULL, r, g, b, 255);
        }
    }
    SDL_Texture *texture = SDL_CreateTextureFromSurface(app->renderer, surface);
    SDL_DestroySurface(surface);
    return texture;
}

static void load_stress(App *app, int64_t now)
{
    char path[512];
    const char *temp = getenv("TMPDIR");
    snprintf(path, sizeof(path), "%s/tinytg-stress.bmp", temp != NULL && temp[0] != '\0' ? temp : "/tmp");
    SDL_Surface *surface = SDL_CreateSurface(1600, 1200, SDL_PIXELFORMAT_XRGB8888);
    if (surface == NULL) return;
    for (int band = 0; band < 12; ++band) {
        const SDL_Rect rect = {0, band * 100, 1600, 100};
        (void)SDL_FillSurfaceRect(surface, &rect, SDL_MapSurfaceRGB(surface, (Uint8)(band * 20), 120, (Uint8)(240 - band * 20)));
    }
    const bool saved = SDL_SaveBMP(surface, path);
    SDL_DestroySurface(surface);
    if (!saved) return;
    const size_t capacity = 256U * 1024U;
    char *json = malloc(capacity);
    if (json == NULL) return;
    size_t used = (size_t)snprintf(json, capacity, "{\"@type\":\"messages\",\"@extra\":%lld,\"messages\":[",
                                   (long long)app->history_generation);
    char content[1024];
    for (int i = 150; i >= 1; --i) {
        snprintf(content, sizeof(content),
                 "{\"@type\":\"messagePhoto\",\"photo\":{\"sizes\":[{\"type\":\"y\",\"width\":1600,\"height\":1200,"
                 "\"photo\":{\"id\":%d,\"size\":5760054,\"local\":{\"path\":\"%s\",\"is_downloading_completed\":true,"
                 "\"downloaded_prefix_size\":5760054}}}]},\"caption\":{\"text\":\"\"}}", 7000 + i, path);
        demo_message(json, capacity, &used, 5000 + i, 1, 101, false, now - i * 60, content, NULL);
    }
    (void)snprintf(json + used, capacity - used, "]}");
    demo_feed(app, json);
    free(json);
    app->demo_stress = true;
    app->keyboard_mode = false;
    SDL_Log("TinyTG stress: %zu photo messages, cache budget %zu MB", app->message_count, app->media_budget / 1048576U);
}

enum { BENCH_FRAMES = 660, BENCH_WARMUP = 60 };

static float bench_interval[BENCH_FRAMES];
static float bench_segments[BENCH_FRAMES][FRAME_SEGMENTS];
static unsigned bench_renders[BENCH_FRAMES];
static unsigned bench_rects[BENCH_FRAMES];
static unsigned bench_textures[BENCH_FRAMES];

static void load_bench(App *app, int64_t now)
{
    static const char *lines[] = {
        "ok pushing the patch tonight",
        "did anyone check whether the new allocator survives a full night of fuzzing? last time it fell over at 3am \xF0\x9F\x98\xB5",
        "lgtm \xF0\x9F\x91\x8D",
        "the build is green on the thinkpad, the netbook still takes forever but it gets there in the end",
        "Привет! Как дела с релизом?",
        "brb coffee \xE2\x98\x95",
        "I wrote up the steps in the doc. short version: pull, rebuild, run the checks, and only then push. if the screen checks fail, look at the diff images before touching the references.",
        "\xF0\x9F\x94\xA5\xF0\x9F\x94\xA5\xF0\x9F\x94\xA5"
    };
    const size_t capacity = 512U * 1024U;
    char *json = malloc(capacity);
    if (json == NULL) return;
    for (int i = 0; i < 40; ++i) {
        char title[48];
        char preview[96];
        snprintf(title, sizeof(title), "bench chat %02d", i);
        snprintf(preview, sizeof(preview), "%s", lines[i % 8] + 0);
        if (strlen(preview) > 60U) preview[60] = '\0';
        if (strchr(preview, '"') != NULL) copy_text(preview, sizeof(preview), "preview");
        demo_chat(app, 300 + i, title, "{\"@type\":\"chatTypePrivate\",\"user_id\":101}", i % 5, 500 - i, false, false,
                  preview, now - 600 * i);
    }
    size_t used = (size_t)snprintf(json, capacity, "{\"@type\":\"messages\",\"@extra\":%lld,\"messages\":[",
                                   (long long)app->history_generation);
    char content[1024];
    for (int i = 240; i >= 1; --i) {
        snprintf(content, sizeof(content), "{\"@type\":\"messageText\",\"text\":{\"text\":\"%s\"}}", lines[i % 8]);
        demo_message(json, capacity, &used, 6000 + i, 1, i % 3 == 0 ? 999 : 101, i % 3 == 0, now - i * 45, content, NULL);
    }
    (void)snprintf(json + used, capacity - used, "]}");
    demo_feed(app, json);
    free(json);
    app->demo_bench = true;
    app->keyboard_mode = false;
}

static int bench_compare(const void *a, const void *b)
{
    const float x = *(const float *)a;
    const float y = *(const float *)b;
    return (x > y) - (x < y);
}

static void bench_record(App *app, unsigned step)
{
    const FrameStats *stats = &app->frames;
    if (step == 0U || step > BENCH_FRAMES || stats->filled == 0U) return;
    const size_t last = (stats->head + FRAME_HISTORY - 1U) % FRAME_HISTORY;
    bench_interval[step - 1U] = stats->interval_ms[last];
    for (size_t s = 0U; s < FRAME_SEGMENTS; ++s) bench_segments[step - 1U][s] = stats->segment_ms[last][s];
    bench_renders[step - 1U] = stats->text_renders[last];
    bench_rects[step - 1U] = stats->rects[last];
    bench_textures[step - 1U] = stats->textures[last];
}

static void bench_report(App *app)
{
    static float sorted[BENCH_FRAMES];
    const size_t count = BENCH_FRAMES - BENCH_WARMUP;
    float sum = 0.0f;
    float segments[FRAME_SEGMENTS] = {0};
    unsigned missed = 0U;
    unsigned renders = 0U;
    unsigned long rects = 0UL;
    unsigned long textures = 0UL;
    for (size_t i = 0U; i < count; ++i) {
        const size_t f = BENCH_WARMUP + i;
        sorted[i] = bench_interval[f];
        sum += bench_interval[f];
        if (bench_interval[f] > app->frames.refresh_ms * 1.5f) ++missed;
        renders += bench_renders[f];
        rects += bench_rects[f];
        textures += bench_textures[f];
        for (size_t s = 0U; s < FRAME_SEGMENTS; ++s) segments[s] += bench_segments[f][s];
    }
    qsort(sorted, count, sizeof(sorted[0]), bench_compare);
    printf("BENCH %s %s vsync=%s refresh=%.1fms frames=%zu avg=%.2f p95=%.2f p99=%.2f max=%.2f missed=%u "
           "input=%.2f tdlib=%.2f work=%.2f draw=%.2f present=%.2f text_renders=%.2f rects=%lu textures=%lu\n",
           SDL_GetCurrentVideoDriver(), SDL_GetRendererName(app->renderer), app->frames.vsync ? "on" : "off",
           (double)app->frames.refresh_ms, count, (double)(sum / (float)count),
           (double)sorted[(size_t)(0.95f * (float)count)], (double)sorted[(size_t)(0.99f * (float)count)],
           (double)sorted[count - 1U], missed,
           (double)(segments[FRAME_INPUT] / (float)count), (double)(segments[FRAME_UPDATES] / (float)count),
           (double)(segments[FRAME_WORK] / (float)count), (double)(segments[FRAME_DRAW] / (float)count),
           (double)(segments[FRAME_PRESENT] / (float)count), (double)renders / (double)count,
           rects / count, textures / count);
    fflush(stdout);
    app->running = false;
}

static void bench_tick(App *app)
{
    const unsigned step = app->demo_bench_step++;
    bench_record(app, step);
    const float rows = px(app, 84.0f);
    if (step >= 60U && step < 300U && step % 8U == 0U) app->scroll_pending += step < 180U ? rows : -rows;
    else if (step == 300U || step == 360U) app->scroll_velocity = step == 300U ? 60.0f : -60.0f;
    else if (step >= 420U && step < 540U && step % 8U == 0U) {
        app->keyboard_focus = FOCUS_CHATS;
        scroll_chats(app, step < 480U ? rows * 2.0f : -rows * 2.0f);
    } else if (step == 540U || step == 600U) open_settings(app);
    else if (step == 580U || step == 640U) handle_key(app, SDLK_ESCAPE);
    if (step >= BENCH_FRAMES) bench_report(app);
}

void demo_tick(App *app)
{
    /* Closed between two frames, so the folding outline shows. */
    const char *state = getenv("TINYTG_DEMO_STATE");
    if (app->frame_counter == 20U && state != NULL && strcmp(state, "motion-close") == 0) handle_key(app, SDLK_ESCAPE);
    if (app->demo_bench) {
        bench_tick(app);
        return;
    }
    if (!app->demo_stress) return;
    if (app->media_bytes > app->demo_peak_bytes) app->demo_peak_bytes = app->media_bytes;
    if (app->media_count > app->demo_peak_entries) app->demo_peak_entries = app->media_count;
    const unsigned span = app->message_count > 0U ? (unsigned)app->message_count - 1U : 0U;
    const unsigned step = app->demo_stress_step++;
    if (step > span * 2U) {
        char peak_rss[64] = "unknown";
        FILE *status = fopen("/proc/self/status", "r");
        if (status != NULL) {
            char line[128];
            while (fgets(line, (int)sizeof(line), status) != NULL) {
                if (strncmp(line, "VmHWM:", 6U) != 0) continue;
                char *value = line + 6;
                while (*value == ' ' || *value == '\t') ++value;
                value[strcspn(value, "\n")] = '\0';
                copy_text(peak_rss, sizeof(peak_rss), value);
            }
            fclose(status);
        }
        SDL_Log("TinyTG stress: peak %.1f MB in %zu textures, budget %zu MB, now %.1f MB in %zu textures, peak RSS %s",
                (double)app->demo_peak_bytes / 1048576.0, app->demo_peak_entries, app->media_budget / 1048576U,
                (double)app->media_bytes / 1048576.0, app->media_count, peak_rss);
        app->running = false;
        return;
    }
    const unsigned phase = step % (span * 2U);
    set_message_scroll(app, phase <= span ? phase : span * 2U - phase);
}

static const char *focus_name(KeyboardFocus focus)
{
    static const char *names[] = {"chats", "misc", "chat-search", "saved", "archive", "folders", "chat-query", "header",
                                  "messages", "composer", "reply-cancel", "jump-latest", "search-query",
                                  "search-submit", "search-results", "search-previous", "search-more"};
    return (size_t)focus < sizeof(names) / sizeof(names[0]) ? names[focus] : "?";
}

void demo_replay_keys(App *app)
{
    const char *keys = getenv("TINYTG_DEMO_KEYS");
    if (keys == NULL || keys[0] == '\0') return;
    static const struct { const char *name; SDL_Keycode key; } table[] = {
        {"up", SDLK_UP}, {"down", SDLK_DOWN}, {"left", SDLK_LEFT}, {"right", SDLK_RIGHT},
        {"enter", SDLK_RETURN}, {"esc", SDLK_ESCAPE}, {"tab", SDLK_TAB}, {"home", SDLK_HOME}, {"end", SDLK_END},
        {"space", SDLK_SPACE}, {"f", SDLK_F}, {"m", SDLK_M}, {"r", SDLK_R}, {"s", SDLK_S}, {"1", SDLK_1}
    };
    char copy[512];
    copy_text(copy, sizeof(copy), keys);
    for (char *token = strtok(copy, ","); token != NULL; token = strtok(NULL, ",")) {
        SDL_Keycode key = SDLK_UNKNOWN;
        for (size_t i = 0; i < sizeof(table) / sizeof(table[0]); ++i)
            if (strcmp(token, table[i].name) == 0) key = table[i].key;
        if (key == SDLK_UNKNOWN && strlen(token) == 1U && ((token[0] >= '1' && token[0] <= '9') || (token[0] >= 'a' && token[0] <= 'z')))
            key = (SDL_Keycode)token[0];
        if (key == SDLK_UNKNOWN) continue;
        handle_key(app, key);
        const Message *focused = find_message(app, app->active_chat_id, app->focused_message_id);
        SDL_Log("key %-5s -> focus=%s index=%zu chat=%lld selected=%zu message=%lld editing=%d menu=%d archive=%d folder=%d chatmenu=%d leave=%d picker=%d:%d:%zu:%zu thread=%d:%lld topics=%d:%zu",
                token, focus_name(app->keyboard_focus), app->focus_index, (long long)app->active_chat_id,
                app->selected_chat, focused != NULL ? (long long)focused->id : 0LL, app->composer_editing,
                app->message_action_open, app->show_archive, app->active_folder_id, app->chat_menu_open,
                app->leave_confirmation, app->picker_open, app->picker_tab, app->picker_strip, app->picker_index,
                (int)app->thread_kind, (long long)app->thread_id, app->topics_open, app->topic_selected);
    }
}

void load_demo(App *app)
{
    const char *fixed = getenv("TINYTG_DEMO_TIME");
    if (fixed != NULL && fixed[0] != '\0') app->fixed_now = (int64_t)strtoll(fixed, NULL, 10);
    const int64_t now = app_now(app);
    demo_feed(app, "{\"@type\":\"updateConnectionState\",\"state\":{\"@type\":\"connectionStateReady\"}}");
    demo_feed(app, "{\"@type\":\"updateAuthorizationState\",\"authorization_state\":{\"@type\":\"authorizationStateReady\"}}");
    demo_feed(app, "{\"@type\":\"user\",\"@extra\":\"get_my_profile\",\"id\":999,\"first_name\":\"me\"}");
    demo_feed(app, "{\"@type\":\"updateUser\",\"user\":{\"id\":101,\"first_name\":\"mara\",\"last_name\":\"k.\"}}");
    demo_feed(app, "{\"@type\":\"updateUser\",\"user\":{\"id\":102,\"first_name\":\"rex\"}}");
    demo_feed(app, "{\"@type\":\"updateUser\",\"user\":{\"id\":103,\"first_name\":\"ada\",\"last_name\":\"\xF0\x9F\xA6\x8A\"}}");
    const char *private_type = "{\"@type\":\"chatTypePrivate\",\"user_id\":101}";
    const char *group_type = "{\"@type\":\"chatTypeSupergroup\",\"supergroup_id\":5,\"is_channel\":false}";
    demo_chat(app, 1, "mara k.", private_type, 2, 900, false, false, "ok pushing the patch tonight", now - 60);
    demo_chat(app, 2, "#c-hackers", group_type, 41, 800, false, false, "rex: sbrk is not ur friend", now - 900);
    demo_chat(app, 3, "grandpa", "{\"@type\":\"chatTypePrivate\",\"user_id\":104}", 0, 700, false, false,
              "photo \xC2\xB7 the tomatoes are in \xF0\x9F\x8D\x85", now - 3600);
    demo_chat(app, 4, "night shift", "{\"@type\":\"chatTypeBasicGroup\",\"basic_group_id\":7}", 7, 600, false, false,
              "who took my soldering iron", now - 7200);
    demo_chat(app, 5, "rentbot", "{\"@type\":\"chatTypePrivate\",\"user_id\":105}", 0, 500, false, true,
              "/due \xE2\x86\x92 3 days left", now - 86000);
    demo_chat(app, 6, "vinyl swap", group_type, 1, 400, false, false, "anyone got the blue pressing?", now - 90000);
    demo_chat(app, 7, "old project", group_type, 0, 300, true, false, "archived thread", now - 900000);
    demo_chat(app, 8, "newsletter", "{\"@type\":\"chatTypeSupergroup\",\"supergroup_id\":9,\"is_channel\":true}", 0, 200, true,
              false, "issue #42 is out", now - 990000);
    demo_chat(app, 9, "Saved Messages", "{\"@type\":\"chatTypePrivate\",\"user_id\":999}", 0, 1000, false, true, "notes", now);
    demo_feed(app, "{\"@type\":\"updateChatNotificationSettings\",\"chat_id\":2,\"notification_settings\":"
                   "{\"use_default_mute_for\":false,\"mute_for\":2147483647}}");
    app->chat_list_loading = app->archive_loading = false;
    app->chat_list_exhausted = app->archive_exhausted = true;
    const char *state = getenv("TINYTG_DEMO_STATE");
    if (state == NULL) state = "";
    if (strcmp(state, "list") == 0) { set_keyboard_focus(app, FOCUS_CHATS, 0U); app->selected_chat = 1U; return; }
    if (strcmp(state, "folders") == 0) {
        demo_feed(app, "{\"@type\":\"updateChatFolders\",\"chat_folders\":["
                       "{\"id\":1,\"name\":{\"text\":{\"text\":\"Work\"}}},{\"id\":2,\"name\":{\"text\":{\"text\":\"Friends\"}}},"
                       "{\"id\":3,\"title\":\"Bots\"}]}");
        static const int64_t members[][3] = {{2, 1, 800}, {4, 1, 600}, {1, 2, 900}, {3, 2, 700}, {6, 2, 400}, {5, 3, 500}};
        for (size_t i = 0U; i < sizeof(members) / sizeof(members[0]); ++i) {
            char json[256];
            snprintf(json, sizeof(json),
                     "{\"@type\":\"updateChatPosition\",\"chat_id\":%lld,\"position\":{\"list\":{\"@type\":\"chatListFolder\","
                     "\"chat_folder_id\":%lld},\"order\":\"%lld\",\"is_pinned\":false}}",
                     (long long)members[i][0], (long long)members[i][1], (long long)members[i][2]);
            demo_feed(app, json);
        }
        select_folder(app, 1);
        set_keyboard_focus(app, FOCUS_FOLDERS, 1U);
        return;
    }
    if (strcmp(state, "toasts") == 0) {
        static const struct { int64_t chat; int64_t id; int64_t sender; const char *text; } incoming[] = {
            {4, 7001, 102, "anyone seen the flux pen"}, {6, 7002, 103, "got the blue one!!"},
            {4, 7003, 102, "nvm found it under the scope"}, {2, 7004, 102, "muted chats stay quiet"}
        };
        for (size_t i = 0U; i < sizeof(incoming) / sizeof(incoming[0]); ++i) {
            char json[640];
            snprintf(json, sizeof(json),
                     "{\"@type\":\"updateNewMessage\",\"message\":{\"id\":%lld,\"chat_id\":%lld,\"date\":%lld,"
                     "\"is_outgoing\":false,\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":%lld},"
                     "\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"%s\"}}}}",
                     (long long)incoming[i].id, (long long)incoming[i].chat, (long long)now, (long long)incoming[i].sender,
                     incoming[i].text);
            demo_feed(app, json);
        }
        set_keyboard_focus(app, FOCUS_CHATS, 0U);
        return;
    }
    if (strcmp(state, "popups") == 0) {
        app->toast_count = 0U;
        demo_feed(app, "{\"@type\":\"updateMessageUnreadReactions\",\"chat_id\":4,\"message_id\":4001,\"unread_reactions\":["
                       "{\"type\":{\"@type\":\"reactionTypeEmoji\",\"emoji\":\"\xF0\x9F\x91\x8D\"},\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":102}}]}");
        demo_feed(app, "{\"@type\":\"updateCall\",\"call\":{\"id\":1,\"user_id\":103,\"is_outgoing\":false,\"is_video\":false,"
                       "\"state\":{\"@type\":\"callStatePending\"}}}");
        for (int i = 0; i < 2; ++i)
            notify_error_retry(app, "Couldn't send your message: the network is unreachable.", RETRY_SEND, app->active_chat_id, 9000 + i);
        return;
    }
    if (strcmp(state, "search-global") == 0) {
        demo_feed(app, "{\"@type\":\"updateNewChat\",\"chat\":{\"id\":20,\"title\":\"patch notes daily\","
                       "\"type\":{\"@type\":\"chatTypeSupergroup\",\"supergroup_id\":20,\"is_channel\":true},\"positions\":[]}}");
        app->chat_search_open = true;
        copy_text(app->search, sizeof(app->search), "patch");
        chat_search_changed(app);
        app->search_changed_tick = 0U;
        char json[2048];
        snprintf(json, sizeof(json), "{\"@type\":\"chats\",\"@extra\":\"public_search:%d\",\"chat_ids\":[20,1]}",
                 app->global_search_generation);
        demo_feed(app, json);
        snprintf(json, sizeof(json),
                 "{\"@type\":\"foundMessages\",\"@extra\":\"global_search:%d\",\"messages\":["
                 "{\"id\":1001,\"chat_id\":4,\"date\":%lld,\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":102},"
                 "\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"who has the patch cable for the scope\"}}},"
                 "{\"id\":1002,\"chat_id\":6,\"date\":%lld,\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":103},"
                 "\"content\":{\"@type\":\"messageText\",\"text\":{\"text\":\"sewed a patch on the sleeve\"}}}]}",
                 app->global_search_generation, (long long)(now - 5000), (long long)(now - 9000));
        demo_feed(app, json);
        set_keyboard_focus(app, FOCUS_CHATS, 0U);
        return;
    }
    if (strcmp(state, "auth") == 0) {
        app->authenticated = false;
        copy_text(app->auth_state, sizeof(app->auth_state), "authorizationStateWaitPhoneNumber");
        return;
    }
    if (load_thread_demo(app, state, now)) return;
    if (load_language_demo(app, state, now)) return;
    const bool moderate = strcmp(state, "moderate") == 0;
    if (moderate)
        demo_feed(app, "{\"@type\":\"updateSupergroup\",\"supergroup\":{\"id\":5,\"is_forum\":false,\"is_channel\":false,"
                       "\"status\":{\"@type\":\"chatMemberStatusCreator\",\"is_member\":true}}}");
    const bool group = strcmp(state, "group") == 0 || moderate;
    const int64_t chat_id = group ? 2 : 1;
    open_chat_by_id(app, chat_id);
    if (strcmp(state, "stress") == 0) {
        load_stress(app, now);
        return;
    }
    if (strcmp(state, "bench") == 0) {
        load_bench(app, now);
        return;
    }
    static char json[16384];
    size_t used = (size_t)snprintf(json, sizeof(json), "{\"@type\":\"messages\",\"@extra\":%lld,\"messages\":[",
                                   (long long)app->history_generation);
    if (group) {
        demo_message(json, sizeof(json), &used, 2006, 2, 102, false, now - 900,
            "{\"@type\":\"messageText\",\"text\":{\"text\":\"sbrk is not ur friend \xF0\x9F\x98\x82\xF0\x9F\x98\x82\"}}",
            ",\"reply_to\":{\"@type\":\"messageReplyToMessage\",\"message_id\":2004},\"interaction_info\":{\"reactions\":{\"reactions\":[{\"type\":{\"@type\":\"reactionTypeEmoji\",\"emoji\":\"\xF0\x9F\xA9\xB8\"},\"total_count\":3,\"is_chosen\":false},{\"type\":{\"@type\":\"reactionTypeEmoji\",\"emoji\":\"\xF0\x9F\x98\x82\"},\"total_count\":5,\"is_chosen\":true}]}}");
        demo_message(json, sizeof(json), &used, 2005, 2, 999, true, now - 1000,
            "{\"@type\":\"messageText\",\"text\":{\"text\":\"we are trained for this. \xF0\x9F\xA9\xB8\xF0\x9F\xA9\xB8\xF0\x9F\xA9\xB8\"}}", NULL);
        demo_message(json, sizeof(json), &used, 2004, 2, 103, false, now - 1100,
            "{\"@type\":\"messageText\",\"text\":{\"text\":\"my allocator leaks 4 bytes per free() and I have decided that this is a feature. Long messages should wrap cleanly across several lines without the bubble overflowing the pane, even with emoji \xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD inline and a flag \xF0\x9F\x87\xA9\xF0\x9F\x87\xAA.\"}}", NULL);
        demo_message(json, sizeof(json), &used, 2003, 2, 102, false, now - 1200,
            "{\"@type\":\"messageDocument\",\"document\":{\"file_name\":\"malloc-notes.pdf\",\"document\":{\"id\":701,\"size\":1843200}},\"caption\":{\"text\":\"\"}}",
            ",\"forward_info\":{\"@type\":\"messageForwardInfo\",\"origin\":{\"@type\":\"messageOriginHiddenUser\",\"sender_name\":\"dmitri\"},\"date\":1}");
        demo_message(json, sizeof(json), &used, 2002, 2, 103, false, now - 1300,
            "{\"@type\":\"messageChatAddMembers\",\"member_user_ids\":[103]}", NULL);
    } else {
        demo_message(json, sizeof(json), &used, 1007, 1, 101, false, now - 60,
            "{\"@type\":\"messageText\",\"text\":{\"text\":\"ok pushing the patch tonight\"}}", NULL);
        demo_message(json, sizeof(json), &used, 1006, 1, 101, false, now - 120,
            "{\"@type\":\"messageText\",\"text\":{\"text\":\"gonna test secret chats tomorrow\",\"entities\":[{\"offset\":11,\"length\":12,\"type\":{\"@type\":\"textEntityTypeBold\"}},{\"offset\":24,\"length\":8,\"type\":{\"@type\":\"textEntityTypeItalic\"}}]}}", NULL);
        demo_message(json, sizeof(json), &used, 1005, 1, 101, false, now - 180,
            "{\"@type\":\"messageVoiceNote\",\"voice_note\":{\"duration\":14,\"waveform\":\"\",\"voice\":{\"id\":601,\"size\":24100}},\"caption\":{\"text\":\"\"}}", NULL);
        demo_message(json, sizeof(json), &used, 1004, 1, 101, false, now - 240,
            "{\"@type\":\"messagePhoto\",\"photo\":{\"sizes\":[{\"type\":\"x\",\"width\":1280,\"height\":960,\"photo\":{\"id\":501,\"size\":217088}}]},\"caption\":{\"text\":\"\"}}", NULL);
        demo_message(json, sizeof(json), &used, 1003, 1, 999, true, now - 300,
            "{\"@type\":\"messageText\",\"text\":{\"text\":\"yeah 412K, boots before the kettle does \xE2\x98\x95\"}}",
            ",\"interaction_info\":{\"reactions\":{\"reactions\":[{\"type\":{\"@type\":\"reactionTypeEmoji\",\"emoji\":\"\xF0\x9F\x94\xA5\"},\"total_count\":1,\"is_chosen\":false}]}}");
        demo_message(json, sizeof(json), &used, 1002, 1, 101, false, now - 360,
            "{\"@type\":\"messageText\",\"text\":{\"text\":\"yo did the build go thru on the thinkpad\",\"entities\":[{\"offset\":11,\"length\":5,\"type\":{\"@type\":\"textEntityTypeTextUrl\",\"url\":\"https://example.org/build\"}},{\"offset\":32,\"length\":8,\"type\":{\"@type\":\"textEntityTypeCode\"}}]}}", NULL);
    }
    (void)snprintf(json + used, sizeof(json) - used, "]}");
    demo_feed(app, json);
    const bool album = strcmp(state, "album") == 0 || strcmp(state, "viewer-album") == 0;
    if (album && !group) {
        used = (size_t)snprintf(json, sizeof(json), "{\"@type\":\"messages\",\"@extra\":%lld,\"messages\":[",
                                (long long)app->history_generation);
        for (int k = 3; k >= 1; --k) {
            char content[512];
            snprintf(content, sizeof(content),
                "{\"@type\":\"messagePhoto\",\"photo\":{\"sizes\":[{\"type\":\"x\",\"width\":1280,\"height\":960,"
                "\"photo\":{\"id\":%d,\"size\":200000}}]},\"caption\":{\"text\":\"%s\"}}",
                510 + k, k == 1 ? "desk tour, part 1" : "");
            demo_message(json, sizeof(json), &used, 1007 + k, 1, 101, false, now - 30 + k, content, ",\"media_album_id\":\"77\"");
        }
        (void)snprintf(json + used, sizeof(json) - used, "]}");
        demo_feed(app, json);
    }
    for (size_t i = 0; i < app->message_count; ++i) {
        Message *message = &app->messages[i];
        if (message->media_kind == MEDIA_PHOTO && message->album_id != 0) {
            media_adopt(app, message->file_id, demo_desk_texture(app));
            copy_text(message->media_name, sizeof(message->media_name), "DESK.IFF");
        } else if (message->media_kind == MEDIA_PHOTO) {
            media_adopt(app, message->file_id, demo_desk_texture(app));
            copy_text(message->media_name, sizeof(message->media_name), "DESK.IFF");
        } else if (message->media_kind == MEDIA_VOICE) {
            for (size_t k = 0; k < sizeof(message->waveform); ++k)
                message->waveform[k] = (unsigned char)(6.0f + 24.0f * fabsf(sinf((float)k * 0.55f) * cosf((float)k * 0.21f)));
            message->waveform_count = sizeof(message->waveform);
        }
    }
    set_keyboard_focus(app, FOCUS_MESSAGES, 0U);
    app->history_at_newest = true;
    app->unread_after_id = 0;
    set_message_scroll(app, 0U);
    app->focused_message_id = app->message_count ? app->messages[app->message_count - 1U].id : 0;
    const ChatLayout layout = current_layout(app);
    if (strcmp(state, "unread") == 0) {
        app->unread_after_id = 1004;
        app->focused_message_id = 1005;
    }
    if (strcmp(state, "menu") == 0 || strcmp(state, "details") == 0) {
        Message *target = app->message_count > 3U ? &app->messages[app->message_count - 3U] : NULL;
        if (target) {
            app->focused_message_id = target->id;
            open_message_menu(app, target->id, layout.messages.x + layout.messages.w * 0.42f, layout.messages.y + px(app, 110.0f));
            if (strcmp(state, "details") == 0) app->menu_selection = 4U;
        }
    } else if (strcmp(state, "search") == 0) {
        activate_header(app, 3U);
        copy_text(app->message_query, sizeof(app->message_query), "patch");
    } else if (strcmp(state, "reply") == 0) {
        app->replying_to_id = 1006;
        copy_text(app->reply_sender, sizeof(app->reply_sender), "mara k.");
        copy_text(app->reply_text, sizeof(app->reply_text), "gonna test secret chats tomorrow");
        copy_text(app->input, sizeof(app->input), "send me the diff when ur done \xF0\x9F\x99\x8F");
        start_composer_edit(app);
    } else if (strcmp(state, "profile") == 0 || strcmp(state, "profile-group") == 0 || strcmp(state, "my-profile") == 0 ||
               strcmp(state, "profile-edit") == 0) {
        const bool mine = strcmp(state, "my-profile") == 0 || strcmp(state, "profile-edit") == 0;
        if (mine) open_my_profile(app);
        else open_chat_profile(app, strcmp(state, "profile-group") == 0 ? 2 : 1);
        char line[1024];
        const int generation = app->profile.generation;
        if (strcmp(state, "profile-group") == 0) {
            snprintf(line, sizeof(line), "{\"@type\":\"supergroup\",\"@extra\":\"profile:%d\",\"id\":5,\"usernames\":"
                     "{\"active_usernames\":[\"chackers\"]},\"member_count\":1287,\"is_channel\":false}", generation);
            demo_feed(app, line);
            snprintf(line, sizeof(line), "{\"@type\":\"supergroupFullInfo\",\"@extra\":\"profile:%d\",\"description\":"
                     "\"low-level C, linkers and the occasional flame war. no AI slop, no crypto. read the pinned rules before posting.\","
                     "\"member_count\":1287}", generation);
            demo_feed(app, line);
        } else {
            snprintf(line, sizeof(line), "{\"@type\":\"user\",\"@extra\":\"profile:%d\",\"id\":%d,\"first_name\":\"%s\","
                     "\"last_name\":\"%s\",\"usernames\":{\"active_usernames\":[\"%s\"]},\"phone_number\":\"%s\","
                     "\"status\":{\"@type\":\"%s\",\"was_online\":%lld},\"type\":{\"@type\":\"userTypeRegular\"}}",
                     generation, mine ? 999 : 101, mine ? "me" : "mara", mine ? "" : "k.", mine ? "tinytg_me" : "mara_k",
                     mine ? "4915550100" : "4915550199", mine ? "userStatusOnline" : "userStatusOffline", (long long)(now - 1800));
            demo_feed(app, line);
            snprintf(line, sizeof(line), "{\"@type\":\"userFullInfo\",\"@extra\":\"profile:%d\",\"bio\":{\"text\":\"%s\"}}",
                     generation, mine ? "building a telegram client for old thinkpads" : "kernel hacker, plant mom, bad at replying");
            demo_feed(app, line);
        }
        static const int counts[] = {124, 12, 40, 3};
        for (int i = 0; i < 4 && !mine; ++i) {
            snprintf(line, sizeof(line), "{\"@type\":\"count\",\"@extra\":\"profile:%d:count%d\",\"count\":%d}",
                     generation, i, counts[i]);
            demo_feed(app, line);
        }
        if (strcmp(state, "profile-edit") == 0) profile_activate(app, 1U);
    } else if (strncmp(state, "picker-", 7U) == 0) {
        static const char *const recent[] = {"\xF0\x9F\x91\x8D", "\xF0\x9F\x98\x82", "\xE2\x9D\xA4", "\xF0\x9F\x94\xA5", "\xF0\x9F\x99\x8F"};
        for (size_t i = 0U; i < sizeof(recent) / sizeof(recent[0]); ++i)
            copy_text(app->recent_emoji[app->recent_emoji_count++], sizeof(app->recent_emoji[0]), recent[i]);
        const bool stickers = strcmp(state, "picker-stickers") == 0 || strcmp(state, "picker-preview") == 0;
        const bool gifs = strcmp(state, "picker-gifs") == 0;
        open_picker(app, stickers ? PICKER_STICKERS : (gifs ? PICKER_GIFS : PICKER_EMOJI));
        if (strcmp(state, "picker-emoji") == 0) app->picker_index = 3U;
        char line[4096];
        const long long generation = (long long)app->picker_generation;
        if (stickers) {
            snprintf(line, sizeof(line), "{\"@type\":\"stickerSets\",\"@extra\":\"picker:%lld:sets\",\"sets\":["
                     "{\"id\":71,\"title\":\"Duck Life\",\"name\":\"ducklife\"},{\"id\":72,\"title\":\"Retro Cats\",\"name\":\"retrocats\"},"
                     "{\"id\":73,\"title\":\"Pixel Frogs\",\"name\":\"pixelfrogs\"}]}", generation);
            demo_feed(app, line);
            static const char *const faces[] = {"\xF0\x9F\x98\x8E", "\xF0\x9F\xA6\x86", "\xF0\x9F\x90\xB8", "\xF0\x9F\x98\xB9",
                                                "\xF0\x9F\x91\x8B", "\xF0\x9F\x8E\x89", "\xF0\x9F\x98\xB4", "\xF0\x9F\x91\x80",
                                                "\xE2\x98\x95", "\xF0\x9F\x8D\x95"};
            size_t written = (size_t)snprintf(line, sizeof(line), "{\"@type\":\"stickers\",\"@extra\":\"picker:%lld:recent\",\"stickers\":[", generation);
            for (size_t i = 0U; i < sizeof(faces) / sizeof(faces[0]) && written < sizeof(line) - 300U; ++i)
                written += (size_t)snprintf(line + written, sizeof(line) - written, "%s{\"width\":512,\"height\":512,\"emoji\":\"%s\","
                                         "\"format\":{\"@type\":\"stickerFormatTgs\"},\"sticker\":{\"id\":%zu}}",
                                         i ? "," : "", faces[i], 9000U + i);
            snprintf(line + written, sizeof(line) - written, "]}");
            demo_feed(app, line);
            app->picker_index = 6U;
            if (strcmp(state, "picker-preview") == 0) {
                app->preview_before_send = 1;
                picker_activate(app, app->picker_index);
            }
        } else if (gifs) {
            size_t written = (size_t)snprintf(line, sizeof(line), "{\"@type\":\"animations\",\"@extra\":\"picker:%lld:saved\",\"animations\":[", generation);
            for (size_t i = 0U; i < 7U; ++i)
                written += (size_t)snprintf(line + written, sizeof(line) - written, "%s{\"width\":320,\"height\":240,\"animation\":{\"id\":%zu}}",
                                         i ? "," : "", 9100U + i);
            snprintf(line + written, sizeof(line) - written, "]}");
            demo_feed(app, line);
            copy_text(app->gif_query, sizeof(app->gif_query), "cat");
            app->picker_index = 2U;
        }
    } else if (moderate) {
        Message *target = find_message(app, 2, 2006);
        if (target != NULL) {
            app->focused_message_id = target->id;
            open_moderation_menu(app, target, layout.messages.x + px(app, 120.0f), layout.messages.y + px(app, 80.0f));
        }
    } else if (strcmp(state, "voice-playing") == 0) {
        const char *path = "/tmp/tinytg-demo-voice.wav";
        FILE *wave = fopen(path, "wb");
        if (wave != NULL) {
            const uint32_t rate = 8000U;
            const uint32_t samples = rate * 14U;
            const uint32_t data_bytes = samples * 2U;
            const uint32_t riff = 36U + data_bytes;
            const uint32_t byte_rate = rate * 2U;
            unsigned char header[44] = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 1, 0};
            memcpy(header + 4, &riff, 4U);
            memcpy(header + 24, &rate, 4U);
            memcpy(header + 28, &byte_rate, 4U);
            header[32] = 2;
            header[34] = 16;
            memcpy(header + 36, "data", 4U);
            memcpy(header + 40, &data_bytes, 4U);
            fwrite(header, 1U, sizeof(header), wave);
            const int16_t silence[256] = {0};
            for (uint32_t i = 0U; i < samples; i += 256U) fwrite(silence, sizeof(silence[0]), SDL_min(256U, samples - i), wave);
            fclose(wave);
        }
        char line[512];
        snprintf(line, sizeof(line), "{\"@type\":\"updateFile\",\"file\":{\"id\":601,\"size\":24100,\"local\":{\"path\":\"%s\","
                 "\"is_downloading_completed\":true}}}", path);
        demo_feed(app, line);
        Message *voice = find_message(app, 1, 1005);
        if (voice != NULL) {
            toggle_message_audio(app, voice);
            audio_toggle(app);
            if (app->audio != NULL) audio_seek(app->audio, 5.0);
            app->focused_message_id = 1005;
        }
    } else if (strcmp(state, "sticker") == 0) {
        const char *path = "/tmp/tinytg-demo-sticker.tgs";
        gzFile packed = gzopen(path, "wb");
        if (packed != NULL) {
            gzputs(packed, "{\"v\":\"5.5.2\",\"fr\":30,\"ip\":0,\"op\":60,\"w\":512,\"h\":512,\"layers\":[{\"ty\":4,\"ip\":0,\"op\":60,\"st\":0,"
                           "\"ks\":{\"o\":{\"a\":0,\"k\":100},\"r\":{\"a\":0,\"k\":0},\"p\":{\"a\":0,\"k\":[256,256]},\"a\":{\"a\":0,\"k\":[0,0]},"
                           "\"s\":{\"a\":0,\"k\":[100,100]}},\"shapes\":[{\"ty\":\"el\",\"p\":{\"a\":0,\"k\":[0,0]},\"s\":{\"a\":0,\"k\":[400,400]}},"
                           "{\"ty\":\"fl\",\"c\":{\"a\":0,\"k\":[0.98,0.66,0.17,1]},\"o\":{\"a\":0,\"k\":100}}]}]}");
            gzclose(packed);
        }
        char line[1024];
        snprintf(line, sizeof(line), "{\"@type\":\"updateNewMessage\",\"message\":{\"@type\":\"message\",\"id\":1020,\"chat_id\":1,"
                 "\"date\":%lld,\"is_outgoing\":false,\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":101},"
                 "\"content\":{\"@type\":\"messageSticker\",\"sticker\":{\"set_id\":\"71\",\"width\":512,\"height\":512,\"emoji\":\"x\","
                 "\"format\":{\"@type\":\"stickerFormatTgs\"},\"sticker\":{\"id\":620,\"size\":900}}}}}", (long long)(now - 20));
        demo_feed(app, line);
        snprintf(line, sizeof(line), "{\"@type\":\"updateFile\",\"file\":{\"id\":620,\"size\":900,\"local\":{\"path\":\"%s\","
                 "\"is_downloading_completed\":true}}}", path);
        demo_feed(app, line);
    } else if (strcmp(state, "video-cards") == 0) {
        static const char mini[] =
            "iVBORw0KGgoAAAANSUhEUgAAABAAAAAMCAIAAADkharWAAABSUlEQVR42s3LPW7gIBAGUM7EIdzshs3+hGRTuHT5NSALIWEhiqEZWYJiROXSpU"
            "uXPluukdc/NUEMxEJmyAIBZIVsEILsEIEckBNyQW7IA1GTb8Y369vs2+IbfFt923wj33bfxLfDt9O3y7fbt8c3NUU2kW3kOfISGZHXyFtkirxH"
            "lshH5DPyFfmO/ERWU64mV5vrnOuSK3Jdc91ypVz3XCXXI9cz1yvXO9cnVzVRMVQslZnKQgVUViobFaKyUxEqB5WTykXlpvJQURMnw8lymjktnM"
            "Bp5bRxIk47J+F0cDo5XZxuTg8nNfVgerA9zD0sPaCHtYetB+ph70F6OHo4e7h6uHt4elDTcGY4O9w83DIchluH24aj4fbhZLhjuHO4a7h7uGc4"
            "hR8aPzVeNIzGL41Xjd8afzT+avzTeNOwGu8aHxr/NT71NwxfDqkBcAyUC7YAAAAASUVORK5CYII=";
        char line[2048];
        snprintf(line, sizeof(line), "{\"@type\":\"updateNewMessage\",\"message\":{\"id\":1014,\"chat_id\":1,\"date\":%lld,"
                 "\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":101},\"content\":{\"@type\":\"messageVideo\",\"video\":{"
                 "\"width\":1280,\"height\":720,\"duration\":83,\"file_name\":\"harbour.mp4\",\"minithumbnail\":{\"width\":16,\"height\":12,\"data\":\"%s\"},"
                 "\"video\":{\"id\":651,\"size\":9400000}}}}}", (long long)(now - 20), mini);
        demo_feed(app, line);
        snprintf(line, sizeof(line), "{\"@type\":\"updateNewMessage\",\"message\":{\"id\":1015,\"chat_id\":1,\"date\":%lld,"
                 "\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":101},\"content\":{\"@type\":\"messageVideoNote\",\"video_note\":{"
                 "\"length\":240,\"duration\":7,\"video\":{\"id\":652,\"size\":310000}}}}}", (long long)(now - 10));
        demo_feed(app, line);
    } else if (strncmp(state, "motion", 6U) == 0) {
        app->motion_frozen = true;
        app->motion_now = 1000U;
        if (strcmp(state, "motion-loading") == 0) {
            app->message_count = 0U;
            app->history_loading = true;
            app->history_exhausted = true;
        } else if (strcmp(state, "motion") == 0) {
            demo_feed(app, "{\"@type\":\"updateChatAction\",\"chat_id\":1,\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":101},"
                           "\"action\":{\"@type\":\"chatActionTyping\"}}");
            demo_feed(app, "{\"@type\":\"updateChatReadInbox\",\"chat_id\":4,\"unread_count\":12}");
            char update[640];
            snprintf(update, sizeof(update), "{\"@type\":\"updateMessageInteractionInfo\",\"chat_id\":1,\"message_id\":%lld,\"interaction_info\":{"
                     "\"reactions\":{\"reactions\":[{\"type\":{\"@type\":\"reactionTypeEmoji\",\"emoji\":\"\xF0\x9F\x94\xA5\"},"
                     "\"total_count\":2,\"is_chosen\":true}]}}}", (long long)app->messages[app->message_count - 1U].id);
            demo_feed(app, update);
            snprintf(update, sizeof(update), "{\"@type\":\"updateDeleteMessages\",\"chat_id\":1,\"message_ids\":[%lld],\"is_permanent\":true}",
                     (long long)app->messages[app->message_count - 2U].id);
            demo_feed(app, update);
            snprintf(update, sizeof(update), "{\"@type\":\"updateNewMessage\",\"message\":{\"id\":1030,\"chat_id\":1,\"date\":%lld,\"is_outgoing\":true,"
                     "\"sender_id\":{\"@type\":\"messageSenderUser\",\"user_id\":999},\"content\":{\"@type\":\"messageText\","
                     "\"text\":{\"text\":\"shipping it now\"}}}}", (long long)now);
            demo_feed(app, update);
            notify_info(app, "Done", "Forwarded to 2 chats.");
            copy_text(app->motion_sent, sizeof(app->motion_sent), "shipping it now");
            motion_add(app, MOTION_SEND, 0, 0U);
            app->input[0] = '\0';
            return;
        }
    } else if (strcmp(state, "forward") == 0 || strcmp(state, "select") == 0) {
        app->my_user_id = 999;
        selection_start(app, &app->messages[app->message_count - 1U]);
        selection_toggle(app, &app->messages[app->message_count - 3U]);
        if (strcmp(state, "forward") == 0) {
            forward_open_selection(app);
            forward_tick(app, 4);
            forward_tick(app, 999);
            app->forward_selected = 1U;
            forward_toggle(app, FORWARD_CAPTIONS);
            copy_text(app->forward_comment, sizeof(app->forward_comment), "have a look at this");
        }
    } else if (strcmp(state, "gif") == 0 || strcmp(state, "gif-caption") == 0 || strcmp(state, "gif-details") == 0) {
        Message *photo = NULL;
        for (size_t i = 0U; i < app->message_count; ++i) if (app->messages[i].photo_message) photo = &app->messages[i];
        if (photo != NULL) {
            photo->media_kind = MEDIA_ANIMATION;
            photo->media_duration = 3;
            photo->reply_to_id = 0;
            photo->reaction_count = 0U;
            photo->has_comments = false;
            photo->layout_generation = 0U;
            copy_text(photo->text, sizeof(photo->text), strcmp(state, "gif-caption") == 0 ? "it boots!" : "");
            photo->span_count = 0U;
            app->focused_message_id = photo->id;
            if (strcmp(state, "gif-details") == 0) app->details_message_id = photo->id;
        }
    } else if (strcmp(state, "video") == 0) {
        Message *photo = find_message(app, 1, 1006);
        if (photo != NULL) {
            photo->media_kind = MEDIA_VIDEO;
            photo->full_file_id = 640;
            photo->media_duration = 42;
            open_video_player(app, photo);
        }
    } else if (strcmp(state, "settings") == 0 || strcmp(state, "settings-notify") == 0 || strcmp(state, "settings-storage") == 0 ||
               strcmp(state, "settings-performance") == 0) {
        app->settings_open = true;
        if (strcmp(state, "settings-notify") == 0) app->settings_page = 5;
        if (strcmp(state, "settings-storage") == 0) {
            static const int64_t sizes[] = {96, 214, 12, 31, 48, 9};
            for (size_t i = 0U; i < SDL_arraysize(sizes); ++i) app->storage_bytes[i] = sizes[i] * 1024 * 1024;
            app->storage_known = true;
            app->storage_free = 38 * 1024;
            app->settings_page = 6;
        }
        if (strcmp(state, "settings-performance") == 0) {
            performance_measured(&app->performance, 1200, 4);
            app->settings_page = 7;
        }
    } else if (strcmp(state, "viewer-album") == 0) {
        Message *member = find_message(app, 1, 1009);
        if (member != NULL) activate_message_media(app, member);
    } else if (strcmp(state, "viewer") == 0 || strcmp(state, "viewer-zoom") == 0) {
        for (size_t i = 0; i < app->message_count; ++i) {
            if (app->messages[i].media_kind != MEDIA_PHOTO) continue;
            activate_message_media(app, &app->messages[i]);
            break;
        }
        if (strcmp(state, "viewer-zoom") == 0) {
            app->viewer_area = (Box){0.0f, 0.0f, 0.0f, 0.0f};
            app->viewer_zoom = 2.5f;
            app->viewer_pan_x = px(app, 120.0f);
            app->viewer_pan_y = -px(app, 60.0f);
        }
    } else if (strcmp(state, "details-open") == 0 && app->message_count > 2U) {
        app->details_message_id = app->messages[app->message_count - 3U].id;
    }
    copy_text(app->input, sizeof(app->input), app->input[0] ? app->input : "send me the diff when ur done");
}

#ifdef __linux__
/* Loading FFmpeg and Mesa takes longer than drawing a screen, so they are loaded once and shared by the forks. */
static void start_case(char *line, const char *output)
{
    char *fields[4] = {line, NULL, NULL, NULL};
    for (size_t i = 1U; i < 4U; ++i) {
        fields[i] = fields[i - 1U] != NULL ? strchr(fields[i - 1U], '|') : NULL;
        if (fields[i] != NULL) *fields[i]++ = '\0';
    }
    char *end = fields[3] != NULL ? strchr(fields[3], '|') : NULL;
    if (end != NULL) *end = '\0';
    char path[1100];
    snprintf(path, sizeof(path), "%.900s/%.120s.log", output, fields[0]);
    const int log = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (log >= 0) { (void)dup2(log, STDOUT_FILENO); (void)dup2(log, STDERR_FILENO); close(log); }
    snprintf(path, sizeof(path), "%.900s/%.120s.png", output, fields[0]);
    setenv("TINYTG_SCREENSHOT", path, 1);
    setenv("TINYTG_DEMO_STATE", fields[1] != NULL ? fields[1] : "", 1);
    setenv("TINYTG_WINDOW_SIZE", fields[2] != NULL ? fields[2] : "", 1);
    setenv("TINYTG_DEMO_KEYS", fields[3] != NULL ? fields[3] : "", 1);
    (void)alarm(60U);
}

bool demo_run_cases(void)
{
    const char *list = getenv("TINYTG_CASES");
    const char *output = getenv("TINYTG_CASE_OUTPUT");
    if (list == NULL || output == NULL) return false;
    /* Read before forking: children share the file offset, and exit() would rewind it under the parent. */
    size_t size = 0U;
    char *text = SDL_LoadFile(list, &size);
    if (text == NULL) return false;
    int running = 0;
    char *next = text;
    while (next != NULL && *next != '\0') {
        char *line = next;
        next = strchr(line, '\n');
        if (next != NULL) *next++ = '\0';
        if (line[0] == '\0') continue;
        if (running == 2 && wait(NULL) > 0) --running;
        const pid_t child = fork();
        if (child == 0) {
            start_case(line, output);
            return false;
        }
        if (child > 0) ++running;
    }
    SDL_free(text);
    while (wait(NULL) > 0) continue;
    return true;
}
#else
bool demo_run_cases(void) { return false; }
#endif
