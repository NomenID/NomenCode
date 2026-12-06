/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#include "json.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    NcArena *arena;
    const char *src;
    size_t len;
    size_t pos;
    const char *error;
    size_t error_pos;
} JsonParser;

static NcJson *parse_value(JsonParser *p);

static void skip_ws(JsonParser *p)
{
    while (p->pos < p->len) {
        char c = p->src[p->pos];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') p->pos++;
        else break;
    }
}

static void set_error(JsonParser *p, const char *msg, size_t pos)
{
    if (p->error) return;
    p->error = msg;
    p->error_pos = pos;
}

static NcJson *new_json(JsonParser *p, NcJsonType type)
{
    NcJson *v = (NcJson *)nc_arena_alloc(p->arena, sizeof(NcJson));
    v->type = type;
    return v;
}

static int hex_value(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int parse_hex4(JsonParser *p, unsigned *out)
{
    if (p->pos + 4 > p->len) return 0;
    unsigned v = 0;
    int i;
    for (i = 0; i < 4; i++) {
        int h = hex_value(p->src[p->pos + (size_t)i]);
        if (h < 0) return 0;
        v = v * 16 + (unsigned)h;
    }
    p->pos += 4;
    *out = v;
    return 1;
}

static char *parse_string_raw(JsonParser *p)
{
    size_t start = p->pos;
    if (p->pos >= p->len || p->src[p->pos] != '"') {
        set_error(p, "expected string", p->pos);
        return NULL;
    }
    p->pos++;

    NcBuf out;
    nc_buf_init(&out);
    while (p->pos < p->len) {
        unsigned char c = (unsigned char)p->src[p->pos];
        if (c == '"') {
            p->pos++;
            return nc_buf_take(&out);
        }
        if (c == '\\') {
            p->pos++;
            if (p->pos >= p->len) break;
            char esc = p->src[p->pos++];
            switch (esc) {
            case '"': nc_buf_putc(&out, '"'); break;
            case '\\': nc_buf_putc(&out, '\\'); break;
            case '/': nc_buf_putc(&out, '/'); break;
            case 'b': nc_buf_putc(&out, '\b'); break;
            case 'f': nc_buf_putc(&out, '\f'); break;
            case 'n': nc_buf_putc(&out, '\n'); break;
            case 'r': nc_buf_putc(&out, '\r'); break;
            case 't': nc_buf_putc(&out, '\t'); break;
            case 'u': {
                unsigned cp = 0;
                if (!parse_hex4(p, &cp)) {
                    nc_buf_free(&out);
                    set_error(p, "invalid unicode escape", p->pos);
                    return NULL;
                }
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    if (p->pos + 2 > p->len || p->src[p->pos] != '\\' || p->src[p->pos + 1] != 'u') {
                        nc_buf_free(&out);
                        set_error(p, "unpaired surrogate", p->pos);
                        return NULL;
                    }
                    p->pos += 2;
                    unsigned low = 0;
                    if (!parse_hex4(p, &low) || low < 0xDC00 || low > 0xDFFF) {
                        nc_buf_free(&out);
                        set_error(p, "invalid surrogate pair", p->pos);
                        return NULL;
                    }
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                }
                char enc[4];
                size_t n = nc_utf8_encode(cp, enc);
                nc_buf_putn(&out, enc, n);
                break;
            }
            default:
                nc_buf_free(&out);
                set_error(p, "invalid escape", p->pos - 1);
                return NULL;
            }
            continue;
        }
        if (c < 0x20) {
            nc_buf_free(&out);
            set_error(p, "control character in string", p->pos);
            return NULL;
        }
        nc_buf_putc(&out, (char)c);
        p->pos++;
    }
    (void)start;
    nc_buf_free(&out);
    set_error(p, "unterminated string", p->pos);
    return NULL;
}

