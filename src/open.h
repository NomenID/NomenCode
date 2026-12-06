/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#ifndef NC_OPEN_H
#define NC_OPEN_H

#include "config.h"
#include "server.h"

typedef struct NcOpenOptions {
    const char *host;
    int port;
    int browser;
    int gui;
    int quiet;
    NcBusyPolicy busy;
} NcOpenOptions;

int nc_open_run(NcConfig *cfg, const char *target, const NcOpenOptions *opts);
int nc_open_stop(long pid, int port);
int nc_open_status(void);

#endif
