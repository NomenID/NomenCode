/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#include "render.h"

#include <string.h>

static void ast_inlines(NcBuf *b, NcInline *n, int depth);

static void ast_nullable(NcBuf *b, const char *s)
{
    if (s) nc_json_write_string(b, s);
    else nc_buf_puts(b, "null");
}

static void ast_args(NcBuf *b, NcArgList *args, int depth)
{
    if (!args->head) {
        nc_buf_puts(b, "[]");
        return;
    }
    nc_buf_puts(b, "[\n");
    NcArg *a = args->head;
    while (a) {
        nc_json_indent(b, depth + 1);
        nc_buf_puts(b, "{\"key\":");
        ast_nullable(b, a->key);
        nc_buf_puts(b, ",\"value\":");
        ast_nullable(b, a->value);
        nc_buf_putc(b, '}');
        if (a->next) nc_buf_putc(b, ',');
        nc_buf_putc(b, '\n');
        a = a->next;
    }
    nc_json_indent(b, depth);
    nc_buf_putc(b, ']');
}

static const char *inline_type_name(NcInlineType t)
{
    switch (t) {
    case NC_INLINE_TEXT: return "text";
    case NC_INLINE_STRONG: return "strong";
    case NC_INLINE_EM: return "em";
    case NC_INLINE_U: return "u";
    case NC_INLINE_DEL: return "del";
    case NC_INLINE_SUB: return "sub";
    case NC_INLINE_SUP: return "sup";
    case NC_INLINE_MARK: return "mark";
    case NC_INLINE_SMALL: return "small";
    case NC_INLINE_CODE: return "code";
    case NC_INLINE_LINK: return "link";
    case NC_INLINE_URL: return "url";
    case NC_INLINE_IMAGE: return "image";
    case NC_INLINE_BR: return "br";
    case NC_INLINE_RAW: return "raw";
    case NC_INLINE_TEMPLATE: return "template";
    case NC_INLINE_MODULE: return "module";
    }
    return "unknown";
}

static void ast_inline(NcBuf *b, NcInline *n, int depth)
{
    nc_buf_putc(b, '{');
    nc_buf_puts(b, "\"type\":");
    nc_json_write_string(b, inline_type_name(n->type));
    nc_buf_printf(b, ",\"line\":%d,\"col\":%d", n->line, n->col);

    switch (n->type) {
    case NC_INLINE_TEXT:
    case NC_INLINE_CODE:
    case NC_INLINE_RAW:
        nc_buf_puts(b, ",\"value\":");
        ast_nullable(b, n->text);
        break;
    case NC_INLINE_LINK:
        nc_buf_puts(b, ",\"target\":");
        ast_nullable(b, n->text);
        nc_buf_puts(b, ",\"inlines\":[");
        if (n->children) {
            nc_buf_putc(b, '\n');
            NcInline *c = n->children;
            while (c) {
                nc_json_indent(b, depth + 1);
                ast_inline(b, c, depth + 1);
                if (c->next) nc_buf_putc(b, ',');
                nc_buf_putc(b, '\n');
                c = c->next;
            }
            nc_json_indent(b, depth);
        }
        nc_buf_putc(b, ']');
        break;
    case NC_INLINE_URL:
        nc_buf_puts(b, ",\"href\":");
        ast_nullable(b, n->text);
        nc_buf_puts(b, ",\"inlines\":[");
        if (n->children) {
            nc_buf_putc(b, '\n');
            NcInline *c = n->children;
            while (c) {
                nc_json_indent(b, depth + 1);
                ast_inline(b, c, depth + 1);
                if (c->next) nc_buf_putc(b, ',');
                nc_buf_putc(b, '\n');
                c = c->next;
            }
            nc_json_indent(b, depth);
        }
        nc_buf_putc(b, ']');
        break;
    case NC_INLINE_IMAGE:
        nc_buf_puts(b, ",\"src\":");
        ast_nullable(b, n->text);
        nc_buf_puts(b, ",\"alt\":");
        ast_nullable(b, n->alt);
        break;
    case NC_INLINE_TEMPLATE:
        nc_buf_puts(b, ",\"name\":");
        ast_nullable(b, n->text);
        nc_buf_puts(b, ",\"args\":");
        ast_args(b, &n->args, depth + 1);
        break;
    case NC_INLINE_MODULE:
        nc_buf_puts(b, ",\"name\":");
        ast_nullable(b, n->text);
        nc_buf_puts(b, ",\"match\":");
        ast_nullable(b, n->match);
        nc_buf_puts(b, ",\"text\":");
        ast_nullable(b, n->trigger_text);
        nc_buf_puts(b, ",\"args\":");
        ast_args(b, &n->args, depth + 1);
        break;
    default:
        nc_buf_puts(b, ",\"inlines\":[");
        if (n->children) {
            nc_buf_putc(b, '\n');
            NcInline *c = n->children;
            while (c) {
                nc_json_indent(b, depth + 1);
                ast_inline(b, c, depth + 1);
                if (c->next) nc_buf_putc(b, ',');
                nc_buf_putc(b, '\n');
                c = c->next;
            }
            nc_json_indent(b, depth);
        }
        nc_buf_putc(b, ']');
        break;
    }
    nc_buf_putc(b, '}');
}

