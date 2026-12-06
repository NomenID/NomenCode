/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#include "parser.h"
#include "html.h"
#include "platform.h"

#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

static const char *find_bytes(const char *hay, size_t n, const char *needle, size_t m)
{
    if (m == 0 || m > n) return NULL;
    size_t i;
    for (i = 0; i + m <= n; i++) {
        if (hay[i] == needle[0] && memcmp(hay + i, needle, m) == 0) return hay + i;
    }
    return NULL;
}

static const char *find_ci(const char *hay, size_t n, const char *needle, size_t m)
{
    if (m == 0 || m > n) return NULL;
    size_t i;
    for (i = 0; i + m <= n; i++) {
        size_t j;
        for (j = 0; j < m; j++) {
            if (nc_lower((unsigned char)hay[i + j]) != nc_lower((unsigned char)needle[j])) break;
        }
        if (j == m) return hay + i;
    }
    return NULL;
}

static int is_alpha_lower(int c)
{
    return c >= 'a' && c <= 'z';
}

NcParser *nc_parser_new(NcArena *a, NcConfig *cfg, const char *path)
{
    NcParser *p = (NcParser *)nc_arena_alloc(a, sizeof(NcParser));
    p->arena = a;
    p->cfg = cfg;
    p->path = path;
    return p;
}

static void diag_vadd(NcParser *p, NcSeverity sev, int line, int col, const char *fmt, va_list ap)
{
    if (!p) return;
    if (sev == NC_SEVERITY_WARNING && p->strict) sev = NC_SEVERITY_ERROR;
    va_list ap2;
    va_copy(ap2, ap);
    int n = vsnprintf(NULL, 0, fmt, ap);
    char *msg = (char *)nc_arena_alloc(p->arena, (size_t)(n > 0 ? n : 0) + 1);
    if (n > 0) vsnprintf(msg, (size_t)n + 1, fmt, ap2);
    va_end(ap2);

    NcDiag *d = (NcDiag *)nc_arena_alloc(p->arena, sizeof(NcDiag));
    d->severity = sev;
    d->line = line;
    d->col = col > 0 ? col : 1;
    d->message = msg;
    if (p->diags.tail) p->diags.tail->next = d;
    else p->diags.head = d;
    p->diags.tail = d;
    if (sev == NC_SEVERITY_ERROR) p->diags.errors++;
    else p->diags.warnings++;
}

void nc_diag_add(NcParser *p, NcSeverity sev, int line, int col, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    diag_vadd(p, sev, line, col, fmt, ap);
    va_end(ap);
}

void nc_diag_error(NcParser *p, int line, int col, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    diag_vadd(p, NC_SEVERITY_ERROR, line, col, fmt, ap);
    va_end(ap);
}

void nc_diag_warning(NcParser *p, int line, int col, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    diag_vadd(p, NC_SEVERITY_WARNING, line, col, fmt, ap);
    va_end(ap);
}

void nc_diag_append(NcParser *dst, NcParser *src)
{
    NcDiag *d = src->diags.head;
    while (d) {
        nc_diag_add(dst, d->severity, d->line, d->col, "%s", d->message);
        d = d->next;
    }
}

NcInline *nc_inline_new(NcParser *p, NcInlineType type, int line, int col)
{
    NcInline *n = (NcInline *)nc_arena_alloc(p->arena, sizeof(NcInline));
    n->type = type;
    n->line = line;
    n->col = col;
    return n;
}

NcBlock *nc_block_new(NcParser *p, NcBlockType type, int line)
{
    NcBlock *b = (NcBlock *)nc_arena_alloc(p->arena, sizeof(NcBlock));
    b->type = type;
    b->line = line;
    return b;
}

void nc_args_add(NcParser *p, NcArgList *list, char *key, char *value)
{
    NcArg *a = (NcArg *)nc_arena_alloc(p->arena, sizeof(NcArg));
    a->key = key;
    a->value = value;
    if (list->tail) list->tail->next = a;
    else list->head = a;
    list->tail = a;
    list->count++;
}

typedef struct {
    NcParser *p;
    NcInline *head;
    NcInline *tail;
    NcBuf text;
    int text_line;
    int text_col;
} InlineState;

static void flush_text(InlineState *st)
{
    if (st->text.len == 0) return;
    NcInline *n = nc_inline_new(st->p, NC_INLINE_TEXT, st->text_line, st->text_col);
    n->text = nc_arena_strdup(st->p->arena, st->text.data);
    if (st->tail) st->tail->next = n;
    else st->head = n;
    st->tail = n;
    st->text.len = 0;
    if (st->text.data) st->text.data[0] = '\0';
}

static void push_inline(InlineState *st, NcInline *n)
{
    if (!n) return;
    flush_text(st);
    if (st->tail) st->tail->next = n;
    else st->head = n;
    st->tail = n;
}

static void add_text_bytes(InlineState *st, const char *s, size_t n, int line, int col)
{
    if (!n) return;
    if (st->text.len == 0) {
        st->text_line = line;
        st->text_col = col;
    }
    nc_buf_putn(&st->text, s, n);
}

static int is_escape_char(char c)
{
    return c == '\\' || c == '`' || c == '*' || c == '_' || c == '{' || c == '}' ||
           c == '[' || c == ']' || c == '(' || c == ')' || c == '#' || c == '+' ||
           c == '-' || c == '.' || c == '!' || c == '~' || c == '|';
}

static int valid_tag_name(const char *s, size_t n)
{
    if (n == 0 || n > 32 || !is_alpha_lower((unsigned char)s[0])) return 0;
    size_t i;
    for (i = 1; i < n; i++) {
        char c = s[i];
        if (!(is_alpha_lower((unsigned char)c) || nc_is_digit((unsigned char)c) || c == '-')) return 0;
    }
    return 1;
}

static int find_matching_brace(const char *s, size_t len, size_t start)
{
    int depth = 1;
    size_t i;
    for (i = start + 1; i < len; i++) {
        if (s[i] == '{') depth++;
        else if (s[i] == '}') {
            depth--;
            if (depth == 0) return (int)i;
        }
    }
    return -1;
}

static int find_closing_tag(const char *s, size_t len, size_t start, const char *name, size_t open_len)
{
    char close_buf[64];
    size_t nlen = strlen(name);
    if (nlen + 3 >= sizeof(close_buf)) return -1;
    close_buf[0] = '{';
    close_buf[1] = '/';
    memcpy(close_buf + 2, name, nlen);
    close_buf[2 + nlen] = '}';
    close_buf[3 + nlen] = '\0';

    char open_buf[64];
    open_buf[0] = '{';
    memcpy(open_buf + 1, name, nlen);
    open_buf[1 + nlen] = '}';
    open_buf[2 + nlen] = '\0';
    size_t close_len = nlen + 3;
    size_t inner_open_len = nlen + 2;

    int depth = 1;
    size_t pos = start + open_len;
    while (pos < len) {
        const char *next = find_bytes(s + pos, len - pos, "{", 1);
        if (!next) return -1;
        size_t at = (size_t)(next - s);
        if (at + inner_open_len <= len && memcmp(s + at, open_buf, inner_open_len) == 0) {
            depth++;
            pos = at + inner_open_len;
            continue;
        }
        if (at + close_len <= len && memcmp(s + at, close_buf, close_len) == 0) {
            depth--;
            if (depth == 0) return (int)at;
            pos = at + close_len;
            continue;
        }
        pos = at + 1;
    }
    return -1;
}

