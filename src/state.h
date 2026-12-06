/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#ifndef NC_STATE_H
#define NC_STATE_H

#include "util.h"

typedef struct NcServerInfo {
    long pid;
    int port;
    long started;
    const char *host;
    const char *root;
    const char *page;
    const char *path;
} NcServerInfo;

char *nc_state_dir(NcArena *a);
char *nc_state_write(NcArena *a, const char *dir, const NcServerInfo *info);
int nc_state_scan(NcArena *a, const char *dir, NcServerInfo **list, int *count);
int nc_state_find_port(NcArena *a, const char *dir, int port, NcServerInfo *out);
int nc_state_find_covering(NcArena *a, const char *dir, const char *path, NcServerInfo *out);
void nc_state_remove(const char *path);

#endif
