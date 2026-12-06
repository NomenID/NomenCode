/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#include "convert.h"

#include <stdlib.h>
#include <string.h>

typedef struct HAttr {
    char *name;
    char *value;
    struct HAttr *next;
} HAttr;

typedef struct HNode {
    int is_text;
    char *text;
    char *tag;
    HAttr *attrs;
    struct HNode *children;
    struct HNode *next;
} HNode;

typedef struct HParser {
    NcArena *arena;
    const char *src;
    size_t len;
    size_t pos;
} HParser;

static HNode *h_new(NcArena *a, int is_text)
{
    HNode *n = (HNode *)nc_arena_alloc(a, sizeof(HNode));
    n->is_text = is_text;
    return n;
}

static void h_append(HNode *parent, HNode *child)
{
    if (!parent->children) {
        parent->children = child;
        return;
    }
    HNode *t = parent->children;
    while (t->next) t = t->next;
    t->next = child;
}

static const char *h_attr(HNode *n, const char *name)
{
    HAttr *a = n->attrs;
    while (a) {
        if (nc_strieq(a->name, name)) return a->value;
        a = a->next;
    }
    return NULL;
}

static int h_is_void(const char *tag)
{
    static const char *voids[] = {
        "area", "base", "br", "col", "embed", "hr", "img", "input",
        "link", "meta", "param", "source", "track", "wbr", NULL
    };
    int i;
    for (i = 0; voids[i]; i++) {
        if (nc_strieq(tag, voids[i])) return 1;
    }
    return 0;
}

static int h_is_raw_text(const char *tag)
{
    return nc_strieq(tag, "script") || nc_strieq(tag, "style");
}

static int is_name_char(int c)
{
    return nc_is_alnum(c) || c == '-' || c == '_' || c == ':';
}

static void skip_to(HNode *unused, HParser *p, const char *needle, size_t n)
{
    (void)unused;
    while (p->pos < p->len) {
        if (p->src[p->pos] == '<') {
            size_t remain = p->len - p->pos;
            size_t i;
            if (remain >= n) {
                int match = 1;
                for (i = 0; i < n; i++) {
                    if (nc_lower((unsigned char)p->src[p->pos + i]) !=
                        nc_lower((unsigned char)needle[i])) {
                        match = 0;
                        break;
                    }
                }
                if (match) return;
            }
        }
        p->pos++;
    }
}

static char *decode_span(NcArena *a, const char *s, size_t n)
{
    NcBuf b;
    nc_buf_init(&b);
    nc_html_entity_decode(s, n, &b);
    char *out = nc_arena_strdup(a, b.data ? b.data : "");
    nc_buf_free(&b);
    return out;
}

