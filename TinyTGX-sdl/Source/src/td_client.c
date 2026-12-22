#define _POSIX_C_SOURCE 200809L

#include "td_client.h"
#include "json.h"

#include <SDL3/SDL.h>

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef void *(*TdCreateFn)(void);
typedef void (*TdSendFn)(void *, const char *);
typedef const char *(*TdReceiveFn)(void *, double);
typedef const char *(*TdExecuteFn)(void *, const char *);
typedef void (*TdDestroyFn)(void *);

typedef struct QueueNode {
    char *text;
    JsonValue *value;
    struct QueueNode *next;
} QueueNode;

enum { COMMAND_QUEUE_LIMIT = 256, EVENT_QUEUE_LIMIT = 2048 };

struct TdClient {
    SDL_Mutex *mutex;
    SDL_Thread *thread;
    QueueNode *commands_head;
    QueueNode *commands_tail;
    QueueNode *events_head;
    QueueNode *events_tail;
    size_t command_count;
    size_t event_count;
    bool stopping;
    Uint32 wake_event;
};

typedef struct TdApi {
    SDL_SharedObject *library;
    TdCreateFn create;
    TdSendFn send;
    TdReceiveFn receive;
    TdExecuteFn execute;
    TdDestroyFn destroy;
} TdApi;

static void free_queue(QueueNode *node)
{
    while (node != NULL) {
        QueueNode *next = node->next;
        free(node->text);
        if (node->value != NULL) json_destroy(node->value);
        free(node);
        node = next;
    }
}

static bool queue_push(QueueNode **head, QueueNode **tail, size_t *count, size_t limit,
                       const char *text)
{
    if (*count >= limit) return false;
    QueueNode *node = malloc(sizeof(*node));
    if (node == NULL) return false;
    node->text = strdup(text);
    node->value = NULL;
    if (node->text == NULL) {
        free(node);
        return false;
    }
    node->next = NULL;
    if (*tail != NULL) (*tail)->next = node;
    else *head = node;
    *tail = node;
    ++*count;
    return true;
}

static void append_node(QueueNode **head, QueueNode **tail, size_t *count, QueueNode *node)
{
    node->next = NULL;
    if (*tail != NULL) (*tail)->next = node;
    else *head = node;
    *tail = node;
    ++*count;
}

static bool push_update(TdClient *client, const char *text)
{
    JsonValue *value = json_parse(text);
    if (value == NULL) return false;
    QueueNode *node = malloc(sizeof(*node));
    if (node == NULL) {
        json_destroy(value);
        return false;
    }
    node->text = NULL;
    node->value = value;
    for (;;) {
        SDL_LockMutex(client->mutex);
        if (client->event_count < EVENT_QUEUE_LIMIT || client->stopping) break;
        SDL_UnlockMutex(client->mutex);
        SDL_Delay(2);
    }
    if (client->stopping) {
        SDL_UnlockMutex(client->mutex);
        json_destroy(value);
        free(node);
        return false;
    }
    const bool was_empty = client->event_count == 0U;
    append_node(&client->events_head, &client->events_tail, &client->event_count, node);
    const Uint32 wake = client->wake_event;
    SDL_UnlockMutex(client->mutex);
    if (was_empty && wake != 0U) {
        SDL_Event event;
        SDL_zero(event);
        event.type = wake;
        (void)SDL_PushEvent(&event);
    }
    return true;
}

static char *json_quote(const char *text)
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
            quoted[out++] = '\\'; quoted[out++] = 'n';
        } else if (c == '\r') {
            quoted[out++] = '\\'; quoted[out++] = 'r';
        } else if (c == '\t') {
            quoted[out++] = '\\'; quoted[out++] = 't';
        } else if (c < 0x20U) {
            const int count = snprintf(quoted + out, 7U, "\\u%04x", (unsigned)c);
            if (count < 0) { free(quoted); return NULL; }
            out += (size_t)count;
        } else {
            quoted[out++] = (char)c;
        }
    }
    quoted[out++] = '"';
    quoted[out] = '\0';
    return quoted;
}

