/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#include "render.h"

#include <stdlib.h>
#include <string.h>

typedef struct MdCtx {
    NcParser *p;
    int depth;
} MdCtx;

static void md_blocks(MdCtx *ctx, NcBlock *b, NcBuf *out);

static void md_text(NcBuf *out, const char *s)
{
    if (!s) return;
    while (*s) {
        char c = *s;
        if (c == '\n' || c == '\r') {
            nc_buf_putc(out, ' ');
        } else if (c == '\\' || c == '`' || c == '*' || c == '_' ||
                   c == '[' || c == ']' || c == '<' || c == '>') {
            nc_buf_putc(out, '\\');
            nc_buf_putc(out, c);
        } else {
            nc_buf_putc(out, c);
        }
        s++;
    }
}

static void md_block_begin(NcBuf *out)
{
    while (out->len && (out->data[out->len - 1] == '\n' || out->data[out->len - 1] == ' ')) {
        out->len--;
    }
    if (out->data) out->data[out->len] = '\0';
    if (out->len) nc_buf_puts(out, "\n\n");
}

static void literal_template_md(NcInline *n, NcBuf *out)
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

static void md_inlines(MdCtx *ctx, NcInline *n, NcBuf *out);

static void md_expansion(MdCtx *ctx, NcExpansion *ex, NcBuf *out)
{
    if (ex->kind == NC_EXPAND_DOC) {
        MdCtx sub;
        sub.p = ctx->p;
        sub.depth = ctx->depth + 1;
        md_blocks(&sub, ex->doc->blocks, out);
    } else if (ex->kind == NC_EXPAND_HTML) {
        nc_buf_puts(out, ex->text ? ex->text : "");
    } else if (ex->kind == NC_EXPAND_TEXT) {
        md_text(out, ex->text ? ex->text : "");
    }
}

static void md_inline(MdCtx *ctx, NcInline *n, NcBuf *out)
{
    switch (n->type) {
    case NC_INLINE_TEXT:
        md_text(out, n->text);
        break;
    case NC_INLINE_STRONG:
        nc_buf_puts(out, "**");
        md_inlines(ctx, n->children, out);
        nc_buf_puts(out, "**");
        break;
    case NC_INLINE_EM:
        nc_buf_putc(out, '*');
        md_inlines(ctx, n->children, out);
        nc_buf_putc(out, '*');
        break;
    case NC_INLINE_U:
        nc_buf_puts(out, "<u>");
        md_inlines(ctx, n->children, out);
        nc_buf_puts(out, "</u>");
        break;
    case NC_INLINE_DEL:
        nc_buf_puts(out, "~~");
        md_inlines(ctx, n->children, out);
        nc_buf_puts(out, "~~");
        break;
    case NC_INLINE_SUB:
        nc_buf_puts(out, "<sub>");
        md_inlines(ctx, n->children, out);
        nc_buf_puts(out, "</sub>");
        break;
    case NC_INLINE_SUP:
        nc_buf_puts(out, "<sup>");
        md_inlines(ctx, n->children, out);
        nc_buf_puts(out, "</sup>");
        break;
    case NC_INLINE_MARK:
        nc_buf_puts(out, "<mark>");
        md_inlines(ctx, n->children, out);
        nc_buf_puts(out, "</mark>");
        break;
    case NC_INLINE_SMALL:
        nc_buf_puts(out, "<small>");
        md_inlines(ctx, n->children, out);
        nc_buf_puts(out, "</small>");
        break;
    case NC_INLINE_CODE: {
        const char *code = n->text ? n->text : "";
        size_t max_run = 0, run = 0;
        const char *p = code;
        while (*p) {
            if (*p == '`') {
                run++;
                if (run > max_run) max_run = run;
            } else {
                run = 0;
            }
            p++;
        }
        size_t fence = max_run + 1;
        if (fence < 1) fence = 1;
        size_t i;
        for (i = 0; i < fence; i++) nc_buf_putc(out, '`');
        nc_buf_puts(out, code);
        for (i = 0; i < fence; i++) nc_buf_putc(out, '`');
        break;
    }
    case NC_INLINE_LINK:
        nc_buf_putc(out, '[');
        md_inlines(ctx, n->children, out);
        nc_buf_puts(out, "](");
        if (strpbrk(n->text ? n->text : "", " ()<>")) {
            nc_buf_putc(out, '<');
            nc_buf_puts(out, n->text ? n->text : "");
            nc_buf_putc(out, '>');
        } else {
            nc_buf_puts(out, n->text ? n->text : "");
        }
        nc_buf_putc(out, ')');
        break;
    case NC_INLINE_URL:
        nc_buf_putc(out, '[');
        md_inlines(ctx, n->children, out);
        nc_buf_puts(out, "](");
        if (strpbrk(n->text ? n->text : "", " ()<>")) {
            nc_buf_putc(out, '<');
            nc_buf_puts(out, n->text ? n->text : "");
            nc_buf_putc(out, '>');
        } else {
            nc_buf_puts(out, n->text ? n->text : "");
        }
        nc_buf_putc(out, ')');
        break;
    case NC_INLINE_IMAGE:
        nc_buf_puts(out, "![");
        nc_buf_puts(out, n->alt ? n->alt : "");
        nc_buf_puts(out, "](");
        nc_buf_puts(out, n->text ? n->text : "");
        nc_buf_putc(out, ')');
        break;
    case NC_INLINE_BR:
        nc_buf_puts(out, "<br>");
        break;
    case NC_INLINE_RAW:
        nc_buf_puts(out, n->text ? n->text : "");
        break;
    case NC_INLINE_TEMPLATE: {
        if (ctx->depth >= ctx->p->cfg->template_depth) {
            nc_diag_error(ctx->p, n->line, n->col, "template recursion limit reached at '%s'", n->text);
            literal_template_md(n, out);
            break;
        }
        NcExpansion ex;
        if (nc_expand_template(ctx->p, n, &ex)) md_expansion(ctx, &ex, out);
        else literal_template_md(n, out);
        break;
    }
    case NC_INLINE_MODULE: {
        NcExpansion ex;
        if (nc_expand_module(ctx->p, n->text, n->match, n->trigger_text, &n->args,
                             n->line, n->col, &ex)) {
            md_expansion(ctx, &ex, out);
        } else {
            nc_buf_puts(out, "{{#");
            nc_buf_puts(out, n->text ? n->text : "");
            nc_buf_puts(out, "}}");
        }
        break;
    }
    }
}