static NcJson *parse_number(JsonParser *p)
{
    size_t start = p->pos;
    if (p->pos < p->len && p->src[p->pos] == '-') p->pos++;
    if (p->pos >= p->len || !nc_is_digit((unsigned char)p->src[p->pos])) {
        set_error(p, "invalid number", start);
        return NULL;
    }
    if (p->src[p->pos] == '0') {
        p->pos++;
    } else {
        while (p->pos < p->len && nc_is_digit((unsigned char)p->src[p->pos])) p->pos++;
    }
    if (p->pos < p->len && p->src[p->pos] == '.') {
        p->pos++;
        if (p->pos >= p->len || !nc_is_digit((unsigned char)p->src[p->pos])) {
            set_error(p, "invalid fraction", p->pos);
            return NULL;
        }
        while (p->pos < p->len && nc_is_digit((unsigned char)p->src[p->pos])) p->pos++;
    }
    if (p->pos < p->len && (p->src[p->pos] == 'e' || p->src[p->pos] == 'E')) {
        p->pos++;
        if (p->pos < p->len && (p->src[p->pos] == '+' || p->src[p->pos] == '-')) p->pos++;
        if (p->pos >= p->len || !nc_is_digit((unsigned char)p->src[p->pos])) {
            set_error(p, "invalid exponent", p->pos);
            return NULL;
        }
        while (p->pos < p->len && nc_is_digit((unsigned char)p->src[p->pos])) p->pos++;
    }
    char *tmp = nc_arena_strndup(p->arena, p->src + start, p->pos - start);
    NcJson *v = new_json(p, NC_JSON_NUMBER);
    v->number = strtod(tmp, NULL);
    return v;
}

static NcJson *parse_array(JsonParser *p)
{
    NcJson *v = new_json(p, NC_JSON_ARRAY);
    p->pos++;
    skip_ws(p);
    if (p->pos < p->len && p->src[p->pos] == ']') {
        p->pos++;
        return v;
    }
    int cap = 4;
    v->array.items = (NcJson **)nc_arena_alloc(p->arena, sizeof(NcJson *) * (size_t)cap);
    for (;;) {
        NcJson *item = parse_value(p);
        if (!item) return NULL;
        if (v->array.count == cap) {
            int newcap = cap * 2;
            NcJson **items = (NcJson **)nc_arena_alloc(p->arena, sizeof(NcJson *) * (size_t)newcap);
            memcpy(items, v->array.items, sizeof(NcJson *) * (size_t)cap);
            v->array.items = items;
            cap = newcap;
        }
        v->array.items[v->array.count++] = item;
        skip_ws(p);
        if (p->pos < p->len && p->src[p->pos] == ',') {
            p->pos++;
            skip_ws(p);
            continue;
        }
        if (p->pos < p->len && p->src[p->pos] == ']') {
            p->pos++;
            return v;
        }
        set_error(p, "expected ',' or ']'", p->pos);
        return NULL;
    }
}

static NcJson *parse_object(JsonParser *p)
{
    NcJson *v = new_json(p, NC_JSON_OBJECT);
    p->pos++;
    skip_ws(p);
    if (p->pos < p->len && p->src[p->pos] == '}') {
        p->pos++;
        return v;
    }
    NcJsonMember *tail = NULL;
    for (;;) {
        skip_ws(p);
        char *key = parse_string_raw(p);
        if (!key) return NULL;
        skip_ws(p);
        if (p->pos >= p->len || p->src[p->pos] != ':') {
            set_error(p, "expected ':'", p->pos);
            return NULL;
        }
        p->pos++;
        NcJson *value = parse_value(p);
        if (!value) return NULL;
        NcJsonMember *m = (NcJsonMember *)nc_arena_alloc(p->arena, sizeof(NcJsonMember));
        m->key = key;
        m->value = value;
        if (tail) tail->next = m;
        else v->members = m;
        tail = m;

        skip_ws(p);
        if (p->pos < p->len && p->src[p->pos] == ',') {
            p->pos++;
            continue;
        }
        if (p->pos < p->len && p->src[p->pos] == '}') {
            p->pos++;
            return v;
        }
        set_error(p, "expected ',' or '}'", p->pos);
        return NULL;
    }
}

static NcJson *parse_value(JsonParser *p)
{
    skip_ws(p);
    if (p->pos >= p->len) {
        set_error(p, "unexpected end of input", p->pos);
        return NULL;
    }
    char c = p->src[p->pos];
    if (c == '{') return parse_object(p);
    if (c == '[') return parse_array(p);
    if (c == '"') {
        char *s = parse_string_raw(p);
        if (!s) return NULL;
        NcJson *v = new_json(p, NC_JSON_STRING);
        v->string = s;
        return v;
    }
    if (c == '-' || nc_is_digit((unsigned char)c)) return parse_number(p);
    if (p->pos + 4 <= p->len && strncmp(p->src + p->pos, "true", 4) == 0) {
        p->pos += 4;
        NcJson *v = new_json(p, NC_JSON_BOOL);
        v->boolean = 1;
        return v;
    }
    if (p->pos + 5 <= p->len && strncmp(p->src + p->pos, "false", 5) == 0) {
        p->pos += 5;
        NcJson *v = new_json(p, NC_JSON_BOOL);
        v->boolean = 0;
        return v;
    }
    if (p->pos + 4 <= p->len && strncmp(p->src + p->pos, "null", 4) == 0) {
        p->pos += 4;
        return new_json(p, NC_JSON_NULL);
    }
    set_error(p, "invalid value", p->pos);
    return NULL;
}

