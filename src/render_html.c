/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#include "render.h"
#include "version.h"

#include <stdlib.h>
#include <string.h>

typedef struct HtmlAnchors {
    char **items;
    int count;
    int cap;
} HtmlAnchors;

typedef struct HtmlCtx {
    NcParser *p;
    int depth;
    HtmlAnchors *anchors;
} HtmlCtx;

static void render_blocks(HtmlCtx *ctx, NcBlock *b, NcBuf *out);
static void render_inlines(HtmlCtx *ctx, NcInline *n, NcBuf *out);

static void literal_template(NcInline *n, NcBuf *out)
{
    nc_buf_puts(out, "{{");
    nc_buf_puts(out, n->text ? n->text : "");
    NcArg *a = n->args.head;
    while (a) {
        nc_buf_putc(out, '|');
        if (a->key) {
            nc_buf_puts(out, a->key);
            nc_buf_putc(out, '=');
        }
        nc_buf_puts(out, a->value ? a->value : "");
        a = a->next;
    }
    nc_buf_puts(out, "}}");
}

static void render_expansion(HtmlCtx *ctx, NcExpansion *ex, NcBuf *out, int text_as_block)
{
    if (ex->kind == NC_EXPAND_DOC) {
        HtmlCtx sub;
        sub.p = ctx->p;
        sub.depth = ctx->depth + 1;
        sub.anchors = ctx->anchors;
        render_blocks(&sub, ex->doc->blocks, out);
    } else if (ex->kind == NC_EXPAND_HTML) {
        nc_buf_puts(out, ex->text ? ex->text : "");
    } else if (ex->kind == NC_EXPAND_TEXT) {
        if (text_as_block) {
            nc_buf_puts(out, "<p>");
            const char *s = ex->text ? ex->text : "";
            while (*s) {
                if (*s == '\n') nc_buf_puts(out, "<br>");
                else if (*s == '\r') { }
                else {
                    char c = *s;
                    nc_escape_html(out, &c, 1);
                }
                s++;
            }
            nc_buf_puts(out, "</p>");
        } else {
            const char *s = ex->text ? ex->text : "";
            while (*s) {
                if (*s == '\n') nc_buf_puts(out, "<br>");
                else if (*s != '\r') {
                    char c = *s;
                    nc_escape_html(out, &c, 1);
                }
                s++;
            }
        }
    }
}

static void render_template(HtmlCtx *ctx, NcInline *n, NcBuf *out)
{
    if (ctx->depth >= ctx->p->cfg->template_depth) {
        nc_diag_error(ctx->p, n->line, n->col, "template recursion limit reached at '%s'", n->text);
        literal_template(n, out);
        return;
    }
    NcExpansion ex;
    if (!nc_expand_template(ctx->p, n, &ex)) {
        literal_template(n, out);
        return;
    }
    render_expansion(ctx, &ex, out, 0);
}

static void render_module_inline(HtmlCtx *ctx, NcInline *n, NcBuf *out)
{
    NcExpansion ex;
    if (!nc_expand_module(ctx->p, n->text, n->match, n->trigger_text, &n->args,
                          n->line, n->col, &ex)) {
        nc_buf_puts(out, "<span class=\"nc-error\">{{#");
        nc_buf_puts(out, n->text ? n->text : "");
        nc_buf_puts(out, "}}</span>");
        return;
    }
    render_expansion(ctx, &ex, out, 0);
}

static void render_text(NcBuf *out, const char *s)
{
    if (!s) return;
    while (*s) {
        if (*s == '\n') nc_buf_putc(out, ' ');
        else {
            char c = *s;
            nc_escape_html_text(out, &c, 1);
        }
        s++;
    }
}

/* A red link keeps its target as the href, like MediaWiki, with a marker so
   tools can tell it apart from a resolved link. Targets that look
   protocol-relative (/\\, //, \\) get only the marker: attaching the target
   would make the link point at an external host. */