static bool ensure_directory(const char *path)
{
    if (mkdir(path, S_IRWXU) == 0 || errno == EEXIST) {
        struct stat info;
        return stat(path, &info) == 0 && S_ISDIR(info.st_mode);
    }
    return false;
}

static bool make_data_paths(char *data_dir, size_t data_size, char *db_dir, size_t db_size)
{
    const char *xdg = getenv("XDG_DATA_HOME");
    const char *home = getenv("HOME");
    if (xdg != NULL && xdg[0] == '/') {
        if (snprintf(data_dir, data_size, "%s/tinytg", xdg) >= (int)data_size) return false;
        if (!ensure_directory(xdg)) return false;
    } else {
        if (home == NULL || home[0] == '\0') return false;
        char local_dir[1024];
        char share_dir[1024];
        if (snprintf(local_dir, sizeof(local_dir), "%s/.local", home) >= (int)sizeof(local_dir) ||
            snprintf(share_dir, sizeof(share_dir), "%s/.local/share", home) >= (int)sizeof(share_dir) ||
            snprintf(data_dir, data_size, "%s/.local/share/tinytg", home) >= (int)data_size) return false;
        if (!ensure_directory(local_dir) || !ensure_directory(share_dir)) return false;
    }
    if (!ensure_directory(data_dir)) return false;
    if (snprintf(db_dir, db_size, "%s/tdlib", data_dir) >= (int)db_size) return false;
    return ensure_directory(db_dir);
}

static bool load_or_create_key(const char *data_dir, char *encoded, size_t encoded_size)
{
    char path[1200];
    if (snprintf(path, sizeof(path), "%s/database.key", data_dir) >= (int)sizeof(path)) return false;
    uint8_t bytes[32];
    const int existing = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (existing >= 0) {
        size_t received = 0U;
        while (received < sizeof(bytes)) {
            const ssize_t amount = read(existing, bytes + received, sizeof(bytes) - received);
            if (amount <= 0) break;
            received += (size_t)amount;
        }
        close(existing);
        if (received != sizeof(bytes)) return false;
    } else {
        const int random_fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
        if (random_fd < 0) return false;
        size_t received = 0U;
        while (received < sizeof(bytes)) {
            const ssize_t amount = read(random_fd, bytes + received, sizeof(bytes) - received);
            if (amount <= 0) break;
            received += (size_t)amount;
        }
        close(random_fd);
        if (received != sizeof(bytes)) return false;
        const int output = open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW,
                                S_IRUSR | S_IWUSR);
        if (output < 0) return false;
        received = 0U;
        while (received < sizeof(bytes)) {
            const ssize_t amount = write(output, bytes + received, sizeof(bytes) - received);
            if (amount <= 0) break;
            received += (size_t)amount;
        }
        const bool saved = received == sizeof(bytes) && fsync(output) == 0;
        close(output);
        if (!saved) {
            unlink(path);
            return false;
        }
    }

    static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (encoded_size < 45U) return false;
    size_t out = 0U;
    for (size_t i = 0U; i < sizeof(bytes); i += 3U) {
        const uint32_t a = bytes[i];
        const uint32_t b = i + 1U < sizeof(bytes) ? bytes[i + 1U] : 0U;
        const uint32_t c = i + 2U < sizeof(bytes) ? bytes[i + 2U] : 0U;
        encoded[out++] = alphabet[(a >> 2U) & 63U];
        encoded[out++] = alphabet[((a << 4U) | (b >> 4U)) & 63U];
        encoded[out++] = i + 1U < sizeof(bytes) ? alphabet[((b << 2U) | (c >> 6U)) & 63U] : '=';
        encoded[out++] = i + 2U < sizeof(bytes) ? alphabet[c & 63U] : '=';
    }
    encoded[out] = '\0';
    return true;
}