static char *dup_trim(NcParser *p, const char *s, size_t n)
{
    char *out = nc_arena_strndup(p->arena, s, n);
    nc_trim(out);
    return out;
}

static void split_args(NcParser *p, const char *raw, size_t len, NcArgList *out, int named)
{
    size_t i = 0;
    size_t start = 0;
    int brace_depth = 0;
    int have = 0;

    while (i <= len) {
        int at_end = (i == len);
        char c = at_end ? '|' : raw[i];
        if (!at_end) {
            if (c == '\\' && i + 1 < len) {
                i += 2;
                continue;
            }
            if (c == '{') {
                brace_depth++;
                i++;
                continue;
            }
            if (c == '}') {
                if (brace_depth > 0) brace_depth--;
                i++;
                continue;
            }
        }
        if ((c == '|' && brace_depth == 0) || at_end) {
            if (have || i > start) {
                char *seg = dup_trim(p, raw + start, i - start);
                if (seg[0]) {
                    char *key = NULL;
                    char *value = seg;
                    if (named) {
                        size_t k = 0;
                        while (seg[k] && seg[k] != '=') k++;
                        if (seg[k] == '=') {
                            char *ks = dup_trim(p, seg, k);
                            if (ks[0]) {
                                size_t q;
                                int ok = 1;
                                for (q = 0; ks[q]; q++) {
                                    if (!(nc_is_alnum((unsigned char)ks[q]) || ks[q] == '_' ||
                                          ks[q] == '-' || ks[q] == '.')) {
                                        ok = 0;
                                        break;
                                    }
                                }
                                if (ok) {
                                    key = ks;
                                    value = dup_trim(p, seg + k + 1, strlen(seg + k + 1));
                                }
                            }
                        }
                    }
                    nc_args_add(p, out, key, value);
                }
            }
            have = 0;
            start = i + 1;
        } else if (!at_end) {
            have = 1;
        }
        if (at_end) break;
        i++;
    }
}

static char *arg_nth(NcArgList *args, int index)
{
    NcArg *a = args->head;
    int i = 0;
    while (a) {
        if (!a->key) {
            if (i == index) return a->value;
            i++;
        }
        a = a->next;
    }
    return NULL;
}

static int valid_url(const char *url)
{
    if (!url || !url[0]) return 0;
    if (url[0] == '/' && url[1] == '/') return 0;
    if (url[0] == '/' || url[0] == '#' || url[0] == '?') return 1;
    const char *colon = strchr(url, ':');
    if (colon) {
        size_t n = (size_t)(colon - url);
        if (n == 0) return 0;
        size_t i;
        for (i = 0; i < n; i++) {
            if (!(nc_is_alnum((unsigned char)url[i]) || url[i] == '+' || url[i] == '-' || url[i] == '.')) return 0;
        }
        char scheme[16];
        if (n >= sizeof(scheme)) return 0;
        memcpy(scheme, url, n);
        scheme[n] = '\0';
        return nc_strieq(scheme, "http") || nc_strieq(scheme, "https") || nc_strieq(scheme, "mailto");
    }
    return 0;
}

static NcInline *parse_inline(NcParser *p, int start_line, const char *s, size_t len, int depth);

static NcInline *build_native_tag(NcParser *p, NcInlineType type, const char *inner, size_t inner_len,
                                  int line, int col, int depth)
{
    NcInline *n = nc_inline_new(p, type, line, col);
    if (type == NC_INLINE_CODE) {
        n->text = nc_arena_strndup(p->arena, inner, inner_len);
    } else {
        n->children = parse_inline(p, line, inner, inner_len, depth + 1);
    }
    return n;
}

static const char *try_symbol(NcParser *p, const char *s, size_t len, size_t *consume)
{
    const char *best = NULL;
    size_t best_len = 0;
    int i;
    for (i = 0; i < p->cfg->symbol_count; i++) {
        const char *from = p->cfg->symbols[i].from;
        size_t n = strlen(from);
        if (n == 0 || n > len || n <= best_len) continue;
        if (memcmp(s, from, n) == 0) {
            best = p->cfg->symbols[i].to;
            best_len = n;
        }
    }
    if (best) *consume = best_len;
    return best;
}

static NcInline *try_pattern_module(NcParser *p, const char *s, size_t len, size_t *next, int line, int col)
{
    int i;
    for (i = 0; i < p->cfg->module_count; i++) {
        NcModule *m = &p->cfg->modules[i];
        if (!nc_strieq(m->trigger, "pattern") || !m->pattern_prefix) continue;
        size_t plen = strlen(m->pattern_prefix);
        size_t slen = m->pattern_suffix ? strlen(m->pattern_suffix) : 0;
        if (plen == 0 || plen > len) continue;
        if (memcmp(s, m->pattern_prefix, plen) != 0) continue;

        size_t inner_start = plen;
        size_t inner_len = 0;
        size_t consume = 0;
        if (slen > 0) {
            const char *suf = find_bytes(s + plen, len - plen, m->pattern_suffix, slen);
            if (!suf) continue;
            inner_len = (size_t)(suf - (s + plen));
            consume = plen + inner_len + slen;
        } else {
            inner_len = 0;
            while (plen + inner_len < len &&
                   !nc_is_space((unsigned char)s[plen + inner_len]) &&
                   !nc_is_space((unsigned char)s[plen + inner_len])) {
                inner_len++;
            }
            consume = plen + inner_len;
        }
        if (inner_len == 0) continue;
        if (!nc_module_allows(m, s + inner_start, inner_len)) continue;

        NcInline *n = nc_inline_new(p, NC_INLINE_MODULE, line, col);
        n->text = nc_arena_strdup(p->arena, m->name);
        n->match = nc_arena_strndup(p->arena, s + inner_start, inner_len);
        n->trigger_text = nc_arena_strndup(p->arena, s, consume);
        *next = consume;
        p->module_calls++;
        return n;
    }
    return NULL;
}

