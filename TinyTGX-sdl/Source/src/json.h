#ifndef TINYTG_JSON_H
#define TINYTG_JSON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum JsonType {
    JSON_NULL,
    JSON_BOOL,
    JSON_NUMBER,
    JSON_STRING,
    JSON_ARRAY,
    JSON_OBJECT
} JsonType;

typedef struct JsonValue JsonValue;

typedef struct JsonPair {
    char *key;
    JsonValue *value;
    struct JsonPair *next;
} JsonPair;

struct JsonValue {
    JsonType type;
    char *text;
    JsonValue *first;
    JsonValue *next;
    JsonPair *members;
};

JsonValue *json_parse(const char *source);
void json_destroy(JsonValue *value);
const JsonValue *json_get(const JsonValue *object, const char *key);
const JsonValue *json_at(const JsonValue *array, size_t index);
size_t json_count(const JsonValue *array);
const char *json_string(const JsonValue *value);
int64_t json_integer(const JsonValue *value, int64_t fallback);

#endif