static char *red_link_href(NcArena *a, const char *target)
{
    if (!target || !*target || target[0] == '/' || target[0] == '\\') {
        return nc_arena_strdup(a, "?nc-redlink=1");
    }
    const char *hash = strchr(target, '#');
    if (hash) {
        return nc_arena_printf(a, "%.*s?nc-redlink=1%s",
                               (int)(hash - target), target, hash);
    }
    return nc_arena_printf(a, "%s%s%s", target,
                           strchr(target, '?') ? "&" : "?", "nc-redlink=1");
}

static void render_link(HtmlCtx *ctx, NcInline *n, NcBuf *out)
{
    const char *target = n->text ? n->text : "";
    const char *mapped = NULL;
    char *href = NULL;
    if (nc_link_lookup(ctx->p->cfg, target, &mapped)) {
        href = (char *)mapped;
    } else if (nc_startswith(target, "plugin:")) {
        href = nc_arena_printf(ctx->p->arena, "/special/plugins#plugin-%s", target + 7);
    } else if ((target[0] == '/' && target[1] != '/') || target[0] == '#' || target[0] == '?') {
        href = (char *)target;
    }
    if (!href) {
        nc_buf_puts(out, "<a href=\"");
        nc_escape_html_attr(out, red_link_href(ctx->p->arena, target));
        nc_buf_puts(out, "\" class=\"nc-redlink\">");
        render_inlines(ctx, n->children, out);
        nc_buf_puts(out, "</a>");
        return;
    }
    nc_buf_puts(out, "<a href=\"");
    nc_escape_html_attr(out, href);
    nc_buf_puts(out, "\" class=\"nc-internal\">");
    render_inlines(ctx, n->children, out);
    nc_buf_puts(out, "</a>");
}

static void render_inline(HtmlCtx *ctx, NcInline *n, NcBuf *out)
{
    switch (n->type) {
    case NC_INLINE_TEXT:
        render_text(out, n->text);
        break;
    case NC_INLINE_STRONG: nc_buf_puts(out, "<strong>"); render_inlines(ctx, n->children, out); nc_buf_puts(out, "</strong>"); break;
    case NC_INLINE_EM: nc_buf_puts(out, "<em>"); render_inlines(ctx, n->children, out); nc_buf_puts(out, "</em>"); break;
    case NC_INLINE_U: nc_buf_puts(out, "<u>"); render_inlines(ctx, n->children, out); nc_buf_puts(out, "</u>"); break;
    case NC_INLINE_DEL: nc_buf_puts(out, "<del>"); render_inlines(ctx, n->children, out); nc_buf_puts(out, "</del>"); break;
    case NC_INLINE_SUB: nc_buf_puts(out, "<sub>"); render_inlines(ctx, n->children, out); nc_buf_puts(out, "</sub>"); break;
    case NC_INLINE_SUP: nc_buf_puts(out, "<sup>"); render_inlines(ctx, n->children, out); nc_buf_puts(out, "</sup>"); break;
    case NC_INLINE_MARK: nc_buf_puts(out, "<mark>"); render_inlines(ctx, n->children, out); nc_buf_puts(out, "</mark>"); break;
    case NC_INLINE_SMALL: nc_buf_puts(out, "<small>"); render_inlines(ctx, n->children, out); nc_buf_puts(out, "</small>"); break;
    case NC_INLINE_CODE:
        nc_buf_puts(out, "<code>");
        nc_escape_html_text(out, n->text ? n->text : "", strlen(n->text ? n->text : ""));
        nc_buf_puts(out, "</code>");
        break;
    case NC_INLINE_LINK:
        render_link(ctx, n, out);
        break;
    case NC_INLINE_URL:
        nc_buf_puts(out, "<a href=\"");
        nc_escape_html_attr(out, n->text ? n->text : "");
        nc_buf_puts(out, "\" rel=\"noopener\">");
        render_inlines(ctx, n->children, out);
        nc_buf_puts(out, "</a>");
        break;
    case NC_INLINE_IMAGE:
        nc_buf_puts(out, "<img src=\"");
        nc_escape_html_attr(out, n->text ? n->text : "");
        nc_buf_puts(out, "\" alt=\"");
        nc_escape_html_attr(out, n->alt ? n->alt : "");
        nc_buf_puts(out, "\">");
        break;
    case NC_INLINE_BR:
        nc_buf_puts(out, "<br>");
        break;
    case NC_INLINE_RAW:
        nc_buf_puts(out, n->text ? n->text : "");
        break;
    case NC_INLINE_TEMPLATE:
        render_template(ctx, n, out);
        break;
    case NC_INLINE_MODULE:
        render_module_inline(ctx, n, out);
        break;
    }
}