static NcInline *parse_inline(NcParser *p, int start_line, const char *s, size_t len, int depth)
{
    InlineState st;
    memset(&st, 0, sizeof(st));
    st.p = p;
    nc_buf_init(&st.text);

    char html_stack[64][32];
    int html_stack_len = 0;

    if (depth > 32) {
        NcInline *n = nc_inline_new(p, NC_INLINE_TEXT, start_line, 1);
        n->text = nc_arena_strndup(p->arena, s, len);
        nc_buf_free(&st.text);
        nc_diag_error(p, start_line, 1, "inline nesting is too deep");
        return n;
    }

    int line = start_line;
    int col = 1;
    size_t i = 0;

    while (i < len) {
        int node_line = line;
        int node_col = col;
        char c = s[i];
        size_t next = 0;

        size_t sym_len = 0;
        const char *sym = try_symbol(p, s + i, len - i, &sym_len);
        if (sym) {
            add_text_bytes(&st, sym, strlen(sym), node_line, node_col);
            nc_utf8_advance(s + i, sym_len, &line, &col);
            i += sym_len;
            continue;
        }

        NcInline *pat = try_pattern_module(p, s + i, len - i, &next, node_line, node_col);
        if (pat) {
            push_inline(&st, pat);
            nc_utf8_advance(s + i, next, &line, &col);
            i += next;
            continue;
        }

        if (c == '\\' && i + 1 < len && s[i + 1] != '\n' &&
            is_escape_char(s[i + 1])) {
            add_text_bytes(&st, s + i + 1, 1, node_line, node_col);
            nc_utf8_advance(s + i, 2, &line, &col);
            i += 2;
            continue;
        }

        if (c == '<' && len - i >= 10 && nc_startswith_ci(s + i, "<offnomen")) {
            size_t tag_end = i + 9;
            while (tag_end < len && s[tag_end] != '>') tag_end++;
            if (tag_end < len) {
                const char *close = find_ci(s + tag_end + 1, len - tag_end - 1, "</offnomen>", 11);
                if (close) {
                    size_t inner_start = tag_end + 1;
                    size_t inner_len = (size_t)(close - (s + inner_start));
                    add_text_bytes(&st, s + inner_start, inner_len, node_line, node_col);
                    size_t consume = (size_t)(close - (s + i)) + 11;
                    nc_utf8_advance(s + i, consume, &line, &col);
                    i += consume;
                    continue;
                }
            }
        }

        if (c == '<') {
            NcBuf tag;
            size_t consumed = 0;
            int kind = 0;
            int self = 0;
            char name[64];
            int result;

            nc_buf_init(&tag);
            result = nc_html_markup(s + i, len - i, &consumed, &tag, &kind,
                                    name, sizeof(name), &self);
            if (result == NC_HTML_ALLOWED) {
                if (kind == 2) {
                    if (html_stack_len > 0 &&
                        strcmp(html_stack[html_stack_len - 1], name) == 0) {
                        html_stack_len--;
                    } else {
                        nc_buf_free(&tag);
                        add_text_bytes(&st, s + i, consumed, node_line, node_col);
                        nc_utf8_advance(s + i, consumed, &line, &col);
                        i += consumed;
                        continue;
                    }
                } else if (kind == 1 && html_stack_len < 64) {
                    strncpy(html_stack[html_stack_len], name, sizeof(html_stack[0]) - 1);
                    html_stack[html_stack_len][sizeof(html_stack[0]) - 1] = '\0';
                    html_stack_len++;
                }
                {
                    NcInline *raw = nc_inline_new(p, NC_INLINE_RAW, node_line, node_col);
                    raw->text = nc_arena_strndup(p->arena,
                                                 tag.data ? tag.data : "", tag.len);
                    push_inline(&st, raw);
                }
                nc_buf_free(&tag);
                nc_utf8_advance(s + i, consumed, &line, &col);
                i += consumed;
                continue;
            }
            if (result == NC_HTML_DECLARATION) {
                nc_buf_free(&tag);
                nc_utf8_advance(s + i, consumed, &line, &col);
                i += consumed;
                continue;
            }
            nc_buf_free(&tag);
            add_text_bytes(&st, s + i, 1, node_line, node_col);
            nc_utf8_advance(s + i, 1, &line, &col);
            i++;
            continue;
        }

        if (c == '{' && i + 1 < len && s[i + 1] == '{') {
            if (i + 2 < len && s[i + 2] == '{') {
                const char *close = find_bytes(s + i + 3, len - i - 3, "}}}", 3);
                if (!close) {
                    nc_diag_error(p, node_line, node_col, "unterminated template parameter");
                    add_text_bytes(&st, s + i, 1, node_line, node_col);
                    nc_utf8_advance(s + i, 1, &line, &col);
                    i++;
                    continue;
                }
                size_t consume = (size_t)(close - (s + i)) + 3;
                if (!p->in_template) {
                    nc_diag_warning(p, node_line, node_col, "template parameter outside a template");
                }
                add_text_bytes(&st, s + i, consume, node_line, node_col);
                nc_utf8_advance(s + i, consume, &line, &col);
                i += consume;
                continue;
            }

            int brace_depth = 0;
            size_t j = i;
            int closed = 0;
            while (j + 1 < len) {
                if (s[j] == '{' && s[j + 1] == '{') {
                    brace_depth++;
                    j += 2;
                    continue;
                }
                if (s[j] == '}' && s[j + 1] == '}') {
                    brace_depth--;
                    if (brace_depth == 0) {
                        closed = 1;
                        break;
                    }
                    j += 2;
                    continue;
                }
                j++;
            }
            if (!closed) {
                nc_diag_error(p, node_line, node_col, "unterminated template invocation");
                add_text_bytes(&st, s + i, 1, node_line, node_col);
                nc_utf8_advance(s + i, 1, &line, &col);
                i++;
                continue;
            }

            size_t body_start = i + 2;
            size_t body_end = j;
            size_t k = body_start;
            int arg_depth = 0;
            size_t split_at = (size_t)-1;
            while (k < body_end) {
                if (s[k] == '\\' && k + 1 < body_end) {
                    k += 2;
                    continue;
                }
                if (s[k] == '{' && k + 1 < body_end && s[k + 1] == '{') {
                    arg_depth++;
                    k += 2;
                    continue;
                }
                if (s[k] == '}' && k + 1 < body_end && s[k + 1] == '}') {
                    if (arg_depth > 0) arg_depth--;
                    k += 2;
                    continue;
                }
                if (s[k] == '|' && arg_depth == 0) {
                    split_at = k;
                    break;
                }
                k++;
            }

            size_t head_end = split_at == (size_t)-1 ? body_end : split_at;
            char *head = dup_trim(p, s + body_start, head_end - body_start);
            if (!head[0]) {
                nc_diag_error(p, node_line, node_col, "empty template name");
                add_text_bytes(&st, s + i, 1, node_line, node_col);
                nc_utf8_advance(s + i, 1, &line, &col);
                i++;
                continue;
            }

            NcInline *node;
            if (head[0] == '#') {
                char *name = dup_trim(p, head + 1, strlen(head + 1));
                if (!name[0]) {
                    nc_diag_error(p, node_line, node_col, "empty module name");
                    add_text_bytes(&st, s + i, 1, node_line, node_col);
                    nc_utf8_advance(s + i, 1, &line, &col);
                    i++;
                    continue;
                }
                char *first_arg = NULL;
                char *colon = strchr(name, ':');
                if (colon) {
                    *colon = '\0';
                    first_arg = colon + 1;
                    nc_trim(name);
                    nc_trim(first_arg);
                    if (!name[0]) {
                        nc_diag_error(p, node_line, node_col, "empty module name");
                        add_text_bytes(&st, s + i, 1, node_line, node_col);
                        nc_utf8_advance(s + i, 1, &line, &col);
                        i++;
                        continue;
                    }
                }
                node = nc_inline_new(p, NC_INLINE_MODULE, node_line, node_col);
                node->text = name;
                if (split_at != (size_t)-1) {
                    split_args(p, s + split_at + 1, body_end - split_at - 1, &node->args, 0);
                }
                if (first_arg && first_arg[0]) {
                    NcArg *a = (NcArg *)nc_arena_alloc(p->arena, sizeof(NcArg));
                    a->value = first_arg;
                    a->next = node->args.head;
                    node->args.head = a;
                    if (!node->args.tail) node->args.tail = a;
                    node->args.count++;
                }
                p->module_calls++;
            } else {
                node = nc_inline_new(p, NC_INLINE_TEMPLATE, node_line, node_col);
                node->text = head;
                if (split_at != (size_t)-1) {
                    split_args(p, s + split_at + 1, body_end - split_at - 1, &node->args, 1);
                }
                p->template_calls++;
            }
            push_inline(&st, node);
            size_t consume = (j + 2) - i;
            nc_utf8_advance(s + i, consume, &line, &col);
            i += consume;
            continue;
        }

        if (c == '{' && i + 1 < len && is_alpha_lower((unsigned char)s[i + 1])) {
            int close = find_matching_brace(s, len, i);
            if (close < 0) {
                add_text_bytes(&st, s + i, 1, node_line, node_col);
                nc_utf8_advance(s + i, 1, &line, &col);
                i++;
                continue;
            }
            size_t body_len = (size_t)close - i - 1;
            const char *body = s + i + 1;

            if (body_len == 2 && memcmp(body, "br", 2) == 0) {
                push_inline(&st, nc_inline_new(p, NC_INLINE_BR, node_line, node_col));
                size_t consume = body_len + 2;
                nc_utf8_advance(s + i, consume, &line, &col);
                i += consume;
                continue;
            }

            size_t name_len = 0;
            while (name_len < body_len &&
                   (is_alpha_lower((unsigned char)body[name_len]) ||
                    nc_is_digit((unsigned char)body[name_len]) || body[name_len] == '-')) name_len++;

            if (body_len > 1 && body[0] == '/') {
                add_text_bytes(&st, s + i, (size_t)close - i + 1, node_line, node_col);
                nc_diag_warning(p, node_line, node_col, "stray closing tag");
                size_t consume = (size_t)close - i + 1;
                nc_utf8_advance(s + i, consume, &line, &col);
                i += consume;
                continue;
            }

            if (name_len > 0 && name_len < body_len && body[name_len] == ':') {
                char *name = nc_arena_strndup(p->arena, body, name_len);
                size_t arg_start = name_len + 1;
                while (arg_start < body_len && (body[arg_start] == ' ' || body[arg_start] == '\t')) arg_start++;
                NcArgList args = {0};
                split_args(p, body + arg_start, body_len - arg_start, &args, 0);
                char *first = arg_nth(&args, 0);
                char *second = arg_nth(&args, 1);
                NcInline *fn = NULL;
                if (nc_strieq(name, "link")) {
                    char *target = first ? first : nc_arena_strdup(p->arena, "");
                    if (!target[0]) {
                        nc_diag_warning(p, node_line, node_col, "link target is empty");
                    } else {
                        fn = nc_inline_new(p, NC_INLINE_LINK, node_line, node_col);
                        fn->text = target;
                        if (second && second[0]) {
                            fn->children = parse_inline(p, node_line, second, strlen(second), depth + 1);
                        } else {
                            NcInline *t = nc_inline_new(p, NC_INLINE_TEXT, node_line, node_col);
                            t->text = nc_arena_strdup(p->arena, target);
                            fn->children = t;
                        }
                    }
                } else if (nc_strieq(name, "url")) {
                    char *href = first ? first : nc_arena_strdup(p->arena, "");
                    if (!valid_url(href)) {
                        nc_diag_warning(p, node_line, node_col, "invalid URL '%s'", href);
                    } else {
                        fn = nc_inline_new(p, NC_INLINE_URL, node_line, node_col);
                        fn->text = href;
                        if (second && second[0]) {
                            fn->children = parse_inline(p, node_line, second, strlen(second), depth + 1);
                        } else {
                            NcInline *t = nc_inline_new(p, NC_INLINE_TEXT, node_line, node_col);
                            t->text = nc_arena_strdup(p->arena, href);
                            fn->children = t;
                        }
                    }
                } else if (nc_strieq(name, "img")) {
                    char *src = first ? first : nc_arena_strdup(p->arena, "");
                    if (!valid_url(src)) {
                        nc_diag_warning(p, node_line, node_col, "invalid image URL '%s'", src);
                    } else {
                        fn = nc_inline_new(p, NC_INLINE_IMAGE, node_line, node_col);
                        fn->text = src;
                        fn->alt = second ? nc_arena_strdup(p->arena, second) : nc_arena_strdup(p->arena, "");
                    }
                } else {
                    nc_diag_warning(p, node_line, node_col, "unknown function '%s'", name);
                }

                if (fn) {
                    push_inline(&st, fn);
                } else {
                    add_text_bytes(&st, s + i, (size_t)close - i + 1, node_line, node_col);
                }
                size_t consume = (size_t)close - i + 1;
                nc_utf8_advance(s + i, consume, &line, &col);
                i += consume;
                continue;
            }

            if (name_len == body_len && valid_tag_name(body, body_len)) {
                char *name = nc_arena_strndup(p->arena, body, body_len);
                NcInlineType type;
                int known = 1;
                if (nc_strieq(name, "b") || nc_strieq(name, "strong")) type = NC_INLINE_STRONG;
                else if (nc_strieq(name, "i") || nc_strieq(name, "em")) type = NC_INLINE_EM;
                else if (nc_strieq(name, "u")) type = NC_INLINE_U;
                else if (nc_strieq(name, "s") || nc_strieq(name, "del")) type = NC_INLINE_DEL;
                else if (nc_strieq(name, "sub")) type = NC_INLINE_SUB;
                else if (nc_strieq(name, "sup")) type = NC_INLINE_SUP;
                else if (nc_strieq(name, "mark")) type = NC_INLINE_MARK;
                else if (nc_strieq(name, "small")) type = NC_INLINE_SMALL;
                else if (nc_strieq(name, "code")) type = NC_INLINE_CODE;
                else { known = 0; type = NC_INLINE_TEXT; }

                if (!known) {
                    int end = find_closing_tag(s, len, i, name, body_len + 2);
                    nc_diag_warning(p, node_line, node_col, "unknown tag '%s'", name);
                    if (end >= 0) {
                        size_t close_len = body_len + 3;
                        size_t consume = (size_t)end + close_len - i;
                        add_text_bytes(&st, s + i, consume, node_line, node_col);
                        nc_utf8_advance(s + i, consume, &line, &col);
                        i += consume;
                        continue;
                    }
                    add_text_bytes(&st, s + i, (size_t)close - i + 1, node_line, node_col);
                    size_t consume = (size_t)close - i + 1;
                    nc_utf8_advance(s + i, consume, &line, &col);
                    i += consume;
                    continue;
                }

                size_t open_len = body_len + 2;
                if (type == NC_INLINE_CODE) {
                    char close_tag[128];
                    if (body_len + 3 < sizeof(close_tag)) {
                        close_tag[0] = '{';
                        close_tag[1] = '/';
                        memcpy(close_tag + 2, name, body_len);
                        close_tag[2 + body_len] = '}';
                        close_tag[3 + body_len] = '\0';
                    }
                    const char *ct = find_bytes(s + i + open_len, len - i - open_len,
                                                 close_tag, body_len + 3);
                    if (!ct) {
                        nc_diag_warning(p, node_line, node_col, "unclosed tag '%s'", name);
                        add_text_bytes(&st, s + i, open_len, node_line, node_col);
                        nc_utf8_advance(s + i, open_len, &line, &col);
                        i += open_len;
                        continue;
                    }
                    size_t inner_len = (size_t)(ct - (s + i + open_len));
                    NcInline *node = build_native_tag(p, type, s + i + open_len, inner_len,
                                                      node_line, node_col, depth);
                    push_inline(&st, node);
                    size_t consume = open_len + inner_len + body_len + 3;
                    nc_utf8_advance(s + i, consume, &line, &col);
                    i += consume;
                    continue;
                }

                int end = find_closing_tag(s, len, i, name, open_len);
                if (end < 0) {
                    nc_diag_warning(p, node_line, node_col, "unclosed tag '%s'", name);
                    add_text_bytes(&st, s + i, open_len, node_line, node_col);
                    nc_utf8_advance(s + i, open_len, &line, &col);
                    i += open_len;
                    continue;
                }
                size_t inner_len = (size_t)end - (i + open_len);
                NcInline *node = build_native_tag(p, type, s + i + open_len, inner_len,
                                                  node_line, node_col, depth);
                push_inline(&st, node);
                size_t consume = (size_t)end + body_len + 3 - i;
                nc_utf8_advance(s + i, consume, &line, &col);
                i += consume;
                continue;
            }

            add_text_bytes(&st, s + i, 1, node_line, node_col);
            nc_utf8_advance(s + i, 1, &line, &col);
            i++;
            continue;
        }

        add_text_bytes(&st, s + i, 1, node_line, node_col);
        nc_utf8_advance(s + i, 1, &line, &col);
        i++;
    }

    flush_text(&st);
    if (html_stack_len > 0) {
        NcBuf close;
        int k;
        nc_buf_init(&close);
        for (k = html_stack_len - 1; k >= 0; k--) {
            nc_buf_puts(&close, "</");
            nc_buf_puts(&close, html_stack[k]);
            nc_buf_putc(&close, '>');
        }
        {
            NcInline *raw = nc_inline_new(p, NC_INLINE_RAW, start_line, 1);
            raw->text = nc_arena_strndup(p->arena, close.data ? close.data : "", close.len);
            push_inline(&st, raw);
        }
        nc_buf_free(&close);
    }
    nc_buf_free(&st.text);
    return st.head;
}

