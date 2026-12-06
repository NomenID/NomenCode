/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#include "convert.h"

#include <stdlib.h>
#include <string.h>

typedef struct MdRef {
    char *id;
    char *url;
} MdRef;

typedef struct MdCtx {
    NcArena *arena;
    MdRef *refs;
    int ref_count;
} MdCtx;

static void nomen_text_char(NcBuf *out, char c)
{
    if (c == '\\' || c == '{' || c == '}' || c == '|') nc_buf_putc(out, '\\');
    nc_buf_putc(out, c);
}

static void nomen_text(NcBuf *out, const char *s, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) nomen_text_char(out, s[i]);
}

static char *trim_copy(NcArena *a, const char *s, size_t n)
{
    char *p = nc_arena_strndup(a, s, n);
    nc_trim(p);
    return p;
}

static int md_is_space(int c)
{
    return c == ' ' || c == '\t';
}

static int is_hr_line(const char *line)
{
    const char *p = line;
    while (*p == ' ') p++;
    char c = *p;
    if (c != '-' && c != '*' && c != '_') return 0;
    int count = 0;
    while (*p) {
        if (*p == c) count++;
        else if (*p != ' ' && *p != '\t') return 0;
        p++;
    }
    return count >= 3;
}

static char *md_inline_conv(MdCtx *ctx, const char *s, size_t len, int depth);
static void md_sep(NcBuf *out);

static int is_table_separator_cell(const char *cell)
{
    const char *p = cell;    while (*p == ' ' || *p == '\t') p++;
    if (*p == ':') p++;
    int dashes = 0;
    while (*p == '-') {
        dashes++;
        p++;
    }
    if (*p == ':') p++;
    while (*p == ' ' || *p == '\t') p++;
    return dashes >= 3 && *p == '\0';
}

static int is_table_separator_line(const char *line)
{
    if (!strchr(line, '|')) return 0;

    char *copy = nc_xstrdup(line);
    char *p = copy;
    if (*p == '|') p++;
    int cells = 0;
    int valid = 1;
    char *start = p;
    while (1) {
        if (*p == '|' || *p == '\0') {
            char saved = *p;
            *p = '\0';
            if (*start || saved == '|') {
                if (!is_table_separator_cell(start)) {
                    valid = 0;
                    break;
                }
                cells++;
            }
            if (saved == '\0') break;
            start = p + 1;
        }
        p++;
    }
    free(copy);

    return valid && cells > 0;
}

static int md_table_start(char **lines, int count, int index)
{
    if (index + 1 >= count) return 0;
    if (!strchr(lines[index], '|') || !strchr(lines[index + 1], '|')) return 0;

    return is_table_separator_line(lines[index + 1]);
}

/** @return newly allocated array of trimmed cell strings */
static char **md_table_cells(NcArena *arena, const char *line, int *count_out)
{
    const char *start = line;
    while (*start == ' ' || *start == '\t') start++;
    if (*start == '|') start++;

    size_t len = strlen(start);
    while (len > 0 && (start[len - 1] == ' ' || start[len - 1] == '\t')) len--;
    if (len > 0 && start[len - 1] == '|') len--;

    int cap = 8;
    int count = 0;
    char **cells = (char **)nc_xmalloc(sizeof(char *) * (size_t)cap);
    NcBuf cell;
    nc_buf_init(&cell);

    size_t i;
    int in_code = 0;
    for (i = 0; i < len; i++) {
        char c = start[i];
        if (c == '`') {
            in_code = !in_code;
            nc_buf_putc(&cell, c);
            continue;
        }
        if (!in_code && c == '\\' && i + 1 < len && start[i + 1] == '|') {
            nc_buf_putc(&cell, '|');
            i++;
            continue;
        }
        if (!in_code && c == '|') {
            char *value = nc_arena_strndup(arena, cell.data ? cell.data : "", cell.len);
            nc_trim(value);
            if (count == cap) {
                cap *= 2;
                cells = (char **)nc_xrealloc(cells, sizeof(char *) * (size_t)cap);
            }
            cells[count++] = value;
            nc_buf_free(&cell);
            nc_buf_init(&cell);
            continue;
        }
        nc_buf_putc(&cell, c);
    }

    char *value = nc_arena_strndup(arena, cell.data ? cell.data : "", cell.len);
    nc_trim(value);
    if (count == cap) {
        cap++;
        cells = (char **)nc_xrealloc(cells, sizeof(char *) * (size_t)cap);
    }
    cells[count++] = value;
    nc_buf_free(&cell);

    *count_out = count;
    return cells;
}