NcJson *nc_json_parse(NcArena *a, const char *src, size_t len, char **err)
{
    JsonParser p;
    memset(&p, 0, sizeof(p));
    p.arena = a;
    p.src = src;
    p.len = len;

    if (len >= 3 && (unsigned char)src[0] == 0xEF &&
        (unsigned char)src[1] == 0xBB && (unsigned char)src[2] == 0xBF) {
        p.pos = 3;
    }

    NcJson *v = parse_value(&p);
    if (!v) {
        if (err) {
            size_t line = 1, col = 1;
            size_t i;
            for (i = 0; i < p.error_pos && i < len; i++) {
                if (src[i] == '\n') {
                    line++;
                    col = 1;
                } else {
                    col++;
                }
            }
            *err = nc_arena_printf(a, "%s at line %lu, column %lu",
                                   p.error ? p.error : "invalid JSON",
                                   (unsigned long)line, (unsigned long)col);
        }
        return NULL;
    }
    skip_ws(&p);
    if (p.pos != p.len) {
        if (err) {
            size_t line = 1, col = 1;
            size_t i;
            for (i = 0; i < p.pos && i < len; i++) {
                if (src[i] == '\n') {
                    line++;
                    col = 1;
                } else {
                    col++;
                }
            }
            *err = nc_arena_printf(a, "trailing data at line %lu, column %lu",
                                   (unsigned long)line, (unsigned long)col);
        }
        return NULL;
    }
    return v;
}

NcJson *nc_json_get(const NcJson *obj, const char *key)
{
    if (!obj || obj->type != NC_JSON_OBJECT) return NULL;
    NcJsonMember *m = obj->members;
    while (m) {
        if (strcmp(m->key, key) == 0) return m->value;
        m = m->next;
    }
    return NULL;
}

const char *nc_json_get_string(const NcJson *v, const char *def)
{
    if (!v || v->type != NC_JSON_STRING) return def;
    return v->string;
}

int nc_json_get_bool(const NcJson *v, int def)
{
    if (!v || v->type != NC_JSON_BOOL) return def;
    return v->boolean;
}

long nc_json_get_int(const NcJson *v, long def)
{
    if (!v || v->type != NC_JSON_NUMBER) return def;
    return (long)v->number;
}

int nc_json_array_len(const NcJson *v)
{
    if (!v || v->type != NC_JSON_ARRAY) return 0;
    return v->array.count;
}

NcJson *nc_json_array_at(const NcJson *v, int i)
{
    if (!v || v->type != NC_JSON_ARRAY) return NULL;
    if (i < 0 || i >= v->array.count) return NULL;
    return v->array.items[i];
}

int nc_json_is_null(const NcJson *v)
{
    return !v || v->type == NC_JSON_NULL;
}

void nc_json_write_string(NcBuf *b, const char *s)
{
    nc_buf_putc(b, '"');
    if (s) {
        const unsigned char *p = (const unsigned char *)s;
        while (*p) {
            unsigned char c = *p++;
            switch (c) {
            case '"': nc_buf_puts(b, "\\\""); break;
            case '\\': nc_buf_puts(b, "\\\\"); break;
            case '\b': nc_buf_puts(b, "\\b"); break;
            case '\f': nc_buf_puts(b, "\\f"); break;
            case '\n': nc_buf_puts(b, "\\n"); break;
            case '\r': nc_buf_puts(b, "\\r"); break;
            case '\t': nc_buf_puts(b, "\\t"); break;
            default:
                if (c < 0x20) nc_buf_printf(b, "\\u%04x", (unsigned)c);
                else nc_buf_putc(b, (char)c);
                break;
            }
        }
    }
    nc_buf_putc(b, '"');
}

void nc_json_indent(NcBuf *b, int depth)
{
    int i;
    for (i = 0; i < depth * 2; i++) nc_buf_putc(b, ' ');
}
