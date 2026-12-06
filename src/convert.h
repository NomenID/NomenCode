/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#ifndef NC_CONVERT_H
#define NC_CONVERT_H

#include "util.h"

char *nc_from_markdown(NcArena *a, const char *src, size_t len);
char *nc_from_html(NcArena *a, const char *src, size_t len);

#endif
