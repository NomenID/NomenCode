/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#ifndef NC_DAEMON_H
#define NC_DAEMON_H

#include "config.h"

typedef struct NcDaemonOptions {
    const char *socket_path;
    const char *host;
    int port;
    int workers;
    int quiet;
} NcDaemonOptions;

int nc_daemon_run(NcConfig *cfg, const char *root, const NcDaemonOptions *opts);

#endif