static void render_inlines(HtmlCtx *ctx, NcInline *n, NcBuf *out)
{
    while (n) {
        render_inline(ctx, n, out);
        n = n->next;
    }
}

static int only_whitespace(const char *s)
{
    if (!s) return 1;
    while (*s) {
        if (!nc_is_space((unsigned char)*s)) return 0;
        s++;
    }
    return 1;
}

static NcInline *single_embedded(NcInline *inl)
{
    NcInline *found = NULL;
    while (inl) {
        if (inl->type == NC_INLINE_TEXT) {
            if (!only_whitespace(inl->text)) return NULL;
        } else if (inl->type == NC_INLINE_TEMPLATE || inl->type == NC_INLINE_MODULE) {
            if (found) return NULL;
            found = inl;
        } else {
            return NULL;
        }
        inl = inl->next;
    }
    return found;
}

static void render_paragraph(HtmlCtx *ctx, NcBlock *b, NcBuf *out)
{
    NcInline *embedded = single_embedded(b->inlines);
    if (embedded) {
        if (embedded->type == NC_INLINE_TEMPLATE) {
            if (ctx->depth >= ctx->p->cfg->template_depth) {
                nc_diag_error(ctx->p, embedded->line, embedded->col,
                              "template recursion limit reached at '%s'", embedded->text);
                nc_buf_puts(out, "<p>");
                literal_template(embedded, out);
                nc_buf_puts(out, "</p>");
                return;
            }
            NcExpansion ex;
            if (nc_expand_template(ctx->p, embedded, &ex)) {
                render_expansion(ctx, &ex, out, 1);
                return;
            }
        } else {
            NcExpansion ex;
            if (nc_expand_module(ctx->p, embedded->text, embedded->match, embedded->trigger_text,
                                 &embedded->args, embedded->line, embedded->col, &ex)) {
                render_expansion(ctx, &ex, out, 1);
                return;
            }
        }
    }
    nc_buf_puts(out, "<p>");
    render_inlines(ctx, b->inlines, out);
    nc_buf_puts(out, "</p>");
}

static void render_list(HtmlCtx *ctx, NcBlock *b, NcBuf *out)
{
    const char *tag = b->ordered ? "ol" : "ul";
    nc_buf_printf(out, "<%s>", tag);
    NcListItem *it = b->items;
    while (it) {
        nc_buf_puts(out, "<li>");
        render_inlines(ctx, it->content, out);
        if (it->children) render_blocks(ctx, it->children, out);
        nc_buf_puts(out, "</li>");
        it = it->next;
    }
    nc_buf_printf(out, "</%s>", tag);
}

static void plain_inlines(NcInline *node, NcBuf *out)
{
    while (node) {
        switch (node->type) {
        case NC_INLINE_TEXT:
        case NC_INLINE_CODE:
            if (node->text) nc_buf_puts(out, node->text);
            break;
        case NC_INLINE_IMAGE:
            if (node->alt) nc_buf_puts(out, node->alt);
            break;
        case NC_INLINE_BR:
            nc_buf_putc(out, ' ');
            break;
        case NC_INLINE_RAW: {
            const char *p = node->text;
            int in_tag = 0;
            while (p && *p) {
                if (*p == '<') in_tag = 1;
                else if (*p == '>') in_tag = 0;
                else if (!in_tag) nc_buf_putc(out, *p);
                p++;
            }
            break;
        }
        case NC_INLINE_TEMPLATE:
        case NC_INLINE_MODULE:
            break;
        default:
            plain_inlines(node->children, out);
            break;
        }
        node = node->next;
    }
}