static HNode *parse_html(NcArena *a, const char *src, size_t len)
{
    HParser p;
    p.arena = a;
    p.src = src;
    p.len = len;
    p.pos = 0;

    HNode *root = h_new(a, 0);
    root->tag = nc_arena_strdup(a, "#root");

    HNode *stack[256];
    int top = 0;
    stack[0] = root;

    while (p.pos < p.len) {
        if (p.src[p.pos] != '<') {
            size_t start = p.pos;
            while (p.pos < p.len && p.src[p.pos] != '<') p.pos++;
            char *text = decode_span(a, src + start, p.pos - start);
            if (text[0]) {
                HNode *n = h_new(a, 1);
                n->text = text;
                h_append(stack[top], n);
            }
            continue;
        }

        if (p.pos + 3 < p.len && strncmp(src + p.pos, "<!--", 4) == 0) {
            const char *end = strstr(src + p.pos + 4, "-->");
            if (!end) break;
            p.pos = (size_t)(end - src) + 3;
            continue;
        }
        if (p.pos + 1 < p.len && (src[p.pos + 1] == '!' || src[p.pos + 1] == '?')) {
            const char *end = strchr(src + p.pos, '>');
            if (!end) break;
            p.pos = (size_t)(end - src) + 1;
            continue;
        }

        if (p.pos + 1 < p.len && src[p.pos + 1] == '/') {
            size_t i = p.pos + 2;
            while (i < p.len && nc_is_space((unsigned char)src[i])) i++;
            size_t ns = i;
            while (i < p.len && is_name_char((unsigned char)src[i])) i++;
            char *name = nc_arena_strndup(a, src + ns, i - ns);
            size_t q;
            for (q = 0; name[q]; q++) name[q] = nc_lower((unsigned char)name[q]);
            while (i < p.len && src[i] != '>') i++;
            if (i < p.len) i++;
            p.pos = i;
            int k;
            for (k = top; k >= 1; k--) {
                if (nc_strieq(stack[k]->tag, name)) {
                    top = k - 1;
                    break;
                }
            }
            continue;
        }

        size_t i = p.pos + 1;
        if (i >= p.len || !nc_is_alpha((unsigned char)src[i])) {
            HNode *n = h_new(a, 1);
            n->text = nc_arena_strdup(a, "<");
            h_append(stack[top], n);
            p.pos++;
            continue;
        }
        size_t ns = i;
        while (i < p.len && is_name_char((unsigned char)src[i])) i++;
        char *name = nc_arena_strndup(a, src + ns, i - ns);
        size_t q;
        for (q = 0; name[q]; q++) name[q] = nc_lower((unsigned char)name[q]);

        HNode *node = h_new(a, 0);
        node->tag = name;

        int self_close = 0;
        for (;;) {
            while (i < p.len && nc_is_space((unsigned char)src[i])) i++;
            if (i >= p.len) break;
            if (src[i] == '>') {
                i++;
                break;
            }
            if (src[i] == '/' && i + 1 < p.len && src[i + 1] == '>') {
                self_close = 1;
                i += 2;
                break;
            }
            size_t as = i;
            while (i < p.len && !nc_is_space((unsigned char)src[i]) &&
                   src[i] != '=' && src[i] != '>' && src[i] != '/') i++;
            if (i == as) {
                i++;
                continue;
            }
            char *aname = nc_arena_strndup(a, src + as, i - as);
            size_t z;
            for (z = 0; aname[z]; z++) aname[z] = nc_lower((unsigned char)aname[z]);
            while (i < p.len && nc_is_space((unsigned char)src[i])) i++;
            char *aval = nc_arena_strdup(a, "");
            if (i < p.len && src[i] == '=') {
                i++;
                while (i < p.len && nc_is_space((unsigned char)src[i])) i++;
                if (i < p.len && (src[i] == '"' || src[i] == '\'')) {
                    char quote = src[i++];
                    size_t vs = i;
                    while (i < p.len && src[i] != quote) i++;
                    aval = decode_span(a, src + vs, i - vs);
                    if (i < p.len) i++;
                } else {
                    size_t vs = i;
                    while (i < p.len && !nc_is_space((unsigned char)src[i]) && src[i] != '>') i++;
                    aval = decode_span(a, src + vs, i - vs);
                }
            }
            HAttr *at = (HAttr *)nc_arena_alloc(a, sizeof(HAttr));
            at->name = aname;
            at->value = aval;
            if (!node->attrs) node->attrs = at;
            else {
                HAttr *tt = node->attrs;
                while (tt->next) tt = tt->next;
                tt->next = at;
            }
        }
        p.pos = i;
        h_append(stack[top], node);

        if (h_is_raw_text(name)) {
            char close_tag[32];
            snprintf(close_tag, sizeof(close_tag), "</%s", name);
            skip_to(NULL, &p, close_tag, strlen(close_tag));
            if (p.pos < p.len) {
                const char *end = strchr(src + p.pos, '>');
                if (end) p.pos = (size_t)(end - src) + 1;
            }
            continue;
        }

        if (!self_close && !h_is_void(name) && top < 255) {
            top++;
            stack[top] = node;
        }
    }

    return root;
}

static void nomen_char(NcBuf *out, char c)
{
    if (c == '\\' || c == '{' || c == '}' || c == '|') nc_buf_putc(out, '\\');
    nc_buf_putc(out, c);
}

static void nomen_text(NcBuf *out, const char *s)
{
    while (*s) {
        nomen_char(out, *s);
        s++;
    }
}

static void append_collapsed(NcBuf *out, const char *s)
{
    int pending = 0;
    int any = 0;
    while (*s) {
        unsigned char c = (unsigned char)*s;
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            pending = 1;
        } else {
            if (pending && (any || out->len > 0)) {
                if (!(out->len && out->data[out->len - 1] == ' ')) nc_buf_putc(out, ' ');
            }
            pending = 0;
            any = 1;
            nomen_char(out, (char)c);
        }
        s++;
    }
    if (pending && any) {
        if (!(out->len && out->data[out->len - 1] == ' ')) nc_buf_putc(out, ' ');
    }
}