static int heading_match(const char *line, int *level, const char **text)
{
    const char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    int n = 0;
    while (p[n] == ':') n++;
    if (n < 2 || n > 6) return 0;
    if (p[n] != ' ' && p[n] != '\t') return 0;
    const char *t = p + n;
    while (*t == ' ' || *t == '\t') t++;
    if (!*t) return 0;
    *level = n;
    *text = t;
    return 1;
}

static int hr_match(const char *line)
{
    const char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    if (p[0] != ':' || p[1] != ':') return 0;
    p += 2;
    int dashes = 0;
    while (*p == '-') {
        dashes++;
        p++;
    }
    if (dashes < 3) return 0;
    while (*p == ' ' || *p == '\t') p++;
    return *p == '\0';
}

static int quote_match(const char *line, const char **text)
{
    const char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    if (p[0] != ':' || p[1] != ':' || p[2] != '>') return 0;
    p += 3;
    if (*p == ' ') p++;
    *text = p;
    return 1;
}

static int list_match(const char *line, int *depth, int *ordered, const char **text)
{
    const char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    if (p[0] != ':' || p[1] != ':') return 0;
    p += 2;
    const char *marks = p;
    while (*p == '*' || *p == '#') p++;
    size_t n = (size_t)(p - marks);
    if (n == 0) return 0;
    if (*p != ' ' && *p != '\t') return 0;
    while (*p == ' ' || *p == '\t') p++;
    if (!*p) return 0;
    *depth = (int)n;
    *ordered = marks[0] == '#';
    *text = p;
    return 1;
}