static bool load_td_api(TdApi *api, char *error, size_t error_size)
{
    const char *path = getenv("TDLIB_LIBRARY");
    if (path == NULL || path[0] == '\0') path = "libtdjson.so";
    api->library = SDL_LoadObject(path);
    if (api->library == NULL) {
        snprintf(error, error_size, "TDLib load failed (%s): %s", path, SDL_GetError());
        return false;
    }
    api->create = (TdCreateFn)SDL_LoadFunction(api->library, "td_json_client_create");
    api->send = (TdSendFn)SDL_LoadFunction(api->library, "td_json_client_send");
    api->receive = (TdReceiveFn)SDL_LoadFunction(api->library, "td_json_client_receive");
    api->execute = (TdExecuteFn)SDL_LoadFunction(api->library, "td_json_client_execute");
    api->destroy = (TdDestroyFn)SDL_LoadFunction(api->library, "td_json_client_destroy");
    if (api->create == NULL || api->send == NULL || api->receive == NULL ||
        api->execute == NULL || api->destroy == NULL) {
        snprintf(error, error_size, "TDLib library is missing required td_json_client symbols.");
        SDL_UnloadObject(api->library);
        memset(api, 0, sizeof(*api));
        return false;
    }
    return true;
}

static void push_error(TdClient *client, const char *message)
{
    char response[1200];
    char *quoted = json_quote(message);
    if (quoted == NULL) return;
    snprintf(response, sizeof(response), "{\"@type\":\"tinyError\",\"message\":%s}", quoted);
    free(quoted);
    (void)push_update(client, response);
}

static void configure_tdlib(TdApi *api, void *td, const char *response,
                            const char *api_id, const char *api_hash,
                            const char *db_dir, const char *files_dir,
                            const char *encryption_key)
{
    JsonValue *root = json_parse(response);
    const JsonValue *auth = json_get(root, "authorization_state");
    const char *type = json_string(json_get(auth, "@type"));
    const char *root_type = json_string(json_get(root, "@type"));
    if (type == NULL && root_type != NULL && strncmp(root_type, "authorizationState", 18U) == 0) {
        type = root_type;
    }

    if (type != NULL && strcmp(type, "authorizationStateWaitTdlibParameters") == 0) {
        char *hash_json = json_quote(api_hash);
        char *db_json = json_quote(db_dir);
        char *files_json = json_quote(files_dir);
        char *key_json = json_quote(encryption_key);
        if (hash_json != NULL && db_json != NULL && files_json != NULL && key_json != NULL) {
            char request[8192];
            const int size = snprintf(request, sizeof(request),
                "{\"@type\":\"setTdlibParameters\",\"use_test_dc\":false,"
                "\"database_directory\":%s,\"files_directory\":%s,"
                "\"database_encryption_key\":%s,\"use_file_database\":true,"
                "\"use_chat_info_database\":true,\"use_message_database\":true,"
                "\"use_secret_chats\":false,\"api_id\":%s,\"api_hash\":%s,"
                "\"system_language_code\":\"en\",\"device_model\":\"Linux\","
                "\"system_version\":\"Linux\",\"application_version\":\"0.9.1\"}",
                db_json, files_json, key_json, api_id, hash_json);
            if (size > 0 && (size_t)size < sizeof(request)) api->send(td, request);
        }
        free(hash_json);
        free(db_json);
        free(files_json);
        free(key_json);
    }
    json_destroy(root);
}

