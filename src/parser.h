/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#ifndef NC_PARSER_H
#define NC_PARSER_H

#include "util.h"
#include "config.h"

typedef enum NcSeverity {
    NC_SEVERITY_ERROR,
    NC_SEVERITY_WARNING
} NcSeverity;

typedef struct NcDiag {
    NcSeverity severity;
    int line;
    int col;
    char *message;
    struct NcDiag *next;
} NcDiag;

typedef struct NcDiagList {
    NcDiag *head;
    NcDiag *tail;
    int errors;
    int warnings;
} NcDiagList;

typedef struct NcArg {
    char *key;
    char *value;
    struct NcArg *next;
} NcArg;

typedef struct NcArgList {
    NcArg *head;
    NcArg *tail;
    int count;
} NcArgList;

typedef enum NcInlineType {
    NC_INLINE_TEXT,
    NC_INLINE_STRONG,
    NC_INLINE_EM,
    NC_INLINE_U,
    NC_INLINE_DEL,
    NC_INLINE_SUB,
    NC_INLINE_SUP,
    NC_INLINE_MARK,
    NC_INLINE_SMALL,
    NC_INLINE_CODE,
    NC_INLINE_LINK,
    NC_INLINE_URL,
    NC_INLINE_IMAGE,
    NC_INLINE_BR,
    NC_INLINE_RAW,
    NC_INLINE_TEMPLATE,
    NC_INLINE_MODULE
} NcInlineType;

typedef struct NcInline {
    NcInlineType type;
    struct NcInline *next;
    struct NcInline *children;
    char *text;
    char *alt;
    char *match;
    char *trigger_text;
    NcArgList args;
    int line;
    int col;
} NcInline;

typedef struct NcBlock NcBlock;

typedef struct NcListItem {
    NcInline *content;
    NcBlock *children;
    struct NcListItem *next;
    int line;
} NcListItem;

typedef struct NcTableCell {
    NcInline *content;
    struct NcTableCell *next;
} NcTableCell;

typedef struct NcTableRow {
    NcTableCell *cells;
    int cell_count;
    struct NcTableRow *next;
} NcTableRow;

typedef enum NcBlockType {
    NC_BLOCK_PARAGRAPH,
    NC_BLOCK_HEADING,
    NC_BLOCK_LIST,
    NC_BLOCK_QUOTE,
    NC_BLOCK_HR,
    NC_BLOCK_CODE,
    NC_BLOCK_TABLE,
    NC_BLOCK_HTML,
    NC_BLOCK_DIRECTIVE,
    NC_BLOCK_MODULE
} NcBlockType;

struct NcBlock {
    NcBlockType type;
    NcBlock *next;
    int line;
    int level;
    int ordered;
    NcInline *inlines;
    NcListItem *items;
    int item_count;
    NcBlock *children;
    char *lang;
    char *code;
    char *html;
    int html_safe;
    NcTableRow *rows;
    int row_count;
    int *align;
    int align_count;
    char *name;
    char *match;
    char *trigger_text;
    NcArgList args;
};

typedef struct NcDoc {
    NcBlock *blocks;
    char *title;
    char *description;
    char *redirect;
    int redirect_status;
} NcDoc;

typedef struct NcParser {
    NcArena *arena;
    NcConfig *cfg;
    const char *path;
    const char *current_title;
    int strict;
    int in_template;
    NcDiagList diags;
    char *template_stack[64];
    int template_stack_len;
    int template_calls;
    int module_calls;
    int template_expansions;
    size_t template_bytes;
} NcParser;

NcParser *nc_parser_new(NcArena *a, NcConfig *cfg, const char *path);
void nc_diag_add(NcParser *p, NcSeverity sev, int line, int col, const char *fmt, ...);
void nc_diag_error(NcParser *p, int line, int col, const char *fmt, ...);
void nc_diag_warning(NcParser *p, int line, int col, const char *fmt, ...);
void nc_diag_append(NcParser *dst, NcParser *src);

NcDoc *nc_parse(NcParser *p, const char *src, size_t len);
NcDoc *nc_parse_file(NcParser *p, const char *path);
void nc_validate_refs(NcParser *p, NcDoc *doc);

NcInline *nc_inline_new(NcParser *p, NcInlineType type, int line, int col);
NcBlock *nc_block_new(NcParser *p, NcBlockType type, int line);
void nc_args_add(NcParser *p, NcArgList *list, char *key, char *value);

#endif
