#include "json.h"

#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

typedef struct Parser {
    const char *cursor;
    unsigned depth;
} Parser;

static char *duplicate_text(const char *source)
{
    const size_t length = strlen(source);
    char *copy = malloc(length + 1U);
    if (copy != NULL) memcpy(copy, source, length + 1U);
    return copy;
}

static void skip_space(Parser *parser)
{
    while (isspace((unsigned char)*parser->cursor)) {
        ++parser->cursor;
    }
}

static void free_members(JsonPair *pair)
{
    while (pair != NULL) {
        JsonPair *next = pair->next;
        free(pair->key);
        json_destroy(pair->value);
        free(pair);
        pair = next;
    }
}

void json_destroy(JsonValue *value)
{
    if (value == NULL) {
        return;
    }
    free(value->text);
    free_members(value->members);
    JsonValue *child = value->first;
    while (child != NULL) {
        JsonValue *next = child->next;
        child->next = NULL;
        json_destroy(child);
        child = next;
    }
    free(value);
}

static JsonValue *new_value(JsonType type)
{
    JsonValue *value = calloc(1, sizeof(*value));
    if (value != NULL) {
        value->type = type;
    }
    return value;
}

static int hex_value(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void append_utf8(char *buffer, size_t *length, uint32_t codepoint)
{
    if (codepoint <= 0x7fU) {
        buffer[(*length)++] = (char)codepoint;
    } else if (codepoint <= 0x7ffU) {
        buffer[(*length)++] = (char)(0xc0U | (codepoint >> 6U));
        buffer[(*length)++] = (char)(0x80U | (codepoint & 0x3fU));
    } else if (codepoint <= 0xffffU) {
        buffer[(*length)++] = (char)(0xe0U | (codepoint >> 12U));
        buffer[(*length)++] = (char)(0x80U | ((codepoint >> 6U) & 0x3fU));
        buffer[(*length)++] = (char)(0x80U | (codepoint & 0x3fU));
    } else {
        buffer[(*length)++] = (char)(0xf0U | (codepoint >> 18U));
        buffer[(*length)++] = (char)(0x80U | ((codepoint >> 12U) & 0x3fU));
        buffer[(*length)++] = (char)(0x80U | ((codepoint >> 6U) & 0x3fU));
        buffer[(*length)++] = (char)(0x80U | (codepoint & 0x3fU));
    }
}

static bool read_hex4(Parser *parser, uint32_t *result)
{
    uint32_t value = 0;
    for (int i = 0; i < 4; ++i) {
        const int digit = hex_value(*parser->cursor++);
        if (digit < 0) return false;
        value = value * 16U + (uint32_t)digit;
    }
    *result = value;
    return true;
}

static char *parse_string(Parser *parser)
{
    if (*parser->cursor != '"') return NULL;
    ++parser->cursor;
    const size_t capacity = strlen(parser->cursor) + 1U;
    char *result = malloc(capacity);
    if (result == NULL) return NULL;
    size_t length = 0;
    while (*parser->cursor != '\0' && *parser->cursor != '"') {
        unsigned char c = (unsigned char)*parser->cursor++;
        if (c == '\\') {
            const char escaped = *parser->cursor++;
            switch (escaped) {
                case '"': result[length++] = '"'; break;
                case '\\': result[length++] = '\\'; break;
                case '/': result[length++] = '/'; break;
                case 'b': result[length++] = '\b'; break;
                case 'f': result[length++] = '\f'; break;
                case 'n': result[length++] = '\n'; break;
                case 'r': result[length++] = '\r'; break;
                case 't': result[length++] = '\t'; break;
                case 'u': {
                    uint32_t codepoint = 0;
                    if (!read_hex4(parser, &codepoint)) {
                        free(result);
                        return NULL;
                    }
                    if (codepoint >= 0xd800U && codepoint <= 0xdbffU &&
                        parser->cursor[0] == '\\' && parser->cursor[1] == 'u') {
                        parser->cursor += 2;
                        uint32_t low = 0;
                        if (!read_hex4(parser, &low) || low < 0xdc00U || low > 0xdfffU) {
                            free(result);
                            return NULL;
                        }
                        codepoint = 0x10000U + ((codepoint - 0xd800U) << 10U) + (low - 0xdc00U);
                    }
                    append_utf8(result, &length, codepoint);
                    break;
                }
                default: free(result); return NULL;
            }
        } else {
            if (c < 0x20U) {
                free(result);
                return NULL;
            }
            result[length++] = (char)c;
        }
    }
    if (*parser->cursor != '"') {
        free(result);
        return NULL;
    }
    ++parser->cursor;
    result[length] = '\0';
    return result;
}

static JsonValue *parse_value(Parser *parser);

static JsonValue *parse_array(Parser *parser)
{
    JsonValue *array = new_value(JSON_ARRAY);
    if (array == NULL) return NULL;
    ++parser->cursor;
    skip_space(parser);
    JsonValue **tail = &array->first;
    while (*parser->cursor != ']' && *parser->cursor != '\0') {
        JsonValue *item = parse_value(parser);
        if (item == NULL) goto fail;
        *tail = item;
        tail = &item->next;
        skip_space(parser);
        if (*parser->cursor == ',') {
            ++parser->cursor;
            skip_space(parser);
        } else if (*parser->cursor != ']') {
            goto fail;
        }
    }
    if (*parser->cursor != ']') goto fail;
    ++parser->cursor;
    return array;
fail:
    json_destroy(array);
    return NULL;
}

static JsonValue *parse_object(Parser *parser)
{
    JsonValue *object = new_value(JSON_OBJECT);
    if (object == NULL) return NULL;
    ++parser->cursor;
    skip_space(parser);
    JsonPair **tail = &object->members;
    while (*parser->cursor != '}' && *parser->cursor != '\0') {
        char *key = parse_string(parser);
        if (key == NULL) goto fail;
        skip_space(parser);
        if (*parser->cursor++ != ':') {
            free(key);
            goto fail;
        }
        skip_space(parser);
        JsonValue *member_value = parse_value(parser);
        if (member_value == NULL) {
            free(key);
            goto fail;
        }
        JsonPair *pair = malloc(sizeof(*pair));
        if (pair == NULL) {
            free(key);
            json_destroy(member_value);
            goto fail;
        }
        pair->key = key;
        pair->value = member_value;
        pair->next = NULL;
        *tail = pair;
        tail = &pair->next;
        skip_space(parser);
        if (*parser->cursor == ',') {
            ++parser->cursor;
            skip_space(parser);
        } else if (*parser->cursor != '}') {
            goto fail;
        }
    }
    if (*parser->cursor != '}') goto fail;
    ++parser->cursor;
    return object;
fail:
    json_destroy(object);
    return NULL;
}

static JsonValue *parse_value(Parser *parser)
{
    skip_space(parser);
    if (++parser->depth > 64U) {
        --parser->depth;
        return NULL;
    }
    JsonValue *value = NULL;
    if (*parser->cursor == '{') {
        value = parse_object(parser);
    } else if (*parser->cursor == '[') {
        value = parse_array(parser);
    } else if (*parser->cursor == '"') {
        value = new_value(JSON_STRING);
        if (value != NULL) value->text = parse_string(parser);
        if (value != NULL && value->text == NULL) {
            json_destroy(value);
            value = NULL;
        }
    } else if (strncmp(parser->cursor, "true", 4) == 0 || strncmp(parser->cursor, "false", 5) == 0) {
        value = new_value(JSON_BOOL);
        if (value != NULL) {
            value->text = duplicate_text(*parser->cursor == 't' ? "true" : "false");
            parser->cursor += *parser->cursor == 't' ? 4 : 5;
        }
    } else if (strncmp(parser->cursor, "null", 4) == 0) {
        value = new_value(JSON_NULL);
        parser->cursor += 4;
    } else {
        const char *start = parser->cursor;
        if (*parser->cursor == '-') ++parser->cursor;
        while (isdigit((unsigned char)*parser->cursor)) ++parser->cursor;
        if (*parser->cursor == '.') {
            ++parser->cursor;
            while (isdigit((unsigned char)*parser->cursor)) ++parser->cursor;
        }
        if (*parser->cursor == 'e' || *parser->cursor == 'E') {
            ++parser->cursor;
            if (*parser->cursor == '+' || *parser->cursor == '-') ++parser->cursor;
            while (isdigit((unsigned char)*parser->cursor)) ++parser->cursor;
        }
        if (parser->cursor == start) {
            --parser->depth;
            return NULL;
        }
        value = new_value(JSON_NUMBER);
        if (value != NULL) {
            const size_t length = (size_t)(parser->cursor - start);
            value->text = malloc(length + 1U);
            if (value->text != NULL) {
                memcpy(value->text, start, length);
                value->text[length] = '\0';
            } else {
                json_destroy(value);
                value = NULL;
            }
        }
    }
    --parser->depth;
    return value;
}

JsonValue *json_parse(const char *source)
{
    if (source == NULL) return NULL;
    Parser parser = {.cursor = source, .depth = 0U};
    JsonValue *value = parse_value(&parser);
    skip_space(&parser);
    if (value == NULL || *parser.cursor != '\0') {
        json_destroy(value);
        return NULL;
    }
    return value;
}

const JsonValue *json_get(const JsonValue *object, const char *key)
{
    if (object == NULL || object->type != JSON_OBJECT || key == NULL) return NULL;
    for (const JsonPair *pair = object->members; pair != NULL; pair = pair->next) {
        if (strcmp(pair->key, key) == 0) return pair->value;
    }
    return NULL;
}

const JsonValue *json_at(const JsonValue *array, size_t index)
{
    if (array == NULL || array->type != JSON_ARRAY) return NULL;
    const JsonValue *item = array->first;
    while (item != NULL && index > 0U) {
        item = item->next;
        --index;
    }
    return item;
}

size_t json_count(const JsonValue *array)
{
    if (array == NULL || array->type != JSON_ARRAY) return 0U;
    size_t count = 0U;
    for (const JsonValue *item = array->first; item != NULL; item = item->next) ++count;
    return count;
}

const char *json_string(const JsonValue *value)
{
    return value != NULL && value->type == JSON_STRING ? value->text : NULL;
}

int64_t json_integer(const JsonValue *value, int64_t fallback)
{
    if (value == NULL || (value->type != JSON_NUMBER && value->type != JSON_STRING) || value->text == NULL) return fallback;
    errno = 0;
    char *end = NULL;
    const long long parsed = strtoll(value->text, &end, 10);
    if (errno != 0 || end == value->text || *end != '\0') return fallback;
    return (int64_t)parsed;
}