static void ast_inlines(NcBuf *b, NcInline *n, int depth)
{
    if (!n) {
        nc_buf_puts(b, "[]");
        return;
    }
    nc_buf_puts(b, "[\n");
    while (n) {
        nc_json_indent(b, depth + 1);
        ast_inline(b, n, depth + 1);
        if (n->next) nc_buf_putc(b, ',');
        nc_buf_putc(b, '\n');
        n = n->next;
    }
    nc_json_indent(b, depth);
    nc_buf_putc(b, ']');
}

static void ast_blocks(NcBuf *b, NcBlock *block, int depth);
static void ast_block(NcBuf *b, NcBlock *block, int depth);

static void ast_list_items(NcBuf *b, NcBlock *list, int depth)
{
    if (!list->items) {
        nc_buf_puts(b, "[]");
        return;
    }
    nc_buf_puts(b, "[\n");
    NcListItem *it = list->items;
    while (it) {
        nc_json_indent(b, depth + 1);
        nc_buf_printf(b, "{\"line\":%d,\"inlines\":", it->line);
        ast_inlines(b, it->content, depth + 1);
        nc_buf_puts(b, ",\"children\":");
        if (!it->children) nc_buf_puts(b, "[]");
        else {
            nc_buf_puts(b, "[\n");
            NcBlock *c = it->children;
            while (c) {
                nc_json_indent(b, depth + 2);
                ast_block(b, c, depth + 2);
                if (c->next) nc_buf_putc(b, ',');
                nc_buf_putc(b, '\n');
                c = c->next;
            }
            nc_json_indent(b, depth + 1);
            nc_buf_putc(b, ']');
        }
        nc_buf_putc(b, '}');
        if (it->next) nc_buf_putc(b, ',');
        nc_buf_putc(b, '\n');
        it = it->next;
    }
    nc_json_indent(b, depth);
    nc_buf_putc(b, ']');
}

static const char *block_type_name(NcBlockType t)
{
    switch (t) {
    case NC_BLOCK_PARAGRAPH: return "paragraph";
    case NC_BLOCK_HEADING: return "heading";
    case NC_BLOCK_LIST: return "list";
    case NC_BLOCK_QUOTE: return "quote";
    case NC_BLOCK_HR: return "hr";
    case NC_BLOCK_CODE: return "code";
    case NC_BLOCK_TABLE: return "table";
    case NC_BLOCK_HTML: return "html";
    case NC_BLOCK_DIRECTIVE: return "directive";
    case NC_BLOCK_MODULE: return "module";
    }
    return "unknown";
}