static int code_match(const char *line, const char **lang)
{
    const char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    if (strncmp(p, "::code", 6) != 0) return 0;
    p += 6;
    if (*p && *p != ' ' && *p != '\t') return 0;
    while (*p == ' ' || *p == '\t') p++;
    const char *start = p;
    while (*p && *p != ' ' && *p != '\t') p++;
    *lang = start;
    while (*p == ' ' || *p == '\t') p++;
    return *p == '\0';
}

static int table_match(const char *line)
{
    const char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    if (strncmp(p, "::table", 7) != 0) return 0;
    p += 7;
    while (*p == ' ' || *p == '\t') p++;
    return *p == '\0';
}

static int html_match(const char *line)
{
    const char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    if (strncmp(p, "::html", 6) != 0) return 0;
    p += 6;
    while (*p == ' ' || *p == '\t') p++;
    return *p == '\0';
}

static int end_marker(const char *line)
{
    const char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    if (strncmp(p, "::end", 5) != 0) return 0;
    p += 5;
    while (*p == ' ' || *p == '\t') p++;
    return *p == '\0';
}

static int pre_close(const char *line)
{
    const char *p = line;
    while (*p) {
        if (*p == '<' && p[1] == '/') {
            const char *q = p + 2;
            if (nc_startswith_ci(q, "pre")) {
                q += 3;
                while (*q == ' ' || *q == '\t') q++;
                if (*q == '>') return 1;
            }
        }
        p++;
    }
    return 0;
}

static int blank_line(const char *line)
{
    while (*line) {
        if (!nc_is_space((unsigned char)*line)) return 0;
        line++;
    }
    return 1;
}

static int directive_match(const char *line, const char **name, size_t *name_len, const char **rest)
{
    const char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '@') return 0;
    p++;
    if (!nc_is_alpha((unsigned char)*p)) return 0;
    const char *start = p;
    while (nc_is_alnum((unsigned char)*p) || *p == '_' || *p == '-') p++;
    *name = start;
    *name_len = (size_t)(p - start);
    *rest = p;
    return 1;
}