static void convert_table(MdCtx *ctx, char **lines, int count, int start, int *end, NcBuf *out)
{
    md_sep(out);
    nc_buf_puts(out, "::table\n");

    int i = start;
    while (i < count) {
        const char *line = lines[i];
        if (!line[0] || !strchr(line, '|')) break;

        int cell_count = 0;
        char **cells = md_table_cells(ctx->arena, line, &cell_count);
        int separator = is_table_separator_line(line);

        nc_buf_putc(out, '|');
        int c;
        for (c = 0; c < cell_count; c++) {
            nc_buf_putc(out, ' ');
            if (!separator) {
                char *converted = md_inline_conv(ctx, cells[c], strlen(cells[c]), 0);
                nc_buf_puts(out, converted);
            } else {
                nc_buf_puts(out, cells[c]);
            }
            nc_buf_puts(out, " |");
        }
        nc_buf_putc(out, '\n');
        free(cells);
        i++;
    }

    nc_buf_puts(out, "::end\n");
    *end = i;
}

static int is_fence(const char *line, char *fence_char, int *fence_len)
{
    const char *p = line;
    int indent = 0;
    while (*p == ' ') {
        indent++;
        p++;
    }
    if (indent > 3) return 0;
    char c = *p;
    if (c != '`' && c != '~') return 0;
    int n = 0;
    while (*p == c) {
        n++;
        p++;
    }
    if (n < 3) return 0;
    *fence_char = c;
    *fence_len = n;
    return 1;
}

static int is_atx_heading(const char *line, int *level, const char **text)
{
    const char *p = line;
    int indent = 0;
    while (*p == ' ') {
        indent++;
        p++;
    }
    if (indent > 3) return 0;
    int n = 0;
    while (*p == '#') {
        n++;
        p++;
    }
    if (n < 1 || n > 6) return 0;
    if (*p != ' ' && *p != '\t') return 0;
    while (*p == ' ' || *p == '\t') p++;
    *level = n;
    *text = p;
    return 1;
}

static int is_setext(const char *line, int *level)
{
    const char *p = line;
    while (*p == ' ') p++;
    char c = *p;
    if (c != '=' && c != '-') return 0;
    int n = 0;
    while (*p == c) {
        n++;
        p++;
    }
    while (*p == ' ' || *p == '\t') p++;
    if (*p || n < 1) return 0;
    *level = c == '=' ? 1 : 2;
    return 1;
}

typedef struct MdList {
    int ordered;
    int level;
} MdList;

static int parse_list_item(const char *line, int *indent, int *ordered, const char **text)
{
    const char *p = line;
    int spaces = 0;
    while (*p == ' ' || *p == '\t') {
        spaces += (*p == '\t') ? 4 : 1;
        p++;
    }
    int ord = 0;
    if (*p == '-' || *p == '*' || *p == '+') {
        p++;
    } else if (nc_is_digit((unsigned char)*p)) {
        while (nc_is_digit((unsigned char)*p)) p++;
        if (*p != '.' && *p != ')') return 0;
        p++;
        ord = 1;
    } else {
        return 0;
    }
    if (*p != ' ' && *p != '\t') return 0;
    while (*p == ' ' || *p == '\t') p++;
    if (!*p) return 0;
    *indent = spaces;
    *ordered = ord;
    *text = p;
    return 1;
}

static char *md_inline_conv(MdCtx *ctx, const char *s, size_t len, int depth);