static void buf_trim(NcBuf *b)
{
    size_t start = 0;
    while (start < b->len && nc_is_space((unsigned char)b->data[start])) start++;
    size_t end = b->len;
    while (end > start && nc_is_space((unsigned char)b->data[end - 1])) end--;
    if (start > 0) memmove(b->data, b->data + start, end - start);
    b->len = end - start;
    if (b->data) b->data[b->len] = '\0';
}

static void collect_text(HNode *n, NcBuf *out)
{
    while (n) {
        if (n->is_text) {
            if (n->text) nc_buf_puts(out, n->text);
        } else if (n->tag && (nc_strieq(n->tag, "script") || nc_strieq(n->tag, "style"))) {
            /* skip */
        } else {
            collect_text(n->children, out);
        }
        n = n->next;
    }
}

static int is_block_tag(const char *tag)
{
    static const char *blocks[] = {
        "html", "body", "div", "section", "article", "main", "header", "footer",
        "nav", "aside", "p", "h1", "h2", "h3", "h4", "h5", "h6", "ul", "ol",
        "blockquote", "pre", "hr", "table", "thead", "tbody", "tfoot", "tr",
        "td", "th", "dl", "dt", "dd", "figure", "figcaption", "form",
        "fieldset", "address", "details", "summary", "head", "title", "meta",
        "link", "script", "style", "li", NULL
    };
    int i;
    for (i = 0; blocks[i]; i++) {
        if (nc_strieq(tag, blocks[i])) return 1;
    }
    return 0;
}

static void conv_inlines(HNode *n, NcBuf *out, int depth);

static void conv_inline_node(HNode *n, NcBuf *out, int depth)
{
    if (!n || n->is_text) {
        if (n && n->text) append_collapsed(out, n->text);
        return;
    }
    const char *tag = n->tag;
    if (nc_strieq(tag, "script") || nc_strieq(tag, "style") ||
        nc_strieq(tag, "head") || nc_strieq(tag, "title") ||
        nc_strieq(tag, "meta") || nc_strieq(tag, "link")) {
        return;
    }
    if (nc_strieq(tag, "br")) {
        nc_buf_puts(out, "{br}");
        return;
    }
    if (nc_strieq(tag, "img")) {
        const char *src = h_attr(n, "src");
        const char *alt = h_attr(n, "alt");
        if (src && src[0]) {
            nc_buf_puts(out, "{img:");
            nomen_text(out, src);
            nc_buf_putc(out, '|');
            if (alt) nomen_text(out, alt);
            nc_buf_putc(out, '}');
        }
        return;
    }
    if (nc_strieq(tag, "a")) {
        const char *href = h_attr(n, "href");
        NcBuf label;
        nc_buf_init(&label);
        conv_inlines(n->children, &label, depth + 1);
        buf_trim(&label);
        if (!href || !href[0]) {
            nc_buf_putn(out, label.data ? label.data : "", label.len);
            nc_buf_free(&label);
            return;
        }
        int external = nc_startswith_ci(href, "http://") || nc_startswith_ci(href, "https://") ||
                       nc_startswith_ci(href, "mailto:");
        nc_buf_puts(out, external ? "{url:" : "{link:");
        nomen_text(out, href);
        nc_buf_putc(out, '|');
        if (label.len) nc_buf_putn(out, label.data, label.len);
        else nomen_text(out, href);
        nc_buf_putc(out, '}');
        nc_buf_free(&label);
        return;
    }
    if (nc_strieq(tag, "b") || nc_strieq(tag, "strong")) {
        nc_buf_puts(out, "{b}"); conv_inlines(n->children, out, depth + 1); nc_buf_puts(out, "{/b}");
        return;
    }
    if (nc_strieq(tag, "i") || nc_strieq(tag, "em")) {
        nc_buf_puts(out, "{i}"); conv_inlines(n->children, out, depth + 1); nc_buf_puts(out, "{/i}");
        return;
    }
    if (nc_strieq(tag, "u")) {
        nc_buf_puts(out, "{u}"); conv_inlines(n->children, out, depth + 1); nc_buf_puts(out, "{/u}");
        return;
    }
    if (nc_strieq(tag, "s") || nc_strieq(tag, "del") || nc_strieq(tag, "strike")) {
        nc_buf_puts(out, "{s}"); conv_inlines(n->children, out, depth + 1); nc_buf_puts(out, "{/s}");
        return;
    }
    if (nc_strieq(tag, "code")) {
        NcBuf code;
        nc_buf_init(&code);
        collect_text(n->children, &code);
        nc_buf_puts(out, "{code}");
        nc_buf_putn(out, code.data ? code.data : "", code.len);
        nc_buf_puts(out, "{/code}");
        nc_buf_free(&code);
        return;
    }
    if (nc_strieq(tag, "sub")) {
        nc_buf_puts(out, "{sub}"); conv_inlines(n->children, out, depth + 1); nc_buf_puts(out, "{/sub}");
        return;
    }
    if (nc_strieq(tag, "sup")) {
        nc_buf_puts(out, "{sup}"); conv_inlines(n->children, out, depth + 1); nc_buf_puts(out, "{/sup}");
        return;
    }
    if (nc_strieq(tag, "mark")) {
        nc_buf_puts(out, "{mark}"); conv_inlines(n->children, out, depth + 1); nc_buf_puts(out, "{/mark}");
        return;
    }
    if (nc_strieq(tag, "small")) {
        nc_buf_puts(out, "{small}"); conv_inlines(n->children, out, depth + 1); nc_buf_puts(out, "{/small}");
        return;
    }
    conv_inlines(n->children, out, depth + 1);
}

