/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#ifndef NC_SERVER_H
#define NC_SERVER_H

#include "config.h"

#define NC_SERVER_BUSY 3

typedef enum NcBusyPolicy {
    NC_BUSY_FAIL = 0,
    NC_BUSY_ANOTHER,
    NC_BUSY_RESTART
} NcBusyPolicy;

typedef struct NcServeOptions {
    const char *host;
    int port;
    int workers;
    NcBusyPolicy busy;
    int quiet;
    const char *page;
    int launch_browser;
    const char *state_dir;
} NcServeOptions;

int nc_server_run(NcConfig *cfg, const char *root, const char *host, int port);
int nc_server_run_options(NcConfig *cfg, const char *root, const NcServeOptions *opts);

#endif