static char *md_plain_label(MdCtx *ctx, const char *s, size_t len)
{
    NcBuf out;
    nc_buf_init(&out);
    size_t i = 0;
    while (i < len) {
        if (s[i] == '!' && i + 1 < len && s[i + 1] == '[') {
            i++;
            continue;
        }
        if (s[i] == '[' || s[i] == ']' || s[i] == '*' || s[i] == '_' || s[i] == '`' || s[i] == '~') {
            i++;
            continue;
        }
        if (s[i] == '\\' && i + 1 < len) {
            nomen_text_char(&out, s[i + 1]);
            i += 2;
            continue;
        }
        nomen_text_char(&out, s[i]);
        i++;
    }
    char *result = nc_arena_strdup(ctx->arena, out.data ? out.data : "");
    nc_buf_free(&out);
    return result;
}

static MdRef *find_ref(MdCtx *ctx, const char *id, size_t len)
{
    char *key = trim_copy(ctx->arena, id, len);
    int i;
    for (i = 0; i < ctx->ref_count; i++) {
        if (nc_strieq(ctx->refs[i].id, key)) return &ctx->refs[i];
    }
    return NULL;
}

static size_t parse_destination(const char *s, size_t len, size_t i, NcBuf *dest)
{
    while (i < len && md_is_space((unsigned char)s[i])) i++;
    if (i < len && s[i] == '<') {
        i++;
        while (i < len && s[i] != '>') {
            nc_buf_putc(dest, s[i]);
            i++;
        }
        if (i < len) i++;
        return i;
    }
    int depth = 0;
    while (i < len) {
        char c = s[i];
        if (c == '\\' && i + 1 < len) {
            nc_buf_putc(dest, s[i + 1]);
            i += 2;
            continue;
        }
        if (c == '(') {
            depth++;
            nc_buf_putc(dest, c);
            i++;
            continue;
        }
        if (c == ')') {
            if (depth == 0) return i;
            depth--;
            nc_buf_putc(dest, c);
            i++;
            continue;
        }
        if (depth == 0 && (c == ' ' || c == '\t')) break;
        nc_buf_putc(dest, c);
        i++;
    }
    return i;
}

static size_t find_bracket_close(const char *s, size_t len, size_t start)
{
    int depth = 1;
    size_t i;
    for (i = start; i < len; i++) {
        if (s[i] == '\\' && i + 1 < len) {
            i++;
            continue;
        }
        if (s[i] == '[') depth++;
        else if (s[i] == ']') {
            depth--;
            if (depth == 0) return i;
        }
    }
    return (size_t)-1;
}

static int url_is_external(const char *url)
{
    return nc_startswith_ci(url, "http://") || nc_startswith_ci(url, "https://") ||
           nc_startswith_ci(url, "mailto:");
}

static void emit_link(NcBuf *out, MdCtx *ctx, const char *label, size_t label_len,
                      const char *url, int image, int depth)
{
    if (image) {
        char *alt = md_plain_label(ctx, label, label_len);
        nc_buf_puts(out, "{img:");
        nc_buf_puts(out, url);
        nc_buf_putc(out, '|');
        nc_buf_puts(out, alt);
        nc_buf_putc(out, '}');
        return;
    }
    char *label_md = md_inline_conv(ctx, label, label_len, depth + 1);
    nc_buf_puts(out, url_is_external(url) ? "{url:" : "{link:");
    nc_buf_puts(out, url);
    nc_buf_putc(out, '|');
    nc_buf_puts(out, label_md);
    nc_buf_putc(out, '}');
}

static size_t find_em_close(const char *s, size_t len, size_t start, char delim, int double_delim)
{
    size_t i = start;
    while (i < len) {
        if (s[i] == '\\' && i + 1 < len) {
            i += 2;
            continue;
        }
        if (double_delim) {
            if (i + 1 < len && s[i] == delim && s[i + 1] == delim) return i;
        } else if (s[i] == delim) {
            return i;
        }
        i++;
    }
    return (size_t)-1;
}