static char *anchor_slug(NcArena *arena, const char *text)
{
    NcBuf out;
    nc_buf_init(&out);
    int pending_dash = 0;

    const unsigned char *p = (const unsigned char *)text;
    while (*p) {
        unsigned char c = *p;
        if (c >= 0x80) {
            if (pending_dash && out.len) nc_buf_putc(&out, '-');
            pending_dash = 0;
            nc_buf_putc(&out, (char)c);
        } else if (c >= 'A' && c <= 'Z') {
            if (pending_dash && out.len) nc_buf_putc(&out, '-');
            pending_dash = 0;
            nc_buf_putc(&out, (char)(c - 'A' + 'a'));
        } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            if (pending_dash && out.len) nc_buf_putc(&out, '-');
            pending_dash = 0;
            nc_buf_putc(&out, (char)c);
        } else if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '_' || c == '-') {
            pending_dash = 1;
        }
        p++;
    }

    char *result = nc_arena_strdup(arena, out.len ? out.data : "section");
    nc_buf_free(&out);

    return result;
}

static int anchors_has(HtmlAnchors *anchors, const char *id)
{
    int i;
    for (i = 0; i < anchors->count; i++) {
        if (strcmp(anchors->items[i], id) == 0) return 1;
    }
    return 0;
}

static void anchors_add(HtmlAnchors *anchors, char *id)
{
    if (anchors->count == anchors->cap) {
        anchors->cap = anchors->cap ? anchors->cap * 2 : 8;
        anchors->items = (char **)nc_xrealloc(anchors->items, sizeof(char *) * (size_t)anchors->cap);
    }
    anchors->items[anchors->count++] = id;
}

static char *anchor_unique(HtmlCtx *ctx, NcInline *inlines)
{
    NcBuf plain;
    nc_buf_init(&plain);
    plain_inlines(inlines, &plain);

    char *base = anchor_slug(ctx->p->arena, plain.data ? plain.data : "");
    char *id = base;
    int index = 0;
    while (anchors_has(ctx->anchors, id)) {
        index++;
        id = nc_arena_printf(ctx->p->arena, "%s-%d", base, index);
    }
    anchors_add(ctx->anchors, id);
    nc_buf_free(&plain);

    return id;
}

static void table_align_attr(NcBlock *block, int column, NcBuf *out)
{
    if (!block->align || column >= block->align_count) return;

    const char *align = NULL;
    if (block->align[column] == 1) align = "left";
    else if (block->align[column] == 2) align = "center";
    else if (block->align[column] == 3) align = "right";
    if (align) nc_buf_printf(out, " style=\"text-align:%s\"", align);
}

static void render_table(HtmlCtx *ctx, NcBlock *block, NcBuf *out)
{
    if (!block->rows) return;

    nc_buf_puts(out, "<div class=\"nc-table\"><table><thead><tr>");
    NcTableRow *row = block->rows;
    int column = 0;
    NcTableCell *cell;
    for (cell = row->cells; cell; cell = cell->next) {
        nc_buf_puts(out, "<th");
        table_align_attr(block, column, out);
        nc_buf_putc(out, '>');
        render_inlines(ctx, cell->content, out);
        nc_buf_puts(out, "</th>");
        column++;
    }
    nc_buf_puts(out, "</tr></thead><tbody>");

    for (row = row->next; row; row = row->next) {
        nc_buf_puts(out, "<tr>");
        column = 0;
        for (cell = row->cells; cell; cell = cell->next) {
            nc_buf_puts(out, "<td");
            table_align_attr(block, column, out);
            nc_buf_putc(out, '>');
            render_inlines(ctx, cell->content, out);
            nc_buf_puts(out, "</td>");
            column++;
        }
        nc_buf_puts(out, "</tr>");
    }

    nc_buf_puts(out, "</tbody></table></div>");
}

