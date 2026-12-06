/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#ifndef NC_RENDER_H
#define NC_RENDER_H

#include "parser.h"

typedef enum NcExpansionKind {
    NC_EXPAND_NONE = 0,
    NC_EXPAND_DOC,
    NC_EXPAND_HTML,
    NC_EXPAND_TEXT
} NcExpansionKind;

typedef struct NcExpansion {
    NcExpansionKind kind;
    NcDoc *doc;
    char *text;
} NcExpansion;

int nc_expand_template(NcParser *p, NcInline *node, NcExpansion *out);
int nc_expand_module(NcParser *p, const char *name, const char *match,
                     const char *trigger_text, NcArgList *args,
                     int line, int col, NcExpansion *out);
int nc_expand_module_block(NcParser *p, NcBlock *block, NcExpansion *out);

char *nc_render_html(NcParser *p, NcDoc *doc, int standalone);
char *nc_render_markdown(NcParser *p, NcDoc *doc);
char *nc_render_ast(NcParser *p, NcDoc *doc);

void nc_escape_html(NcBuf *b, const char *s, size_t n);
void nc_escape_html_text(NcBuf *b, const char *s, size_t n);
void nc_escape_html_attr(NcBuf *b, const char *s);

#endif