static char *md_inline_conv(MdCtx *ctx, const char *s, size_t len, int depth)
{
    NcBuf out;
    nc_buf_init(&out);
    if (depth > 12) {
        nomen_text(&out, s, len);
        return nc_arena_strdup(ctx->arena, nc_buf_take(&out));
    }

    size_t i = 0;
    while (i < len) {
        char c = s[i];

        if (c == '\\' && i + 1 < len) {
            nomen_text_char(&out, s[i + 1]);
            i += 2;
            continue;
        }

        if (c == '`') {
            size_t run = 0;
            while (i + run < len && s[i + run] == '`') run++;
            size_t j = i + run;
            size_t close = (size_t)-1;
            while (j < len) {
                if (s[j] == '`') {
                    size_t k = 0;
                    while (j + k < len && s[j + k] == '`') k++;
                    if (k == run) {
                        close = j;
                        break;
                    }
                    j += k;
                } else {
                    j++;
                }
            }
            if (close != (size_t)-1) {
                size_t cs = i + run;
                size_t ce = close;
                if (ce > cs && s[cs] == ' ' && s[ce - 1] == ' ') {
                    cs++;
                    ce--;
                }
                nc_buf_puts(&out, "{code}");
                nc_buf_putn(&out, s + cs, ce - cs);
                nc_buf_puts(&out, "{/code}");
                i = close + run;
                continue;
            }
        }

        if (c == '!' && i + 1 < len && s[i + 1] == '[') {
            size_t close = find_bracket_close(s, len, i + 2);
            if (close != (size_t)-1 && close + 1 < len) {
                if (s[close + 1] == '(') {
                    NcBuf dest;
                    nc_buf_init(&dest);
                    size_t after = parse_destination(s, len, close + 2, &dest);
                    if (after < len && s[after] == ')') {
                        char *url = nc_arena_strdup(ctx->arena, dest.data ? dest.data : "");
                        nc_buf_free(&dest);
                        emit_link(&out, ctx, s + i + 2, close - (i + 2), url, 1, depth);
                        i = after + 1;
                        continue;
                    }
                    nc_buf_free(&dest);
                } else if (s[close + 1] == '[') {
                    const char *id = (const char *)"";
                    size_t id_len = 0;
                    if (close + 2 < len && s[close + 2] == ']') {
                        id = s + i + 2;
                        id_len = close - (i + 2);
                    } else {
                        size_t e = close + 2;
                        while (e < len && s[e] != ']') e++;
                        if (e < len) {
                            id = s + close + 2;
                            id_len = e - (close + 2);
                        }
                    }
                    MdRef *ref = find_ref(ctx, id, id_len);
                    if (ref) {
                        emit_link(&out, ctx, s + i + 2, close - (i + 2), ref->url, 1, depth);
                        size_t e = close + 2;
                        while (e < len && s[e] != ']') e++;
                        i = e < len ? e + 1 : close + 2;
                        continue;
                    }
                }
            }
        }

        if (c == '[') {
            size_t close = find_bracket_close(s, len, i + 1);
            if (close != (size_t)-1) {
                if (close + 1 < len && s[close + 1] == '(') {
                    NcBuf dest;
                    nc_buf_init(&dest);
                    size_t after = parse_destination(s, len, close + 2, &dest);
                    if (after < len && s[after] == ')') {
                        char *url = nc_arena_strdup(ctx->arena, dest.data ? dest.data : "");
                        nc_buf_free(&dest);
                        emit_link(&out, ctx, s + i + 1, close - (i + 1), url, 0, depth);
                        i = after + 1;
                        continue;
                    }
                    nc_buf_free(&dest);
                } else if (close + 1 < len && s[close + 1] == '[') {
                    size_t e = close + 2;
                    while (e < len && s[e] != ']') e++;
                    if (e < len) {
                        const char *id = s + close + 2;
                        size_t id_len = e - (close + 2);
                        if (id_len == 0) {
                            id = s + i + 1;
                            id_len = close - (i + 1);
                        }
                        MdRef *ref = find_ref(ctx, id, id_len);
                        if (ref) {
                            emit_link(&out, ctx, s + i + 1, close - (i + 1), ref->url, 0, depth);
                            i = e + 1;
                            continue;
                        }
                    }
                } else {
                    MdRef *ref = find_ref(ctx, s + i + 1, close - (i + 1));
                    if (ref) {
                        emit_link(&out, ctx, s + i + 1, close - (i + 1), ref->url, 0, depth);
                        i = close + 1;
                        continue;
                    }
                }
            }
        }

        if (c == '<') {
            const char *close = memchr(s + i + 1, '>', len - i - 1);
            if (close) {
                size_t inner_len = (size_t)(close - (s + i + 1));
                const char *inner = s + i + 1;
                if (nc_startswith_ci(inner, "http://") || nc_startswith_ci(inner, "https://") ||
                    nc_startswith_ci(inner, "mailto:")) {
                    char *url = trim_copy(ctx->arena, inner, inner_len);
                    nc_buf_puts(&out, "{url:");
                    nc_buf_puts(&out, url);
                    nc_buf_putc(&out, '|');
                    nc_buf_puts(&out, url);
                    nc_buf_putc(&out, '}');
                    i = (size_t)(close - s) + 1;
                    continue;
                }
            }
        }

        if (c == '*' && i + 1 < len && s[i + 1] == '*') {
            size_t close = find_em_close(s, len, i + 2, '*', 1);
            if (close != (size_t)-1 && close > i + 2) {
                char *inner = md_inline_conv(ctx, s + i + 2, close - (i + 2), depth + 1);
                nc_buf_puts(&out, "{b}");
                nc_buf_puts(&out, inner);
                nc_buf_puts(&out, "{/b}");
                i = close + 2;
                continue;
            }
        }
        if (c == '_' && i + 1 < len && s[i + 1] == '_') {
            size_t close = find_em_close(s, len, i + 2, '_', 1);
            if (close != (size_t)-1 && close > i + 2) {
                char *inner = md_inline_conv(ctx, s + i + 2, close - (i + 2), depth + 1);
                nc_buf_puts(&out, "{b}");
                nc_buf_puts(&out, inner);
                nc_buf_puts(&out, "{/b}");
                i = close + 2;
                continue;
            }
        }
        if (c == '~' && i + 1 < len && s[i + 1] == '~') {
            size_t close = find_em_close(s, len, i + 2, '~', 1);
            if (close != (size_t)-1 && close > i + 2) {
                char *inner = md_inline_conv(ctx, s + i + 2, close - (i + 2), depth + 1);
                nc_buf_puts(&out, "{s}");
                nc_buf_puts(&out, inner);
                nc_buf_puts(&out, "{/s}");
                i = close + 2;
                continue;
            }
        }
        if (c == '*') {
            size_t close = find_em_close(s, len, i + 1, '*', 0);
            if (close != (size_t)-1 && close > i + 1) {
                char *inner = md_inline_conv(ctx, s + i + 1, close - (i + 1), depth + 1);
                nc_buf_puts(&out, "{i}");
                nc_buf_puts(&out, inner);
                nc_buf_puts(&out, "{/i}");
                i = close + 1;
                continue;
            }
        }
        if (c == '_') {
            int prev_ok = (i == 0) || !nc_is_alnum((unsigned char)s[i - 1]);
            size_t close = find_em_close(s, len, i + 1, '_', 0);
            if (prev_ok && close != (size_t)-1 && close > i + 1 &&
                (close + 1 >= len || !nc_is_alnum((unsigned char)s[close + 1]))) {
                char *inner = md_inline_conv(ctx, s + i + 1, close - (i + 1), depth + 1);
                nc_buf_puts(&out, "{i}");
                nc_buf_puts(&out, inner);
                nc_buf_puts(&out, "{/i}");
                i = close + 1;
                continue;
            }
        }

        if (c == '&') {
            size_t semi = i + 1;
            while (semi < len && semi - i <= 32 && s[semi] != ';') semi++;
            if (semi < len && s[semi] == ';') {
                NcBuf tmp;
                nc_buf_init(&tmp);
                int changed = nc_html_entity_decode(s + i, semi - i + 1, &tmp);
                if (changed) {
                    nomen_text(&out, tmp.data ? tmp.data : "", tmp.len);
                    nc_buf_free(&tmp);
                    i = semi + 1;
                    continue;
                }
                nc_buf_free(&tmp);
            }
        }

        nomen_text_char(&out, c);
        i++;
    }
    return nc_arena_strdup(ctx->arena, nc_buf_take(&out));
}