static int line_module_match(NcParser *p, const char *line, const NcModule **mod, const char **text)
{
    const char *q = line;
    while (*q == ' ' || *q == '\t') q++;
    int i;
    for (i = 0; i < p->cfg->module_count; i++) {
        NcModule *m = &p->cfg->modules[i];
        if (!nc_strieq(m->trigger, "line") || !m->line_prefix) continue;
        size_t n = strlen(m->line_prefix);
        if (n == 0 || strncmp(q, m->line_prefix, n) != 0) continue;
        *mod = m;
        *text = q + n;
        return 1;
    }
    return 0;
}

static int starts_block(NcParser *p, const char *line)
{
    int level, depth, ordered;
    const char *text;
    const char *lang;
    const char *name, *rest;
    size_t name_len;
    if (hr_match(line)) return 1;
    if (quote_match(line, &text)) return 1;
    if (list_match(line, &depth, &ordered, &text)) return 1;
    if (heading_match(line, &level, &text)) return 1;
    if (code_match(line, &lang)) return 1;
    if (table_match(line)) return 1;
    if (html_match(line)) return 1;
    {
        char tag[64];
        int mode;
        if (nc_html_block(line, tag, sizeof(tag), &mode)) return 1;
    }
    if (directive_match(line, &name, &name_len, &rest)) return 1;
    const NcModule *m;
    if (line_module_match(p, line, &m, &text)) return 1;
    return 0;
}

static int redirect_code_value(const char *value, int *code)
{
    if (nc_strieq(value, "301") || nc_strieq(value, "permanent")) {
        *code = 301;
        return 1;
    }
    if (nc_strieq(value, "302") || nc_strieq(value, "temporary")) {
        *code = 302;
        return 1;
    }
    return 0;
}

static void parse_directive(NcParser *p, NcDoc *doc, const char *name, size_t name_len,
                            const char *rest, int line, NcBlock **head, NcBlock **tail)
{
    char *dname = nc_arena_strndup(p->arena, name, name_len);
    NcArgList args = {0};
    const char *r = rest;
    while (*r == ' ' || *r == '\t') r++;
    if (*r == '|') {
        split_args(p, r + 1, strlen(r + 1), &args, 1);
    } else if (*r) {
        char *v = dup_trim(p, r, strlen(r));
        nc_args_add(p, &args, NULL, v);
    }

    char *target = NULL;
    int has_target_key = 0;
    NcArg *a;
    for (a = args.head; a; a = a->next) {
        if (a->key && nc_strieq(a->key, "target")) {
            target = a->value;
            has_target_key = 1;
            break;
        }
    }
    if (!target) {
        for (a = args.head; a; a = a->next) {
            if (!a->key) {
                target = a->value;
                break;
            }
        }
    }

    if (nc_strieq(dname, "redirect")) {
        int status = 0;
        int positional = 0;
        for (a = args.head; a; a = a->next) {
            if (!a->key) {
                int code;
                positional++;
                if (!has_target_key && positional == 1) continue;
                if (redirect_code_value(a->value, &code)) status = code;
                else nc_diag_warning(p, line, 1, "unknown @redirect option '%s'", a->value);
                continue;
            }
            if (nc_strieq(a->key, "target")) continue;
            if (nc_strieq(a->key, "code") || nc_strieq(a->key, "status")) {
                int code;
                if (redirect_code_value(a->value, &code)) status = code;
                else nc_diag_error(p, line, 1, "@redirect status must be 301 or 302");
            } else if (nc_strieq(a->key, "permanent")) {
                status = 301;
            } else if (nc_strieq(a->key, "temporary")) {
                status = 302;
            } else {
                nc_diag_warning(p, line, 1, "unknown @redirect option '%s'", a->key);
            }
        }
        if (!target || !target[0]) {
            nc_diag_error(p, line, 1, "@redirect needs a target");
        } else if (doc->blocks) {
            nc_diag_error(p, line, 1, "@redirect must come before any content");
        } else {
            doc->redirect = target;
            doc->redirect_status = status;
        }
        return;
    }
    if (nc_strieq(dname, "title")) {
        if (!target || !target[0]) nc_diag_error(p, line, 1, "@title needs a value");
        else doc->title = target;
        return;
    }
    if (nc_strieq(dname, "description")) {
        if (!target || !target[0]) nc_diag_error(p, line, 1, "@description needs a value");
        else doc->description = target;
        return;
    }

    nc_diag_warning(p, line, 1, "unknown directive '@%s'", dname);
    NcBlock *b = nc_block_new(p, NC_BLOCK_DIRECTIVE, line);
    b->name = dname;
    b->args = args;
    if (*tail) (*tail)->next = b;
    else *head = b;
    *tail = b;
}

typedef struct {
    int depth;
    int ordered;
    char *text;
    int line;
} FlatItem;

static NcBlock *build_list_tree(NcParser *p, FlatItem *items, int count, int *index,
                                int depth, int ordered, int *item_count)
{
    NcBlock *list = nc_block_new(p, NC_BLOCK_LIST, items[*index].line);
    list->ordered = ordered;
    NcListItem *tail = NULL;
    while (*index < count) {
        FlatItem *it = &items[*index];
        if (it->depth != depth || it->ordered != ordered) break;
        (*index)++;
        NcListItem *li = (NcListItem *)nc_arena_alloc(p->arena, sizeof(NcListItem));
        li->line = it->line;
        li->content = parse_inline(p, it->line, it->text, strlen(it->text), 0);
        if (*index < count && items[*index].depth > depth) {
            int child_count = 0;
            li->children = build_list_tree(p, items, count, index, items[*index].depth,
                                           items[*index].ordered, &child_count);
        }
        if (tail) tail->next = li;
        else list->items = li;
        tail = li;
        list->item_count++;
        (*item_count)++;
    }
    return list;
}

static void append_block(NcBlock **head, NcBlock **tail, NcBlock *b)
{
    if (*tail) (*tail)->next = b;
    else *head = b;
    *tail = b;
}