static void ast_block(NcBuf *b, NcBlock *block, int depth)
{
    nc_buf_puts(b, "{\"type\":");
    nc_json_write_string(b, block_type_name(block->type));
    nc_buf_printf(b, ",\"line\":%d", block->line);
    switch (block->type) {
    case NC_BLOCK_PARAGRAPH:
        nc_buf_puts(b, ",\"inlines\":");
        ast_inlines(b, block->inlines, depth + 1);
        break;
    case NC_BLOCK_HEADING:
        nc_buf_printf(b, ",\"level\":%d,\"inlines\":", block->level);
        ast_inlines(b, block->inlines, depth + 1);
        break;
    case NC_BLOCK_LIST:
        nc_buf_printf(b, ",\"ordered\":%s,\"items\":", block->ordered ? "true" : "false");
        ast_list_items(b, block, depth + 1);
        break;
    case NC_BLOCK_QUOTE:
        nc_buf_puts(b, ",\"children\":");
        if (!block->children) nc_buf_puts(b, "[]");
        else {
            nc_buf_puts(b, "[\n");
            NcBlock *c = block->children;
            while (c) {
                nc_json_indent(b, depth + 1);
                ast_block(b, c, depth + 1);
                if (c->next) nc_buf_putc(b, ',');
                nc_buf_putc(b, '\n');
                c = c->next;
            }
            nc_json_indent(b, depth);
            nc_buf_putc(b, ']');
        }
        break;
    case NC_BLOCK_HR:
        break;
    case NC_BLOCK_CODE:
        nc_buf_puts(b, ",\"lang\":");
        ast_nullable(b, block->lang);
        nc_buf_puts(b, ",\"code\":");
        ast_nullable(b, block->code);
        break;
    case NC_BLOCK_TABLE: {
        nc_buf_puts(b, ",\"rows\":[");
        NcTableRow *row = block->rows;
        int row_index = 0;
        while (row) {
            if (row_index > 0) nc_buf_putc(b, ',');
            nc_buf_puts(b, "{\"cells\":[");
            NcTableCell *cell = row->cells;
            int cell_index = 0;
            while (cell) {
                if (cell_index > 0) nc_buf_putc(b, ',');
                ast_inlines(b, cell->content, depth + 2);
                cell = cell->next;
                cell_index++;
            }
            nc_buf_puts(b, "]}");
            row = row->next;
            row_index++;
        }
        nc_buf_puts(b, "],\"align\":[");
        int i;
        for (i = 0; i < block->align_count; i++) {
            if (i > 0) nc_buf_putc(b, ',');
            nc_buf_printf(b, "%d", block->align[i]);
        }
        nc_buf_puts(b, "]");
        break;
    }
    case NC_BLOCK_HTML:
        nc_buf_puts(b, ",\"html\":");
        ast_nullable(b, block->html);
        break;
    case NC_BLOCK_DIRECTIVE:
        nc_buf_puts(b, ",\"name\":");
        ast_nullable(b, block->name);
        nc_buf_puts(b, ",\"args\":");
        ast_args(b, &block->args, depth + 1);
        break;
    case NC_BLOCK_MODULE:
        nc_buf_puts(b, ",\"name\":");
        ast_nullable(b, block->name);
        nc_buf_puts(b, ",\"match\":");
        ast_nullable(b, block->match);
        nc_buf_puts(b, ",\"text\":");
        ast_nullable(b, block->trigger_text);
        nc_buf_puts(b, ",\"args\":");
        ast_args(b, &block->args, depth + 1);
        break;
    }
    nc_buf_putc(b, '}');
}

static void ast_blocks(NcBuf *b, NcBlock *block, int depth)
{
    if (!block) {
        nc_buf_puts(b, "[]");
        return;
    }
    nc_buf_puts(b, "[\n");
    while (block) {
        nc_json_indent(b, depth + 1);
        ast_block(b, block, depth + 1);
        if (block->next) nc_buf_putc(b, ',');
        nc_buf_putc(b, '\n');
        block = block->next;
    }
    nc_json_indent(b, depth);
    nc_buf_putc(b, ']');
}

char *nc_render_ast(NcParser *p, NcDoc *doc)
{
    (void)p;
    NcBuf b;
    nc_buf_init(&b);
    nc_buf_puts(&b, "{\n  \"title\":");
    ast_nullable(&b, doc->title);
    nc_buf_puts(&b, ",\n  \"description\":");
    ast_nullable(&b, doc->description);
    nc_buf_puts(&b, ",\n  \"redirect\":");
    ast_nullable(&b, doc->redirect);
    nc_buf_puts(&b, ",\n  \"redirect_status\":");
    if (doc->redirect_status) nc_buf_printf(&b, "%d", doc->redirect_status);
    else nc_buf_puts(&b, "null");
    nc_buf_puts(&b, ",\n  \"blocks\":");
    ast_blocks(&b, doc->blocks, 1);
    nc_buf_puts(&b, "\n}\n");
    return nc_buf_take(&b);
}