static void md_sep(NcBuf *out)
{
    while (out->len && (out->data[out->len - 1] == '\n' || out->data[out->len - 1] == ' ')) out->len--;
    if (out->data) out->data[out->len] = '\0';
    if (out->len) nc_buf_puts(out, "\n\n");
}

static void add_heading(NcBuf *out, int level, const char *text, size_t len, MdCtx *ctx)
{
    int colons = level;
    if (colons < 2) colons = 2;
    if (colons > 6) colons = 6;
    md_sep(out);
    int i;
    for (i = 0; i < colons; i++) nc_buf_putc(out, ':');
    nc_buf_putc(out, ' ');
    char *inline_md = md_inline_conv(ctx, text, len, 0);
    nc_buf_puts(out, inline_md);
    nc_buf_putc(out, '\n');
}

static void convert_md(MdCtx *ctx, char **lines, int count, int depth, NcBuf *out);

static void convert_quote(MdCtx *ctx, char **lines, int count, int start, int *end, int depth, NcBuf *out)
{
    NcBuf inner;
    nc_buf_init(&inner);
    char **qlines = (char **)nc_xmalloc(sizeof(char *) * (size_t)(count - start));
    int n = 0;
    int i = start;
    while (i < count) {
        const char *line = lines[i];
        const char *p = line;
        while (*p == ' ') p++;
        if (*p != '>') break;
        p++;
        if (*p == ' ') p++;
        qlines[n++] = (char *)p;
        i++;
    }
    convert_md(ctx, qlines, n, depth + 1, &inner);
    free(qlines);
    md_sep(out);
    const char *p = inner.data ? inner.data : "";
    int at_start = 1;
    while (*p) {
        if (at_start) {
            nc_buf_puts(out, "::> ");
            at_start = 0;
        }
        char c = *p++;
        if (c == '\n') {
            nc_buf_putc(out, '\n');
            at_start = 1;
        } else {
            nc_buf_putc(out, c);
        }
    }
    if (inner.len == 0) nc_buf_puts(out, "::>");
    nc_buf_putc(out, '\n');
    nc_buf_free(&inner);
    *end = i;
}

