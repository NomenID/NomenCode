/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#ifndef NC_OPEN_H
#define NC_OPEN_H

#include "config.h"

int nc_open_run(NcConfig *cfg, const char *target, const char *host, int port, int browser);
int nc_open_stop(void);

#endif