static void conv_inlines(HNode *n, NcBuf *out, int depth)
{
    if (depth > 64) return;
    while (n) {
        if (n->is_text) append_collapsed(out, n->text ? n->text : "");
        else conv_inline_node(n, out, depth);
        n = n->next;
    }
}

static void append_block(NcBuf *out, const char *text)
{
    while (out->len && (out->data[out->len - 1] == '\n' || out->data[out->len - 1] == ' ')) out->len--;
    if (out->data) out->data[out->len] = '\0';
    if (out->len) nc_buf_puts(out, "\n\n");
    nc_buf_puts(out, text);
    nc_buf_putc(out, '\n');
}

static void ensure_gap(NcBuf *out)
{
    while (out->len && (out->data[out->len - 1] == '\n' || out->data[out->len - 1] == ' ')) out->len--;
    if (out->data) out->data[out->len] = '\0';
    if (out->len) nc_buf_puts(out, "\n\n");
}

static void conv_blocks(HNode *n, NcBuf *out, int depth, int list_depth);

static void conv_heading(HNode *n, NcBuf *out, int depth)
{
    int level = 2;
    if (n->tag[1] >= '1' && n->tag[1] <= '6') {
        level = n->tag[1] - '0';
        if (level < 2) level = 2;
        if (level > 6) level = 6;
    }
    NcBuf inner;
    nc_buf_init(&inner);
    conv_inlines(n->children, &inner, depth + 1);
    buf_trim(&inner);
    NcBuf block;
    nc_buf_init(&block);
    int i;
    for (i = 0; i < level; i++) nc_buf_putc(&block, ':');
    nc_buf_putc(&block, ' ');
    nc_buf_putn(&block, inner.data ? inner.data : "", inner.len);
    append_block(out, block.data ? block.data : "");
    nc_buf_free(&inner);
    nc_buf_free(&block);
}

static void conv_list(HNode *list, NcBuf *out, int depth)
{
    int ordered = nc_strieq(list->tag, "ol");
    HNode *li = list->children;
    while (li) {
        if (!li->is_text && nc_strieq(li->tag, "li")) {
            NcBuf content;
            nc_buf_init(&content);
            HNode *child = li->children;
            while (child) {
                if (!child->is_text && (nc_strieq(child->tag, "ul") || nc_strieq(child->tag, "ol"))) {
                    child = child->next;
                    continue;
                }
                if (!child->is_text && (nc_strieq(child->tag, "p") || nc_strieq(child->tag, "div"))) {
                    conv_inlines(child->children, &content, depth + 1);
                    nc_buf_putc(&content, ' ');
                } else {
                    conv_inline_node(child, &content, depth + 1);
                }
                child = child->next;
            }
            buf_trim(&content);
            nc_buf_puts(out, "::");
            int i;
            for (i = 0; i < depth; i++) nc_buf_putc(out, ordered ? '#' : '*');
            nc_buf_putc(out, ' ');
            nc_buf_putn(out, content.data ? content.data : "", content.len);
            nc_buf_putc(out, '\n');
            nc_buf_free(&content);

            child = li->children;
            while (child) {
                if (!child->is_text && (nc_strieq(child->tag, "ul") || nc_strieq(child->tag, "ol"))) {
                    conv_list(child, out, depth + 1);
                }
                child = child->next;
            }
        }
        li = li->next;
    }
}

