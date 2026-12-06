/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#ifndef NC_UTIL_H
#define NC_UTIL_H

#include <stddef.h>
#include <stdarg.h>
#include <stdio.h>

typedef struct NcArenaBlock NcArenaBlock;

typedef struct NcArena {
    NcArenaBlock *head;
} NcArena;

void nc_arena_init(NcArena *a);
void *nc_arena_alloc(NcArena *a, size_t size);
char *nc_arena_strdup(NcArena *a, const char *s);
char *nc_arena_strndup(NcArena *a, const char *s, size_t n);
char *nc_arena_printf(NcArena *a, const char *fmt, ...);
void nc_arena_free(NcArena *a);

typedef struct NcBuf {
    char *data;
    size_t len;
    size_t cap;
} NcBuf;

void nc_buf_init(NcBuf *b);
void nc_buf_free(NcBuf *b);
void nc_buf_reserve(NcBuf *b, size_t extra);
void nc_buf_putc(NcBuf *b, char c);
void nc_buf_putn(NcBuf *b, const char *s, size_t n);
void nc_buf_puts(NcBuf *b, const char *s);
void nc_buf_printf(NcBuf *b, const char *fmt, ...);
char *nc_buf_take(NcBuf *b);

void *nc_xmalloc(size_t n);
void *nc_xcalloc(size_t n);
void *nc_xrealloc(void *p, size_t n);
char *nc_xstrdup(const char *s);
char *nc_xstrndup(const char *s, size_t n);

char *nc_trim(char *s);
int nc_streq(const char *a, const char *b);
int nc_strieq(const char *a, const char *b);
int nc_strncmp_ci(const char *a, const char *b, size_t n);
int nc_startswith(const char *s, const char *prefix);
int nc_startswith_ci(const char *s, const char *prefix);
int nc_endswith(const char *s, const char *suffix);
int nc_endswith_ci(const char *s, const char *suffix);

void nc_url_path_encode(NcBuf *b, const char *s);
char *nc_join_path(NcArena *a, const char *dir, const char *name);
char *nc_dirname(NcArena *a, const char *path);
const char *nc_basename(const char *path);
const char *nc_extension(const char *path);
int nc_path_is_abs(const char *path);
char *nc_path_norm(NcArena *a, const char *path);
int nc_path_under(const char *path, const char *root);
char *nc_path_abs(NcArena *a, const char *path);
int nc_path_exists(const char *path);
int nc_path_is_dir(const char *path);
int nc_path_is_file(const char *path);

char *nc_read_file(NcArena *a, const char *path, size_t *len, char **err);
int nc_write_file(const char *path, const char *data, size_t len, char **err);

unsigned long nc_now_ms(void);
unsigned nc_hash32(const char *s);

size_t nc_utf8_encode(unsigned cp, char out[4]);
size_t nc_utf8_chars(const char *s);
void nc_utf8_advance(const char *s, size_t n, int *line, int *col);
int nc_html_entity_decode(const char *s, size_t n, NcBuf *out);

int nc_is_space(int c);
int nc_is_alpha(int c);
int nc_is_digit(int c);
int nc_is_alnum(int c);
char nc_lower(int c);

#endif
