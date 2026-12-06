/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#include "util.h"
#include "platform.h"

#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdint.h>

struct NcArenaBlock {
    NcArenaBlock *next;
    size_t cap;
    size_t used;
    unsigned char data[1];
};

#define NC_ARENA_MIN 8192u

void *nc_xmalloc(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (!p) {
        fputs("nomencode: out of memory\n", stderr);
        exit(1);
    }
    return p;
}

void *nc_xcalloc(size_t n)
{
    void *p = calloc(1, n ? n : 1);
    if (!p) {
        fputs("nomencode: out of memory\n", stderr);
        exit(1);
    }
    return p;
}

void *nc_xrealloc(void *p, size_t n)
{
    void *q = realloc(p, n ? n : 1);
    if (!q) {
        fputs("nomencode: out of memory\n", stderr);
        exit(1);
    }
    return q;
}

char *nc_xstrdup(const char *s)
{
    size_t n = strlen(s);
    char *p = nc_xmalloc(n + 1);
    memcpy(p, s, n + 1);
    return p;
}

char *nc_xstrndup(const char *s, size_t n)
{
    char *p = nc_xmalloc(n + 1);
    memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

void nc_arena_init(NcArena *a)
{
    a->head = NULL;
}

void *nc_arena_alloc(NcArena *a, size_t size)
{
    size = (size + 15u) & ~(size_t)15u;
    if (size == 0) size = 16;

    if (!a->head || a->head->cap - a->head->used < size) {
        size_t cap = size > NC_ARENA_MIN ? size : NC_ARENA_MIN;
        NcArenaBlock *b = (NcArenaBlock *)nc_xmalloc(sizeof(NcArenaBlock) + cap);
        b->next = a->head;
        b->cap = cap;
        b->used = 0;
        a->head = b;
    }

    void *p = a->head->data + a->head->used;
    a->head->used += size;
    memset(p, 0, size);
    return p;
}

char *nc_arena_strdup(NcArena *a, const char *s)
{
    size_t n = strlen(s);
    char *p = (char *)nc_arena_alloc(a, n + 1);
    memcpy(p, s, n + 1);
    return p;
}

char *nc_arena_strndup(NcArena *a, const char *s, size_t n)
{
    char *p = (char *)nc_arena_alloc(a, n + 1);
    memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

char *nc_arena_printf(NcArena *a, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    va_list ap2;
    va_copy(ap2, ap);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n < 0) n = 0;
    char *p = (char *)nc_arena_alloc(a, (size_t)n + 1);
    vsnprintf(p, (size_t)n + 1, fmt, ap2);
    va_end(ap2);
    return p;
}

void nc_arena_free(NcArena *a)
{
    NcArenaBlock *b = a->head;
    while (b) {
        NcArenaBlock *next = b->next;
        free(b);
        b = next;
    }
    a->head = NULL;
}

void nc_buf_init(NcBuf *b)
{
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

void nc_buf_free(NcBuf *b)
{
    free(b->data);
    nc_buf_init(b);
}

void nc_buf_reserve(NcBuf *b, size_t extra)
{
    size_t need = b->len + extra + 1;
    if (need <= b->cap) return;
    size_t cap = b->cap ? b->cap : 256;
    while (cap < need) cap *= 2;
    b->data = (char *)nc_xrealloc(b->data, cap);
    b->cap = cap;
}

void nc_buf_putc(NcBuf *b, char c)
{
    nc_buf_reserve(b, 1);
    b->data[b->len++] = c;
    b->data[b->len] = '\0';
}

void nc_buf_putn(NcBuf *b, const char *s, size_t n)
{
    if (!n) return;
    nc_buf_reserve(b, n);
    memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
}

void nc_buf_puts(NcBuf *b, const char *s)
{
    nc_buf_putn(b, s, strlen(s));
}

void nc_buf_printf(NcBuf *b, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    va_list ap2;
    va_copy(ap2, ap);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n < 0) {
        va_end(ap2);
        return;
    }
    nc_buf_reserve(b, (size_t)n);
    vsnprintf(b->data + b->len, (size_t)n + 1, fmt, ap2);
    b->len += (size_t)n;
    va_end(ap2);
}

char *nc_buf_take(NcBuf *b)
{
    if (!b->data) return nc_xstrdup("");
    char *p = b->data;
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
    return p;
}

int nc_is_space(int c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v';
}

int nc_is_alpha(int c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

int nc_is_digit(int c)
{
    return c >= '0' && c <= '9';
}

int nc_is_alnum(int c)
{
    return nc_is_alpha(c) || nc_is_digit(c);
}

char nc_lower(int c)
{
    return (char)((c >= 'A' && c <= 'Z') ? c + 32 : c);
}

char *nc_trim(char *s)
{
    char *p = s;
    while (*p && nc_is_space((unsigned char)*p)) p++;
    if (p != s) memmove(s, p, strlen(p) + 1);
    size_t n = strlen(s);
    while (n > 0 && nc_is_space((unsigned char)s[n - 1])) s[--n] = '\0';
    return s;
}

int nc_streq(const char *a, const char *b)
{
    return strcmp(a, b) == 0;
}

int nc_strieq(const char *a, const char *b)
{
    while (*a && *b) {
        if (nc_lower((unsigned char)*a) != nc_lower((unsigned char)*b)) return 0;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

int nc_strncmp_ci(const char *a, const char *b, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        unsigned char ca = (unsigned char)a[i];
        unsigned char cb = (unsigned char)b[i];
        if (nc_lower(ca) != nc_lower(cb)) return (int)ca - (int)cb;
        if (!ca || !cb) return 0;
    }
    return 0;
}

int nc_startswith(const char *s, const char *prefix)
{
    size_t n = strlen(prefix);
    return strncmp(s, prefix, n) == 0;
}

int nc_startswith_ci(const char *s, const char *prefix)
{
    while (*prefix) {
        if (!*s || nc_lower((unsigned char)*s) != nc_lower((unsigned char)*prefix)) return 0;
        s++;
        prefix++;
    }
    return 1;
}

int nc_endswith(const char *s, const char *suffix)
{
    size_t ns = strlen(s);
    size_t nx = strlen(suffix);
    return ns >= nx && strcmp(s + ns - nx, suffix) == 0;
}

int nc_endswith_ci(const char *s, const char *suffix)
{
    size_t ns = strlen(s);
    size_t nx = strlen(suffix);
    return ns >= nx && nc_strieq(s + ns - nx, suffix);
}

int nc_path_is_abs(const char *path)
{
    if (!path || !path[0]) return 0;
    if (path[0] == '/' || path[0] == '\\') return 1;
    if (nc_is_alpha((unsigned char)path[0]) && path[1] == ':' &&
        (path[2] == '/' || path[2] == '\\')) return 1;
    return 0;
}

char *nc_path_norm(NcArena *a, const char *path)
{
    size_t n = strlen(path);
    char *copy = (char *)nc_arena_alloc(a, n + 1);
    size_t i;
    for (i = 0; i < n; i++) copy[i] = path[i] == '\\' ? '/' : path[i];
    copy[n] = '\0';

    NcBuf out;
    nc_buf_init(&out);

    size_t pos = 0;
    size_t root_len = 0;

    if (copy[0] == '/') {
        nc_buf_putc(&out, '/');
        pos = 1;
        root_len = 1;
    } else if (n >= 2 && nc_is_alpha((unsigned char)copy[0]) && copy[1] == ':') {
        nc_buf_putc(&out, copy[0]);
        nc_buf_putc(&out, ':');
        pos = 2;
        if (copy[2] == '/') {
            nc_buf_putc(&out, '/');
            pos = 3;
        }
        root_len = out.len;
    }

    while (pos < n) {
        while (pos < n && copy[pos] == '/') pos++;
        if (pos >= n) break;
        char *seg = copy + pos;
        while (pos < n && copy[pos] != '/') pos++;
        if (pos < n) {
            copy[pos] = '\0';
            pos++;
        }

        if (strcmp(seg, ".") == 0) continue;
        if (strcmp(seg, "..") == 0) {
            int can_pop = out.len > root_len;
            if (out.len >= 2 && out.data[out.len - 1] == '.' && out.data[out.len - 2] == '.') {
                can_pop = 0;
            }
            if (can_pop) {
                while (out.len > root_len && out.data[out.len - 1] != '/') out.len--;
                if (out.len > root_len) out.len--;
                out.data[out.len] = '\0';
            } else if (root_len == 0) {
                if (out.len) nc_buf_putc(&out, '/');
                nc_buf_puts(&out, "..");
            }
            continue;
        }

        if (out.len && out.data[out.len - 1] != '/') nc_buf_putc(&out, '/');
        nc_buf_puts(&out, seg);
    }

    if (out.len == 0) nc_buf_puts(&out, ".");
    char *result = nc_arena_strdup(a, out.data);
    nc_buf_free(&out);
    return result;
}

int nc_path_under(const char *path, const char *root)
{
    if (!path || !root) return 0;
    size_t n = strlen(root);
    if (n == 0) return 0;
#ifdef _WIN32
    if (nc_strncmp_ci(path, root, n) != 0) return 0;
#else
    if (strncmp(path, root, n) != 0) return 0;
#endif
    if (path[n] == '\0') return 1;
    if (root[n - 1] == '/') return 1;
    return path[n] == '/';
}

void nc_url_path_encode(NcBuf *b, const char *s)
{
    static const char *hex = "0123456789ABCDEF";
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        unsigned char c = *p;
        if (nc_is_alnum(c) || c == '-' || c == '_' || c == '.' || c == '~' || c == '/') {
            nc_buf_putc(b, (char)c);
        } else {
            nc_buf_putc(b, '%');
            nc_buf_putc(b, hex[c >> 4]);
            nc_buf_putc(b, hex[c & 15]);
        }
        p++;
    }
}

char *nc_join_path(NcArena *a, const char *dir, const char *name)
{
    if (!dir || !dir[0]) return nc_path_norm(a, name);
    if (nc_path_is_abs(name)) return nc_path_norm(a, name);
    size_t nd = strlen(dir);
    size_t nn = strlen(name);
    char *tmp = (char *)nc_arena_alloc(a, nd + nn + 2);
    memcpy(tmp, dir, nd);
    tmp[nd] = '/';
    memcpy(tmp + nd + 1, name, nn + 1);
    return nc_path_norm(a, tmp);
}

char *nc_dirname(NcArena *a, const char *path)
{
    char *norm = nc_path_norm(a, path);
    char *slash = strrchr(norm, '/');
    if (!slash) return nc_arena_strdup(a, ".");
    if (slash == norm) return nc_arena_strdup(a, "/");
    if (slash == norm + 2 && norm[1] == ':') {
        slash[1] = '\0';
        return norm;
    }
    *slash = '\0';
    return norm;
}

const char *nc_basename(const char *path)
{
    const char *s1 = strrchr(path, '/');
    const char *s2 = strrchr(path, '\\');
    const char *s = s1 > s2 ? s1 : s2;
    return s ? s + 1 : path;
}

const char *nc_extension(const char *path)
{
    const char *base = nc_basename(path);
    const char *dot = strrchr(base, '.');
    return dot ? dot : "";
}

char *nc_path_abs(NcArena *a, const char *path)
{
    return nc_plat_fullpath(a, path);
}

int nc_path_exists(const char *path)
{
    int is_dir = 0;
    return nc_plat_stat(path, &is_dir) == 0;
}

int nc_path_is_dir(const char *path)
{
    int is_dir = 0;
    if (nc_plat_stat(path, &is_dir) != 0) return 0;
    return is_dir;
}

int nc_path_is_file(const char *path)
{
    int is_dir = 0;
    if (nc_plat_stat(path, &is_dir) != 0) return 0;
    return !is_dir;
}

char *nc_read_file(NcArena *a, const char *path, size_t *len, char **err)
{
    (void)a;
    FILE *f = nc_plat_fopen(path, "rb");
    if (!f) {
        if (err) *err = nc_xstrdup("cannot open file");
        return NULL;
    }
    NcBuf b;
    nc_buf_init(&b);
    char chunk[8192];
    size_t got;
    while ((got = fread(chunk, 1, sizeof(chunk), f)) > 0) {
        nc_buf_putn(&b, chunk, got);
    }
    int failed = ferror(f);
    fclose(f);
    if (failed) {
        nc_buf_free(&b);
        if (err) *err = nc_xstrdup("cannot read file");
        return NULL;
    }
    char *data = nc_buf_take(&b);
    if (len) *len = strlen(data);
    return data;
}

int nc_write_file(const char *path, const char *data, size_t len, char **err)
{
    FILE *f = nc_plat_fopen(path, "wb");
    if (!f) {
        if (err) *err = nc_xstrdup("cannot open file for writing");
        return -1;
    }
    if (len && fwrite(data, 1, len, f) != len) {
        fclose(f);
        if (err) *err = nc_xstrdup("cannot write file");
        return -1;
    }
    if (fclose(f) != 0) {
        if (err) *err = nc_xstrdup("cannot write file");
        return -1;
    }
    return 0;
}

unsigned long nc_now_ms(void)
{
    return nc_plat_now_ms();
}

unsigned nc_hash32(const char *s)
{
    unsigned h = 2166136261u;
    while (*s) {
        h ^= (unsigned char)*s++;
        h *= 16777619u;
    }
    return h;
}

size_t nc_utf8_encode(unsigned cp, char out[4])
{
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | (cp >> 18));
    out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

size_t nc_utf8_chars(const char *s)
{
    size_t n = 0;
    while (*s) {
        if (((unsigned char)*s & 0xC0) != 0x80) n++;
        s++;
    }
    return n;
}

void nc_utf8_advance(const char *s, size_t n, int *line, int *col)
{
    size_t i;
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '\n') {
            (*line)++;
            *col = 1;
        } else if ((c & 0xC0) != 0x80) {
            (*col)++;
        }
    }
}