static void convert_list(MdCtx *ctx, char **lines, int count, int start, int *end, NcBuf *out)
{
    md_sep(out);
    int i = start;
    while (i < count) {
        const char *line = lines[i];
        if (!line[0]) break;
        int indent, ordered;
        const char *text;
        if (parse_list_item(line, &indent, &ordered, &text)) {
            int level = indent / 2 + 1;
            if (level > 6) level = 6;
            int k;
            nc_buf_puts(out, "::");
            for (k = 0; k < level; k++) nc_buf_putc(out, ordered ? '#' : '*');
            nc_buf_putc(out, ' ');
            char *inline_md = md_inline_conv(ctx, text, strlen(text), 0);
            nc_buf_puts(out, inline_md);
            nc_buf_putc(out, '\n');
            i++;
            continue;
        }
        const char *p = line;
        int spaces = 0;
        while (*p == ' ') {
            spaces++;
            p++;
        }
        if (spaces >= 2 && *p) {
            nc_buf_puts(out, "  ");
            char *inline_md = md_inline_conv(ctx, p, strlen(p), 0);
            nc_buf_puts(out, inline_md);
            nc_buf_putc(out, '\n');
            i++;
            continue;
        }
        break;
    }
    *end = i;
}

static void convert_md(MdCtx *ctx, char **lines, int count, int depth, NcBuf *out)
{
    int i = 0;
    while (i < count) {
        const char *line = lines[i];
        if (!line[0]) {
            i++;
            continue;
        }

        char fence_char = 0;
        int fence_len = 0;
        if (is_fence(line, &fence_char, &fence_len)) {
            int start = i;
            i++;
            NcBuf code;
            nc_buf_init(&code);
            int closed = 0;
            while (i < count) {
                char fc = 0;
                int fl = 0;
                if (is_fence(lines[i], &fc, &fl) && fc == fence_char && fl >= fence_len) {
                    closed = 1;
                    i++;
                    break;
                }
                if (code.len) nc_buf_putc(&code, '\n');
                nc_buf_puts(&code, lines[i]);
                i++;
            }
            (void)closed;
            md_sep(out);
            nc_buf_puts(out, "::code");
            const char *info = lines[start];
            while (*info == ' ') info++;
            while (*info == fence_char) info++;
            while (*info == ' ' || *info == '\t') info++;
            if (*info) {
                nc_buf_putc(out, ' ');
                while (*info && *info != ' ' && *info != '\t') {
                    nc_buf_putc(out, *info);
                    info++;
                }
            }
            nc_buf_putc(out, '\n');
            nc_buf_puts(out, code.data ? code.data : "");
            nc_buf_putc(out, '\n');
            nc_buf_puts(out, "::end\n");
            nc_buf_free(&code);
            continue;
        }

        int level = 0;
        const char *htext = NULL;
        if (is_atx_heading(line, &level, &htext)) {
            size_t n = strlen(htext);
            while (n > 0 && (htext[n - 1] == ' ' || htext[n - 1] == '\t' || htext[n - 1] == '#')) n--;
            add_heading(out, level, htext, n, ctx);
            i++;
            continue;
        }

        if (md_table_start(lines, count, i)) {
            int end = i;
            convert_table(ctx, lines, count, i, &end, out);
            i = end;
            continue;
        }

        if (is_hr_line(line)) {
            md_sep(out);
            nc_buf_puts(out, "::---\n");
            i++;
            continue;
        }

        const char *p = line;
        while (*p == ' ') p++;
        if (*p == '>') {
            int end = i;
            convert_quote(ctx, lines, count, i, &end, depth, out);
            i = end;
            continue;
        }

        int indent, ordered;
        const char *ltext;
        if (parse_list_item(line, &indent, &ordered, &ltext)) {
            int end = i;
            convert_list(ctx, lines, count, i, &end, out);
            i = end;
            continue;
        }

        if (line[0] == ' ' && line[1] == ' ' && line[2] == ' ' && line[3] == ' ') {
            md_sep(out);
            nc_buf_puts(out, "::code\n");
            while (i < count) {
                if (!lines[i][0]) {
                    i++;
                    continue;
                }
                if (strncmp(lines[i], "    ", 4) != 0) break;
                nc_buf_puts(out, lines[i] + 4);
                nc_buf_putc(out, '\n');
                i++;
            }
            nc_buf_puts(out, "::end\n");
            continue;
        }

        if (i + 1 < count && lines[i + 1][0]) {
            int setext = 0;
            if (is_setext(lines[i + 1], &setext)) {
                add_heading(out, setext, line, strlen(line), ctx);
                i += 2;
                continue;
            }
        }

        int start = i;
        while (i < count && lines[i][0]) {
            if (i > start) {
                char fc = 0;
                int fl = 0;
                int lv = 0;
                const char *ht = NULL;
                if (is_fence(lines[i], &fc, &fl) || is_atx_heading(lines[i], &lv, &ht) ||
                    is_hr_line(lines[i])) break;
                const char *q = lines[i];
                while (*q == ' ') q++;
                if (*q == '>') break;
                int ind, ord;
                const char *lt;
                if (parse_list_item(lines[i], &ind, &ord, &lt)) break;
            }
            i++;
        }
        md_sep(out);
        size_t k;
        for (k = (size_t)start; k < (size_t)i; k++) {
            size_t len = strlen(lines[k]);
            int hard_break = 0;
            if (len >= 2 && lines[k][len - 1] == ' ' && lines[k][len - 2] == ' ') {
                hard_break = 1;
                len -= 2;
            }
            char *inline_md = md_inline_conv(ctx, lines[k], len, 0);
            nc_buf_puts(out, inline_md);
            if (hard_break) {
                if (k + 1 < (size_t)i) nc_buf_puts(out, "{br}");
            }
            if (k + 1 < (size_t)i) nc_buf_putc(out, '\n');
        }
        nc_buf_putc(out, '\n');
    }
}

