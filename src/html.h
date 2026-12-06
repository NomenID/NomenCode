/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#ifndef NC_HTML_H
#define NC_HTML_H

#include "util.h"

#define NC_HTML_NOT_TAG 0
#define NC_HTML_ALLOWED 1
#define NC_HTML_DISALLOWED 2
#define NC_HTML_DECLARATION 3

/* kind: 1 open, 2 close, 3 void. */
int nc_html_markup(const char *s, size_t len, size_t *consumed, NcBuf *out,
                   int *kind, char *name, size_t name_cap, int *self_closing);

/* end_mode: 0 blank line, 1 </pre>, 2 -->, 3 single line. */
int nc_html_block(const char *line, char *tag, size_t tag_cap, int *end_mode);

char *nc_html_sanitize(NcArena *arena, const char *src, size_t len);

int nc_html_drop_content(const char *name);

#endif