typedef struct NcEntity {
    const char *name;
    unsigned cp;
} NcEntity;

static const NcEntity nc_entities[] = {
    {"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''},
    {"nbsp", 0xA0}, {"copy", 0xA9}, {"reg", 0xAE}, {"trade", 0x2122},
    {"hellip", 0x2026}, {"mdash", 0x2014}, {"ndash", 0x2013},
    {"lsquo", 0x2018}, {"rsquo", 0x2019}, {"ldquo", 0x201C}, {"rdquo", 0x201D},
    {"laquo", 0xAB}, {"raquo", 0xBB}, {"times", 0xD7}, {"divide", 0xF7},
    {"deg", 0xB0}, {"middot", 0xB7}, {"bull", 0x2022},
    {"euro", 0x20AC}, {"pound", 0xA3}, {"yen", 0xA5}, {"sect", 0xA7}, {"para", 0xB6}
};

int nc_html_entity_decode(const char *s, size_t n, NcBuf *out)
{
    size_t i = 0;
    int changed = 0;
    while (i < n) {
        if (s[i] != '&') {
            nc_buf_putc(out, s[i++]);
            continue;
        }
        size_t semi = i + 1;
        while (semi < n && semi - i <= 32 && s[semi] != ';') semi++;
        if (semi >= n || s[semi] != ';') {
            nc_buf_putc(out, s[i++]);
            continue;
        }
        size_t len = semi - i - 1;
        if (len == 0) {
            nc_buf_putc(out, s[i++]);
            continue;
        }
        int handled = 0;
        if (s[i + 1] == '#') {
            unsigned long cp = 0;
            int ok = 0;
            if (i + 2 < semi && (s[i + 2] == 'x' || s[i + 2] == 'X')) {
                size_t k;
                ok = i + 3 < semi;
                for (k = i + 3; k < semi; k++) {
                    int c = (unsigned char)s[k];
                    int v;
                    if (c >= '0' && c <= '9') v = c - '0';
                    else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
                    else if (c >= 'A' && c <= 'F') v = c - 'A' + 10;
                    else { ok = 0; break; }
                    cp = cp * 16 + (unsigned long)v;
                    if (cp > 0x10FFFF) { ok = 0; break; }
                }
            } else {
                size_t k;
                ok = i + 2 < semi;
                for (k = i + 2; k < semi; k++) {
                    int c = (unsigned char)s[k];
                    if (!nc_is_digit(c)) { ok = 0; break; }
                    cp = cp * 10 + (unsigned long)(c - '0');
                    if (cp > 0x10FFFF) { ok = 0; break; }
                }
            }
            if (ok && cp > 0) {
                char enc[4];
                size_t el = nc_utf8_encode((unsigned)cp, enc);
                nc_buf_putn(out, enc, el);
                handled = 1;
            }
        } else {
            size_t k;
            for (k = 0; k < sizeof(nc_entities) / sizeof(nc_entities[0]); k++) {
                if (strlen(nc_entities[k].name) == len &&
                    strncmp(nc_entities[k].name, s + i + 1, len) == 0) {
                    char enc[4];
                    size_t el = nc_utf8_encode(nc_entities[k].cp, enc);
                    nc_buf_putn(out, enc, el);
                    handled = 1;
                    break;
                }
            }
        }
        if (handled) {
            i = semi + 1;
            changed = 1;
        } else {
            nc_buf_putc(out, s[i++]);
        }
    }
    return changed;
}
