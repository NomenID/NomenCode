/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#ifndef NC_SERVER_H
#define NC_SERVER_H

#include "config.h"

typedef struct NcServeOptions {
    const char *host;
    int port;
    int fallback_if_busy;
    int quiet;
    const char *page;
    int launch_browser;
    const char *state_dir;
} NcServeOptions;

int nc_server_run(NcConfig *cfg, const char *root, const char *host, int port);
int nc_server_run_options(NcConfig *cfg, const char *root, const NcServeOptions *opts);

#endif