static void md_inlines(MdCtx *ctx, NcInline *n, NcBuf *out)
{
    while (n) {
        md_inline(ctx, n, out);
        n = n->next;
    }
}

static void md_table_cell(MdCtx *ctx, NcInline *inlines, NcBuf *out)
{
    NcBuf cell;
    nc_buf_init(&cell);
    md_inlines(ctx, inlines, &cell);

    const char *p = cell.data ? cell.data : "";
    while (*p) {
        if (*p == '|') {
            nc_buf_puts(out, "\\|");
        } else {
            nc_buf_putc(out, *p);
        }
        p++;
    }
    nc_buf_free(&cell);
}

static int only_space(const char *s)
{
    if (!s) return 1;
    while (*s) {
        if (!nc_is_space((unsigned char)*s)) return 0;
        s++;
    }
    return 1;
}

static NcInline *single_embedded(NcInline *n)
{
    NcInline *found = NULL;
    while (n) {
        if (n->type == NC_INLINE_TEXT) {
            if (!only_space(n->text)) return NULL;
        } else if (n->type == NC_INLINE_TEMPLATE || n->type == NC_INLINE_MODULE) {
            if (found) return NULL;
            found = n;
        } else {
            return NULL;
        }
        n = n->next;
    }
    return found;
}

static void md_list(MdCtx *ctx, NcBlock *list, NcBuf *out, int level)
{
    NcListItem *it = list->items;
    int first = 1;
    while (it) {
        if (!first) nc_buf_putc(out, '\n');
        first = 0;
        int i;
        for (i = 0; i < level; i++) nc_buf_puts(out, "  ");
        nc_buf_puts(out, list->ordered ? "1. " : "- ");
        md_inlines(ctx, it->content, out);
        NcBlock *child = it->children;
        while (child) {
            nc_buf_putc(out, '\n');
            md_list(ctx, child, out, level + 1);
            child = child->next;
        }
        it = it->next;
    }
}