static void render_block(HtmlCtx *ctx, NcBlock *b, NcBuf *out)
{
    switch (b->type) {
    case NC_BLOCK_PARAGRAPH:
        render_paragraph(ctx, b, out);
        break;
    case NC_BLOCK_HEADING: {
        char *id = anchor_unique(ctx, b->inlines);
        nc_buf_printf(out, "<h%d id=\"", b->level);
        nc_escape_html_attr(out, id);
        nc_buf_puts(out, "\">");
        render_inlines(ctx, b->inlines, out);
        nc_buf_printf(out, "</h%d>", b->level);
        break;
    }
    case NC_BLOCK_LIST:
        render_list(ctx, b, out);
        break;
    case NC_BLOCK_QUOTE:
        nc_buf_puts(out, "<blockquote>");
        render_blocks(ctx, b->children, out);
        nc_buf_puts(out, "</blockquote>");
        break;
    case NC_BLOCK_HR:
        nc_buf_puts(out, "<hr>");
        break;
    case NC_BLOCK_CODE:
        nc_buf_puts(out, "<pre><code");
        if (b->lang && b->lang[0]) {
            nc_buf_puts(out, " class=\"language-");
            nc_escape_html_attr(out, b->lang);
            nc_buf_puts(out, "\"");
        }
        nc_buf_puts(out, ">");
        nc_escape_html_text(out, b->code ? b->code : "", strlen(b->code ? b->code : ""));
        nc_buf_puts(out, "</code></pre>");
        break;
    case NC_BLOCK_TABLE:
        render_table(ctx, b, out);
        break;
    case NC_BLOCK_HTML:
        if (b->html && b->html[0]) {
            if (b->html_safe || ctx->p->cfg->allow_html) {
                nc_buf_puts(out, "<div class=\"nc-html\">");
                nc_buf_puts(out, b->html);
                nc_buf_puts(out, "</div>");
            } else {
                nc_buf_puts(out, "<pre><code>");
                nc_escape_html_text(out, b->html, strlen(b->html));
                nc_buf_puts(out, "</code></pre>");
            }
        }
        break;
    case NC_BLOCK_DIRECTIVE:
        break;
    case NC_BLOCK_MODULE: {
        NcExpansion ex;
        if (nc_expand_module_block(ctx->p, b, &ex)) {
            render_expansion(ctx, &ex, out, 1);
        } else {
            nc_buf_puts(out, "<div class=\"nc-error\">module failed: ");
            nc_escape_html_attr(out, b->name ? b->name : "");
            nc_buf_puts(out, "</div>");
        }
        break;
    }
    }
}

static void render_blocks(HtmlCtx *ctx, NcBlock *b, NcBuf *out)
{
    while (b) {
        render_block(ctx, b, out);
        if (b->next) nc_buf_putc(out, '\n');
        b = b->next;
    }
}