static void conv_table(HNode *table, NcBuf *out, int depth)
{
    HNode *row = table->children;
    while (row) {
        if (!row->is_text && (nc_strieq(row->tag, "thead") || nc_strieq(row->tag, "tbody") ||
                              nc_strieq(row->tag, "tfoot"))) {
            HNode *r = row->children;
            while (r) {
                if (!r->is_text && nc_strieq(r->tag, "tr")) {
                    NcBuf line;
                    nc_buf_init(&line);
                    HNode *cell = r->children;
                    int first = 1;
                    while (cell) {
                        if (!cell->is_text && (nc_strieq(cell->tag, "td") || nc_strieq(cell->tag, "th"))) {
                            NcBuf c;
                            nc_buf_init(&c);
                            conv_inlines(cell->children, &c, depth + 1);
                            buf_trim(&c);
                            if (!first) nc_buf_puts(&line, " | ");
                            first = 0;
                            if (nc_strieq(cell->tag, "th")) nc_buf_puts(&line, "{b}");
                            nc_buf_putn(&line, c.data ? c.data : "", c.len);
                            if (nc_strieq(cell->tag, "th")) nc_buf_puts(&line, "{/b}");
                            nc_buf_free(&c);
                        }
                        cell = cell->next;
                    }
                    append_block(out, line.data ? line.data : "");
                    nc_buf_free(&line);
                }
                r = r->next;
            }
        } else if (!row->is_text && nc_strieq(row->tag, "tr")) {
            NcBuf line;
            nc_buf_init(&line);
            HNode *cell = row->children;
            int first = 1;
            while (cell) {
                if (!cell->is_text && (nc_strieq(cell->tag, "td") || nc_strieq(cell->tag, "th"))) {
                    NcBuf c;
                    nc_buf_init(&c);
                    conv_inlines(cell->children, &c, depth + 1);
                    buf_trim(&c);
                    if (!first) nc_buf_puts(&line, " | ");
                    first = 0;
                    nc_buf_putn(&line, c.data ? c.data : "", c.len);
                    nc_buf_free(&c);
                }
                cell = cell->next;
            }
            append_block(out, line.data ? line.data : "");
            nc_buf_free(&line);
        }
        row = row->next;
    }
}

