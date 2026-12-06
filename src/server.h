/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#ifndef NC_SERVER_H
#define NC_SERVER_H

#include "config.h"

int nc_server_run(NcConfig *cfg, const char *root, const char *host, int port);

#endif