static const char *nc_default_css(void)
{
    return
        "body{margin:0;background:#f5f6f8;color:#1f2328;font:16px/1.65 -apple-system,"
        "BlinkMacSystemFont,\"Segoe UI\",\"Microsoft YaHei\",sans-serif}"
        ".nomencode{max-width:760px;margin:0 auto;padding:40px 24px;background:#fff;"
        "border-left:1px solid #e5e7eb;border-right:1px solid #e5e7eb;min-height:100vh;"
        "box-sizing:border-box}"
        ".nomencode h2,.nomencode h3,.nomencode h4,.nomencode h5,.nomencode h6"
        "{line-height:1.3;margin:1.4em 0 .5em}"
        ".nomencode p{margin:.8em 0}"
        ".nomencode blockquote{margin:1em 0;padding:.2em 1em;border-left:3px solid #d0d7de;color:#57606a}"
        ".nomencode pre{overflow:auto;padding:12px 14px;background:#f6f8fa;border:1px solid #e5e7eb;"
        "border-radius:6px}"
        ".nomencode code{font-family:ui-monospace,SFMono-Regular,Consolas,monospace;font-size:.92em}"
        ".nomencode :not(pre)>code{background:#f0f2f4;padding:.1em .35em;border-radius:4px}"
        ".nomencode img{max-width:100%;height:auto}"
        ".nomencode hr{border:0;border-top:1px solid #e5e7eb;margin:1.6em 0}"
        ".nomencode .nc-redlink{color:#b42318}"
        ".nomencode .nc-error{color:#b42318;font-size:14px}"
        "@media(max-width:800px){.nomencode{border:0;padding:24px 16px}}";
}

static void html_meta(NcBuf *out, const char *attr, const char *key, const char *value)
{
    if (!value || !value[0]) return;
    nc_buf_puts(out, "<meta ");
    nc_buf_puts(out, attr);
    nc_buf_puts(out, "=\"");
    nc_escape_html_attr(out, key);
    nc_buf_puts(out, "\" content=\"");
    nc_escape_html_attr(out, value);
    nc_buf_puts(out, "\">\n");
}

char *nc_render_html(NcParser *p, NcDoc *doc, int standalone)
{
    p->template_expansions = 0;
    p->template_bytes = 0;
    p->current_title = doc->title ? doc->title : p->cfg->site_title;
    NcBuf body;
    nc_buf_init(&body);
    HtmlAnchors anchors;
    anchors.items = NULL;
    anchors.count = 0;
    anchors.cap = 0;
    HtmlCtx ctx;
    ctx.p = p;
    ctx.depth = 0;
    ctx.anchors = &anchors;
    render_blocks(&ctx, doc->blocks, &body);
    free(anchors.items);

    if (!standalone) return nc_buf_take(&body);

    const char *title = p->current_title ? p->current_title : "NomenCode";
    NcBuf out;
    nc_buf_init(&out);
    nc_buf_puts(&out, "<!doctype html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n");
    nc_buf_puts(&out, "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n");
    html_meta(&out, "name", "generator", "NomenCode " NC_VERSION);
    html_meta(&out, "name", "nomencode_version", NC_VERSION);
    html_meta(&out, "name", "nomencode_edition", NC_EDITION);
    html_meta(&out, "name", "nomencode_language", NC_LANGUAGE_VERSION);
    nc_buf_puts(&out, "<meta name=\"color-scheme\" content=\"light\">\n");
    html_meta(&out, "name", "description", doc->description);
    html_meta(&out, "property", "og:site_name", p->cfg->site_title);
    html_meta(&out, "property", "og:title", title);
    html_meta(&out, "property", "og:description", doc->description);
    nc_buf_puts(&out, "<meta property=\"og:type\" content=\"article\">\n");
    if (p->path && p->path[0] && !nc_streq(p->path, "-")) {
        html_meta(&out, "name", "nomencode_document", nc_basename(p->path));
    }
    if (doc->redirect && doc->redirect[0]) {
        nc_buf_puts(&out, "<meta http-equiv=\"refresh\" content=\"0; url=");
        nc_escape_html_attr(&out, doc->redirect);
        nc_buf_puts(&out, "\">\n");
    }
    nc_buf_puts(&out, "<title>");
    nc_escape_html_text(&out, title, strlen(title));
    nc_buf_puts(&out, "</title>\n<style>");
    nc_buf_puts(&out, nc_default_css());
    nc_buf_puts(&out, "</style>\n</head>\n<body>\n<main class=\"nomencode\">\n");
    nc_buf_putn(&out, body.data ? body.data : "", body.len);
    nc_buf_puts(&out, "\n</main>\n</body>\n</html>\n");
    nc_buf_free(&body);
    return nc_buf_take(&out);
}