static void conv_block_node(HNode *n, NcBuf *out, int depth, int list_depth)
{
    const char *tag = n->tag;
    if (nc_strieq(tag, "head") || nc_strieq(tag, "title") || nc_strieq(tag, "meta") ||
        nc_strieq(tag, "link") || nc_strieq(tag, "script") || nc_strieq(tag, "style")) {
        return;
    }
    if (tag[0] == 'h' && tag[1] >= '1' && tag[1] <= '6' && tag[2] == '\0') {
        conv_heading(n, out, depth);
        return;
    }
    if (nc_strieq(tag, "p")) {
        NcBuf inner;
        nc_buf_init(&inner);
        conv_inlines(n->children, &inner, depth + 1);
        buf_trim(&inner);
        if (inner.len) append_block(out, inner.data);
        nc_buf_free(&inner);
        return;
    }
    if (nc_strieq(tag, "ul") || nc_strieq(tag, "ol")) {
        ensure_gap(out);
        conv_list(n, out, 1);
        nc_buf_putc(out, '\n');
        return;
    }
    if (nc_strieq(tag, "blockquote")) {
        NcBuf inner;
        nc_buf_init(&inner);
        conv_blocks(n->children, &inner, depth + 1, list_depth);
        const char *p = inner.data ? inner.data : "";
        NcBuf quoted;
        nc_buf_init(&quoted);
        int at_start = 1;
        while (*p) {
            if (at_start) {
                nc_buf_puts(&quoted, "::> ");
                at_start = 0;
            }
            char c = *p++;
            if (c == '\n') {
                nc_buf_putc(&quoted, '\n');
                at_start = 1;
            } else {
                nc_buf_putc(&quoted, c);
            }
        }
        buf_trim(&quoted);
        append_block(out, quoted.data ? quoted.data : "");
        nc_buf_free(&inner);
        nc_buf_free(&quoted);
        return;
    }
    if (nc_strieq(tag, "pre")) {
        NcBuf code;
        nc_buf_init(&code);
        collect_text(n->children, &code);
        while (code.len && code.data[code.len - 1] == '\n') code.len--;
        if (code.data) code.data[code.len] = '\0';
        const char *lang = NULL;
        HNode *c = n->children;
        while (c) {
            if (!c->is_text && nc_strieq(c->tag, "code")) {
                const char *cls = h_attr(c, "class");
                if (cls && nc_startswith(cls, "language-")) lang = cls + 9;
                break;
            }
            c = c->next;
        }
        NcBuf block;
        nc_buf_init(&block);
        nc_buf_puts(&block, "::code");
        if (lang && lang[0]) {
            nc_buf_putc(&block, ' ');
            while (*lang && *lang != ' ' && *lang != '\t') {
                nc_buf_putc(&block, *lang);
                lang++;
            }
        }
        nc_buf_putc(&block, '\n');
        nc_buf_putn(&block, code.data ? code.data : "", code.len);
        nc_buf_putc(&block, '\n');
        nc_buf_puts(&block, "::end");
        append_block(out, block.data ? block.data : "");
        nc_buf_free(&code);
        nc_buf_free(&block);
        return;
    }
    if (nc_strieq(tag, "hr")) {
        append_block(out, "::---");
        return;
    }
    if (nc_strieq(tag, "table")) {
        conv_table(n, out, depth);
        nc_buf_putc(out, '\n');
        return;
    }
    if (nc_strieq(tag, "dl")) {
        HNode *c = n->children;
        while (c) {
            if (!c->is_text && nc_strieq(c->tag, "dt")) {
                NcBuf t;
                nc_buf_init(&t);
                conv_inlines(c->children, &t, depth + 1);
                buf_trim(&t);
                NcBuf line;
                nc_buf_init(&line);
                nc_buf_puts(&line, "{b}");
                nc_buf_putn(&line, t.data ? t.data : "", t.len);
                nc_buf_puts(&line, "{/b}");
                append_block(out, line.data ? line.data : "");
                nc_buf_free(&t);
                nc_buf_free(&line);
            } else if (!c->is_text && nc_strieq(c->tag, "dd")) {
                NcBuf t;
                nc_buf_init(&t);
                conv_inlines(c->children, &t, depth + 1);
                buf_trim(&t);
                if (t.len) append_block(out, t.data);
                nc_buf_free(&t);
            }
            c = c->next;
        }
        return;
    }
    if (nc_strieq(tag, "br")) {
        append_block(out, "{br}");
        return;
    }
    conv_blocks(n->children, out, depth + 1, list_depth);
}

static void conv_blocks(HNode *n, NcBuf *out, int depth, int list_depth)
{
    NcBuf run;
    nc_buf_init(&run);
    while (n) {
        if (n->is_text) {
            append_collapsed(&run, n->text ? n->text : "");
        } else if (!is_block_tag(n->tag)) {
            conv_inline_node(n, &run, depth + 1);
        } else {
            buf_trim(&run);
            if (run.len) {
                append_block(out, run.data);
                run.len = 0;
                if (run.data) run.data[0] = '\0';
            }
            conv_block_node(n, out, depth + 1, list_depth);
        }
        n = n->next;
    }
    buf_trim(&run);
    if (run.len) append_block(out, run.data);
    nc_buf_free(&run);
}

char *nc_from_html(NcArena *a, const char *src, size_t len)
{
    while (len >= 3 && (unsigned char)src[0] == 0xEF &&
           (unsigned char)src[1] == 0xBB && (unsigned char)src[2] == 0xBF) {
        src += 3;
        len -= 3;
    }

    HNode *root = parse_html(a, src, len);
    HNode *body = NULL;
    HNode *n = root->children;
    while (n) {
        if (!n->is_text && nc_strieq(n->tag, "body")) {
            body = n;
            break;
        }
        n = n->next;
    }

    NcBuf out;
    nc_buf_init(&out);
    if (body) conv_blocks(body->children, &out, 0, 0);
    else conv_blocks(root->children, &out, 0, 0);

    while (out.len && (out.data[out.len - 1] == '\n' || out.data[out.len - 1] == ' ')) out.len--;
    if (out.data) out.data[out.len] = '\0';
    nc_buf_putc(&out, '\n');

    char *result = nc_arena_strdup(a, out.data ? out.data : "");
    nc_buf_free(&out);
    return result;
}