static char **split_table_cells(NcParser *p, const char *line, int *count_out)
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
    for (i = 0; i < len; i++) {
        char c = start[i];
        if (c == '\\' && i + 1 < len && start[i + 1] == '|') {
            nc_buf_putc(&cell, '|');
            i++;
            continue;
        }
        if (c == '{') {
            if (i + 5 < len && strncmp(start + i, "{code}", 6) == 0) {
                const char *close = strstr(start + i + 6, "{/code}");
                if (close) {
                    size_t n = (size_t)(close - (start + i)) + 7;
                    nc_buf_putn(&cell, start + i, n);
                    i = (size_t)(close - start) + 6;
                    continue;
                }
            }
            const char *close = strchr(start + i + 1, '}');
            if (close) {
                size_t n = (size_t)(close - (start + i)) + 1;
                nc_buf_putn(&cell, start + i, n);
                i = (size_t)(close - start);
                continue;
            }
        }
        if (c == '|') {
            char *value = nc_arena_strdup(p->arena, cell.data ? cell.data : "");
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

    char *value = nc_arena_strdup(p->arena, cell.data ? cell.data : "");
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

static int table_separator_cell(const char *cell)
{
    const char *p = cell;
    if (*p == ':') p++;
    int dashes = 0;
    while (*p == '-') {
        dashes++;
        p++;
    }
    if (*p == ':') p++;
    return dashes >= 3 && *p == '\0';
}

static int table_separator_row(char **cells, int count)
{
    int i;
    for (i = 0; i < count; i++) {
        if (!table_separator_cell(cells[i])) return 0;
    }
    return count > 0;
}

static int table_align_cell(const char *cell)
{
    size_t len = strlen(cell);
    int left = len > 0 && cell[0] == ':';
    int right = len > 0 && cell[len - 1] == ':';
    if (left && right) return 2;
    if (right) return 3;
    if (left) return 1;
    return 0;
}

static void parse_table_block(NcParser *p, char **lines, int count, int *index,
                              int first_line, NcBlock **head, NcBlock **tail)
{
    int line_no = first_line + *index;
    NcBlock *b = nc_block_new(p, NC_BLOCK_TABLE, line_no);
    NcTableRow *row_tail = NULL;
    int align_set = 0;
    (*index)++;

    while (*index < count) {
        const char *line = lines[*index];
        if (end_marker(line)) {
            (*index)++;
            break;
        }

        int line_index = *index;
        (*index)++;

        const char *q = line;
        while (*q == ' ' || *q == '\t') q++;
        if (*q != '|') continue;

        int cell_count = 0;
        char **cells = split_table_cells(p, q, &cell_count);
        if (cell_count == 0) {
            free(cells);
            continue;
        }

        if (table_separator_row(cells, cell_count)) {
            if (!align_set) {
                b->align = (int *)nc_arena_alloc(p->arena, sizeof(int) * (size_t)cell_count);
                int i;
                for (i = 0; i < cell_count; i++) b->align[i] = table_align_cell(cells[i]);
                b->align_count = cell_count;
                align_set = 1;
            }
            free(cells);
            continue;
        }

        NcTableRow *row = (NcTableRow *)nc_arena_alloc(p->arena, sizeof(NcTableRow));
        NcTableCell *cell_tail = NULL;
        int i;
        for (i = 0; i < cell_count; i++) {
            NcTableCell *cell = (NcTableCell *)nc_arena_alloc(p->arena, sizeof(NcTableCell));
            cell->content = parse_inline(p, first_line + line_index, cells[i], strlen(cells[i]), 0);
            if (cell_tail) cell_tail->next = cell;
            else row->cells = cell;
            cell_tail = cell;
            row->cell_count++;
        }
        if (row_tail) row_tail->next = row;
        else b->rows = row;
        row_tail = row;
        b->row_count++;
        free(cells);
    }

    append_block(head, tail, b);
}

static void parse_html_block(NcParser *p, char **lines, int count, int *index,
                             int first_line, NcBlock **head, NcBlock **tail)
{
    NcBlock *b = nc_block_new(p, NC_BLOCK_HTML, first_line + *index);
    NcBuf raw;
    nc_buf_init(&raw);
    (*index)++;

    while (*index < count) {
        const char *line = lines[*index];
        if (end_marker(line)) {
            (*index)++;
            break;
        }
        if (raw.len) nc_buf_putc(&raw, '\n');
        nc_buf_puts(&raw, line);
        (*index)++;
    }

    if (p->cfg->allow_html) {
        b->html = nc_arena_strdup(p->arena, raw.data ? raw.data : "");
    } else {
        b->html = nc_html_sanitize(p->arena, raw.data ? raw.data : "", raw.len);
        b->html_safe = 1;
    }
    nc_buf_free(&raw);
    append_block(head, tail, b);
}

static void parse_bare_html_block(NcParser *p, char **lines, int count, int *index,
                                  int first_line, NcBlock **head, NcBlock **tail)
{
    char tag[64];
    int mode = 0;
    int start = *index;
    NcBuf raw;

    if (!nc_html_block(lines[start], tag, sizeof(tag), &mode)) return;

    nc_buf_init(&raw);
    if (mode == 3) {
        nc_buf_puts(&raw, lines[start]);
        (*index)++;
    } else if (mode == 1) {
        while (*index < count) {
            int done;
            nc_buf_puts(&raw, lines[*index]);
            nc_buf_putc(&raw, '\n');
            done = pre_close(lines[*index]);
            (*index)++;
            if (done) break;
        }
    } else if (mode == 2) {
        while (*index < count) {
            int done;
            nc_buf_puts(&raw, lines[*index]);
            nc_buf_putc(&raw, '\n');
            done = strstr(lines[*index], "-->") != NULL;
            (*index)++;
            if (done) break;
        }
    } else {
        while (*index < count && !blank_line(lines[*index])) {
            nc_buf_puts(&raw, lines[*index]);
            nc_buf_putc(&raw, '\n');
            (*index)++;
        }
    }

    {
        NcBlock *b = nc_block_new(p, NC_BLOCK_HTML, first_line + start);
        b->html = nc_html_sanitize(p->arena, raw.data ? raw.data : "", raw.len);
        b->html_safe = 1;
        append_block(head, tail, b);
    }
    nc_buf_free(&raw);
}

static void parse_blocks(NcParser *p, NcDoc *doc, char **lines, int count,
                         int first_line, NcBlock **head, NcBlock **tail)
{
    int i = 0;
    while (i < count) {
        const char *line = lines[i];
        int line_no = first_line + i;

        if (!line[0]) {
            i++;
            continue;
        }

        const char *name, *rest;
        size_t name_len;
        if (directive_match(line, &name, &name_len, &rest)) {
            parse_directive(p, doc, name, name_len, rest, line_no, head, tail);
            i++;
            continue;
        }

        const NcModule *lmod;
        const char *ltext;
        if (line_module_match(p, line, &lmod, &ltext)) {
            NcBlock *b = nc_block_new(p, NC_BLOCK_MODULE, line_no);
            b->name = nc_arena_strdup(p->arena, lmod->name);
            b->trigger_text = nc_arena_strdup(p->arena, ltext);
            b->match = nc_arena_strdup(p->arena, "");
            append_block(head, tail, b);
            p->module_calls++;
            i++;
            continue;
        }

        if (hr_match(line)) {
            append_block(head, tail, nc_block_new(p, NC_BLOCK_HR, line_no));
            i++;
            continue;
        }

        const char *qtext;
        if (quote_match(line, &qtext)) {
            char **inner = (char **)nc_xmalloc(sizeof(char *) * (size_t)(count - i));
            int k = 0;
            int start_line = line_no;
            while (i < count && quote_match(lines[i], &qtext)) {
                inner[k++] = (char *)qtext;
                i++;
            }
            NcBlock *b = nc_block_new(p, NC_BLOCK_QUOTE, start_line);
            NcBlock *children_head = NULL;
            NcBlock *children_tail = NULL;
            parse_blocks(p, doc, inner, k, start_line, &children_head, &children_tail);
            b->children = children_head;
            free(inner);
            append_block(head, tail, b);
            continue;
        }

        int depth, ordered;
        const char *ltext2;
        if (list_match(line, &depth, &ordered, &ltext2)) {
            int cap = 8;
            int n = 0;
            FlatItem *items = (FlatItem *)nc_xmalloc(sizeof(FlatItem) * (size_t)cap);
            while (i < count && list_match(lines[i], &depth, &ordered, &ltext2)) {
                if (n == cap) {
                    cap *= 2;
                    items = (FlatItem *)nc_xrealloc(items, sizeof(FlatItem) * (size_t)cap);
                }
                NcBuf text;
                nc_buf_init(&text);
                nc_buf_puts(&text, ltext2);
                int item_line = first_line + i;
                i++;
                while (i < count && lines[i][0]) {
                    const char *cont = lines[i];
                    int spaces = 0;
                    while (cont[spaces] == ' ') spaces++;
                    if (spaces < 2) break;
                    if (cont[spaces] == ':' && cont[spaces + 1] == ':') break;
                    char *trimmed = nc_arena_strdup(p->arena, cont + spaces);
                    nc_buf_putc(&text, '\n');
                    nc_buf_puts(&text, trimmed);
                    i++;
                }
                items[n].depth = depth;
                items[n].ordered = ordered;
                items[n].text = nc_buf_take(&text);
                items[n].line = item_line;
                n++;
            }
            int index = 0;
            while (index < n) {
                int total = 0;
                NcBlock *list = build_list_tree(p, items, n, &index, items[index].depth,
                                                items[index].ordered, &total);
                append_block(head, tail, list);
            }
            int j;
            for (j = 0; j < n; j++) free(items[j].text);
            free(items);
            continue;
        }

        int level;
        const char *htext;
        if (heading_match(line, &level, &htext)) {
            NcBlock *b = nc_block_new(p, NC_BLOCK_HEADING, line_no);
            b->level = level;
            b->inlines = parse_inline(p, line_no, htext, strlen(htext), 0);
            append_block(head, tail, b);
            i++;
            continue;
        }

        if (table_match(line)) {
            parse_table_block(p, lines, count, &i, first_line, head, tail);
            continue;
        }

        if (html_match(line)) {
            parse_html_block(p, lines, count, &i, first_line, head, tail);
            continue;
        }

        {
            char btag[64];
            int bmode = 0;
            if (nc_html_block(line, btag, sizeof(btag), &bmode)) {
                parse_bare_html_block(p, lines, count, &i, first_line, head, tail);
                continue;
            }
        }

        const char *lang;
        if (code_match(line, &lang)) {
            NcBlock *b = nc_block_new(p, NC_BLOCK_CODE, line_no);
            if (lang[0]) {
                const char *e = lang;
                while (*e && *e != ' ' && *e != '\t') e++;
                b->lang = nc_arena_strndup(p->arena, lang, (size_t)(e - lang));
            }
            i++;
            NcBuf code;
            nc_buf_init(&code);
            int closed = 0;
            while (i < count) {
                if (end_marker(lines[i])) {
                    closed = 1;
                    i++;
                    break;
                }
                if (code.len) nc_buf_putc(&code, '\n');
                nc_buf_puts(&code, lines[i]);
                i++;
            }
            if (!closed) nc_diag_error(p, line_no, 1, "unterminated code block (missing ::end)");
            b->code = nc_buf_take(&code);
            append_block(head, tail, b);
            continue;
        }

        if (end_marker(line)) {
            nc_diag_warning(p, line_no, 1, "unexpected ::end");
        }

        int start = i;
        while (i < count && lines[i][0] && !starts_block(p, lines[i])) i++;
        if (i == start) i++;
        NcBuf para;
        nc_buf_init(&para);
        int k;
        for (k = start; k < i; k++) {
            if (para.len) nc_buf_putc(&para, '\n');
            const char *ls = lines[k];
            while (*ls == ' ' || *ls == '\t') ls++;
            nc_buf_puts(&para, ls);
        }
        NcBlock *b = nc_block_new(p, NC_BLOCK_PARAGRAPH, first_line + start);
        b->inlines = parse_inline(p, first_line + start, para.data ? para.data : "",
                                  para.len, 0);
        nc_buf_free(&para);
        append_block(head, tail, b);
    }
}

NcDoc *nc_parse(NcParser *p, const char *src, size_t len)
{
    while (len >= 3 && (unsigned char)src[0] == 0xEF &&
           (unsigned char)src[1] == 0xBB && (unsigned char)src[2] == 0xBF) {
        src += 3;
        len -= 3;
    }

    char *norm = (char *)nc_arena_alloc(p->arena, len + 1);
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

    NcDoc *doc = (NcDoc *)nc_arena_alloc(p->arena, sizeof(NcDoc));
    NcBlock *head = NULL;
    NcBlock *tail = NULL;
    parse_blocks(p, doc, lines, li, 1, &head, &tail);
    doc->blocks = head;
    free(lines);
    return doc;
}

NcDoc *nc_parse_file(NcParser *p, const char *path)
{
    size_t len = 0;
    char *err = NULL;
    char *text = nc_read_file(p->arena, path, &len, &err);
    if (!text) {
        nc_diag_error(p, 1, 1, "%s: %s", path, err ? err : "read failed");
        free(err);
        return NULL;
    }
    NcDoc *doc = nc_parse(p, text, len);
    return doc;
}

static void validate_inlines(NcParser *p, NcInline *n)
{
    while (n) {
        if (n->type == NC_INLINE_TEMPLATE) {
            char *path = NULL;
            int is_html = 0;
            if (!nc_template_find(p->cfg, n->text, &path, &is_html)) {
                nc_diag_error(p, n->line, n->col, "template '%s' was not found", n->text);
            }
        } else if (n->type == NC_INLINE_MODULE) {
            if (!nc_module_find(p->cfg, n->text)) {
                nc_diag_error(p, n->line, n->col, "module '%s' is not configured", n->text);
            }
        }
        validate_inlines(p, n->children);
        n = n->next;
    }
}

static void validate_blocks(NcParser *p, NcBlock *b)
{
    while (b) {
        validate_inlines(p, b->inlines);
        if (b->type == NC_BLOCK_LIST) {
            NcListItem *it = b->items;
            while (it) {
                validate_inlines(p, it->content);
                validate_blocks(p, it->children);
                it = it->next;
            }
        }
        if (b->type == NC_BLOCK_TABLE) {
            NcTableRow *row = b->rows;
            while (row) {
                NcTableCell *cell = row->cells;
                while (cell) {
                    validate_inlines(p, cell->content);
                    cell = cell->next;
                }
                row = row->next;
            }
        }
        if (b->type == NC_BLOCK_MODULE) {
            if (!nc_module_find(p->cfg, b->name)) {
                nc_diag_error(p, b->line, 1, "module '%s' is not configured", b->name);
            }
        }
        validate_blocks(p, b->children);
        b = b->next;
    }
}

void nc_validate_refs(NcParser *p, NcDoc *doc)
{
    validate_blocks(p, doc->blocks);
}