static void md_blocks(MdCtx *ctx, NcBlock *b, NcBuf *out)
{
    while (b) {
        switch (b->type) {
        case NC_BLOCK_PARAGRAPH: {
            NcInline *embedded = single_embedded(b->inlines);
            if (embedded && embedded->type == NC_INLINE_TEMPLATE) {
                if (ctx->depth >= ctx->p->cfg->template_depth) {
                    nc_diag_error(ctx->p, embedded->line, embedded->col,
                                  "template recursion limit reached at '%s'", embedded->text);
                    md_block_begin(out);
                    literal_template_md(embedded, out);
                    break;
                }
                NcExpansion ex;
                if (nc_expand_template(ctx->p, embedded, &ex)) {
                    md_block_begin(out);
                    md_expansion(ctx, &ex, out);
                    break;
                }
            } else if (embedded && embedded->type == NC_INLINE_MODULE) {
                NcExpansion ex;
                if (nc_expand_module(ctx->p, embedded->text, embedded->match,
                                     embedded->trigger_text, &embedded->args,
                                     embedded->line, embedded->col, &ex)) {
                    md_block_begin(out);
                    md_expansion(ctx, &ex, out);
                    break;
                }
            }
            md_block_begin(out);
            md_inlines(ctx, b->inlines, out);
            break;
        }
        case NC_BLOCK_HEADING: {
            md_block_begin(out);
            int i;
            for (i = 0; i < b->level && i < 6; i++) nc_buf_putc(out, '#');
            nc_buf_putc(out, ' ');
            md_inlines(ctx, b->inlines, out);
            break;
        }
        case NC_BLOCK_LIST:
            md_block_begin(out);
            md_list(ctx, b, out, 0);
            break;
        case NC_BLOCK_QUOTE: {
            md_block_begin(out);
            NcBuf inner;
            nc_buf_init(&inner);
            md_blocks(ctx, b->children, &inner);
            const char *p = inner.data ? inner.data : "";
            int at_start = 1;
            while (*p) {
                if (at_start) {
                    nc_buf_puts(out, "> ");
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
            if (inner.len == 0) nc_buf_putc(out, '>');
            nc_buf_free(&inner);
            break;
        }
        case NC_BLOCK_HR:
            md_block_begin(out);
            nc_buf_puts(out, "---");
            break;
        case NC_BLOCK_CODE: {
            md_block_begin(out);
            size_t max_run = 0, run = 0;
            const char *p = b->code ? b->code : "";
            while (*p) {
                if (*p == '`') {
                    run++;
                    if (run > max_run) max_run = run;
                } else {
                    run = 0;
                }
                p++;
            }
            size_t fence = max_run + 1;
            if (fence < 3) fence = 3;
            size_t i;
            for (i = 0; i < fence; i++) nc_buf_putc(out, '`');
            if (b->lang && b->lang[0]) nc_buf_puts(out, b->lang);
            nc_buf_putc(out, '\n');
            if (b->code) nc_buf_puts(out, b->code);
            nc_buf_putc(out, '\n');
            for (i = 0; i < fence; i++) nc_buf_putc(out, '`');
            break;
        }
        case NC_BLOCK_TABLE: {
            md_block_begin(out);
            NcTableRow *row = b->rows;
            if (!row) break;
            nc_buf_putc(out, '|');
            int column = 0;
            NcTableCell *cell;
            for (cell = row->cells; cell; cell = cell->next) {
                nc_buf_putc(out, ' ');
                md_table_cell(ctx, cell->content, out);
                nc_buf_puts(out, " |");
                column++;
            }
            nc_buf_putc(out, '\n');
            nc_buf_putc(out, '|');
            int i;
            for (i = 0; i < column; i++) {
                int align = b->align && i < b->align_count ? b->align[i] : 0;
                if (align == 2) nc_buf_puts(out, " :---: |");
                else if (align == 3) nc_buf_puts(out, " ---: |");
                else if (align == 1) nc_buf_puts(out, " :--- |");
                else nc_buf_puts(out, " --- |");
            }
            nc_buf_putc(out, '\n');
            for (row = row->next; row; row = row->next) {
                nc_buf_putc(out, '|');
                for (cell = row->cells; cell; cell = cell->next) {
                    nc_buf_putc(out, ' ');
                    md_table_cell(ctx, cell->content, out);
                    nc_buf_puts(out, " |");
                }
                nc_buf_putc(out, '\n');
            }
            break;
        }
        case NC_BLOCK_HTML:
            md_block_begin(out);
            if (b->html) nc_buf_puts(out, b->html);
            break;
        case NC_BLOCK_DIRECTIVE:
            break;
        case NC_BLOCK_MODULE: {
            NcExpansion ex;
            if (nc_expand_module_block(ctx->p, b, &ex)) {
                md_block_begin(out);
                md_expansion(ctx, &ex, out);
            }
            break;
        }
        }
        b = b->next;
    }
}

char *nc_render_markdown(NcParser *p, NcDoc *doc)
{
    p->template_expansions = 0;
    p->template_bytes = 0;
    p->current_title = doc->title ? doc->title : p->cfg->site_title;
    NcBuf out;
    nc_buf_init(&out);
    MdCtx ctx;
    ctx.p = p;
    ctx.depth = 0;
    md_blocks(&ctx, doc->blocks, &out);
    while (out.len && (out.data[out.len - 1] == '\n' || out.data[out.len - 1] == ' ')) out.len--;
    if (out.data) out.data[out.len] = '\0';
    nc_buf_putc(&out, '\n');
    return nc_buf_take(&out);
}