static int worker_main(void *userdata)
{
    TdClient *client = userdata;
    TdApi api = {0};
    char error[1024];
    if (!load_td_api(&api, error, sizeof(error))) {
        push_error(client, error);
        return 1;
    }

    const char *api_id = getenv("TELEGRAM_API_ID");
    const char *api_hash = getenv("TELEGRAM_API_HASH");
    if (api_id == NULL || api_hash == NULL || api_id[0] == '\0' || api_hash[0] == '\0') {
        push_error(client, "Set TELEGRAM_API_ID and TELEGRAM_API_HASH before launch.");
        SDL_UnloadObject(api.library);
        return 1;
    }
    char *id_end = NULL;
    const long api_id_number = strtol(api_id, &id_end, 10);
    if (id_end == api_id || *id_end != '\0' || api_id_number <= 0L) {
        push_error(client, "TELEGRAM_API_ID must be a positive integer.");
        SDL_UnloadObject(api.library);
        return 1;
    }

    char data_dir[1024];
    char db_dir[1100];
    char files_dir[1100];
    char encryption_key[48];
    if (!make_data_paths(data_dir, sizeof(data_dir), db_dir, sizeof(db_dir)) ||
        !load_or_create_key(data_dir, encryption_key, sizeof(encryption_key))) {
        push_error(client, "Could not prepare private TDLib storage under XDG_DATA_HOME or ~/.local/share.");
        SDL_UnloadObject(api.library);
        return 1;
    }
    if (snprintf(files_dir, sizeof(files_dir), "%s/files", data_dir) >= (int)sizeof(files_dir) ||
        !ensure_directory(files_dir)) {
        push_error(client, "Could not prepare TDLib media storage.");
        SDL_UnloadObject(api.library);
        return 1;
    }

    void *td = api.create();
    if (td == NULL) {
        push_error(client, "TDLib client creation failed.");
        SDL_UnloadObject(api.library);
        return 1;
    }
    (void)api.execute(NULL, "{\"@type\":\"setLogStream\",\"log_stream\":{\"@type\":\"logStreamEmpty\"}}");
    api.send(td, "{\"@type\":\"getAuthorizationState\"}");

    for (;;) {
        SDL_LockMutex(client->mutex);
        QueueNode *commands = client->commands_head;
        client->commands_head = client->commands_tail = NULL;
        client->command_count = 0U;
        const bool stopping = client->stopping;
        SDL_UnlockMutex(client->mutex);
        if (stopping) {
            free_queue(commands);
            break;
        }
        const bool sent = commands != NULL;
        while (commands != NULL) {
            QueueNode *next = commands->next;
            api.send(td, commands->text);
            free(commands->text);
            free(commands);
            commands = next;
        }
        const char *response = api.receive(td, sent ? 0.0 : 0.02);
        while (response != NULL) {
            configure_tdlib(&api, td, response, api_id, api_hash, db_dir, files_dir, encryption_key);
            (void)push_update(client, response);
            response = api.receive(td, 0.0);
        }
    }
    api.destroy(td);
    SDL_UnloadObject(api.library);
    return 0;
}

TdClient *td_client_start(void)
{
    TdClient *client = calloc(1, sizeof(*client));
    if (client == NULL) return NULL;
    client->mutex = SDL_CreateMutex();
    if (client->mutex == NULL) {
        free(client);
        return NULL;
    }
    client->thread = SDL_CreateThread(worker_main, "TinyTG TDLib", client);
    if (client->thread == NULL) {
        SDL_DestroyMutex(client->mutex);
        free(client);
        return NULL;
    }
    return client;
}

bool td_client_send(TdClient *client, const char *request)
{
    if (client == NULL || request == NULL) return false;
    SDL_LockMutex(client->mutex);
    const bool queued = !client->stopping &&
        queue_push(&client->commands_head, &client->commands_tail, &client->command_count,
                   COMMAND_QUEUE_LIMIT, request);
    SDL_UnlockMutex(client->mutex);
    return queued;
}

JsonValue *td_client_pop_update(TdClient *client)
{
    if (client == NULL) return NULL;
    SDL_LockMutex(client->mutex);
    QueueNode *node = client->events_head;
    if (node != NULL) {
        client->events_head = node->next;
        if (client->events_head == NULL) client->events_tail = NULL;
        --client->event_count;
    }
    SDL_UnlockMutex(client->mutex);
    if (node == NULL) return NULL;
    JsonValue *value = node->value;
    free(node);
    return value;
}

void td_client_set_wake(TdClient *client, Uint32 event_type)
{
    if (client == NULL) return;
    SDL_LockMutex(client->mutex);
    client->wake_event = event_type;
    SDL_UnlockMutex(client->mutex);
}

size_t td_client_pending(TdClient *client)
{
    if (client == NULL) return 0U;
    SDL_LockMutex(client->mutex);
    const size_t count = client->event_count;
    SDL_UnlockMutex(client->mutex);
    return count;
}

void td_client_stop(TdClient *client)
{
    if (client == NULL) return;
    SDL_LockMutex(client->mutex);
    client->stopping = true;
    SDL_UnlockMutex(client->mutex);
    SDL_WaitThread(client->thread, NULL);
    free_queue(client->commands_head);
    free_queue(client->events_head);
    SDL_DestroyMutex(client->mutex);
    free(client);
}