char *nc_from_markdown(NcArena *a, const char *src, size_t len)
{
    while (len >= 3 && (unsigned char)src[0] == 0xEF &&
           (unsigned char)src[1] == 0xBB && (unsigned char)src[2] == 0xBF) {
        src += 3;
        len -= 3;
    }

    char *norm = (char *)nc_arena_alloc(a, len + 1);
    size_t k = 0;
    size_t i;
    for (i = 0; i < len; i++) {
        char c = src[i];
        if (c == '\r') {
            if (i + 1 < len && src[i + 1] == '\n') i++;
            norm[k++] = '\n';
        } else if (c != '\0') {
            norm[k++] = c;
        }
    }
    norm[k] = '\0';

    int line_count = 1;
    for (i = 0; i < k; i++) if (norm[i] == '\n') line_count++;
    char **lines = (char **)nc_xmalloc(sizeof(char *) * (size_t)line_count);
    int li = 0;
    lines[li++] = norm;
    for (i = 0; i < k; i++) {
        if (norm[i] == '\n') {
            norm[i] = '\0';
            lines[li++] = norm + i + 1;
        }
    }

    MdCtx ctx;
    ctx.arena = a;
    ctx.refs = NULL;
    ctx.ref_count = 0;

    int *skip = (int *)nc_xcalloc((size_t)li * sizeof(int));
    int cap = 16;
    ctx.refs = (MdRef *)nc_xmalloc(sizeof(MdRef) * (size_t)cap);
    int n;
    for (n = 0; n < li; n++) {
        const char *p = lines[n];
        while (*p == ' ' && (p - lines[n]) < 4) p++;
        if (*p != '[') continue;
        const char *close = strchr(p, ']');
        if (!close || close[1] != ':') continue;
        const char *url = close + 2;
        while (*url == ' ' || *url == '\t') url++;
        if (!*url) continue;
        char *id = nc_arena_strndup(a, p + 1, (size_t)(close - (p + 1)));
        nc_trim(id);
        if (!id[0]) continue;
        if (ctx.ref_count == cap) {
            cap *= 2;
            ctx.refs = (MdRef *)nc_xrealloc(ctx.refs, sizeof(MdRef) * (size_t)cap);
        }
        ctx.refs[ctx.ref_count].id = id;
        ctx.refs[ctx.ref_count].url = trim_copy(a, url, strlen(url));
        ctx.ref_count++;
        skip[n] = 1;
    }

    char **kept = (char **)nc_xmalloc(sizeof(char *) * (size_t)line_count);
    int kept_count = 0;
    for (n = 0; n < li; n++) {
        if (!skip[n]) kept[kept_count++] = lines[n];
    }

    NcBuf out;
    nc_buf_init(&out);
    convert_md(&ctx, kept, kept_count, 0, &out);
    while (out.len && (out.data[out.len - 1] == '\n' || out.data[out.len - 1] == ' ')) out.len--;
    if (out.data) out.data[out.len] = '\0';
    nc_buf_putc(&out, '\n');

    char *result = nc_arena_strdup(a, out.data ? out.data : "");
    nc_buf_free(&out);
    free(kept);
    free(skip);
    free(ctx.refs);
    free(lines);
    return result;
}
