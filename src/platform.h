/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#ifndef NC_PLATFORM_H
#define NC_PLATFORM_H

#include <stddef.h>
#include <stdio.h>
#include "util.h"

FILE *nc_plat_fopen(const char *path, const char *mode);
char *nc_plat_fullpath(NcArena *a, const char *path);
int nc_plat_stat(const char *path, int *is_dir);
int nc_plat_list_dir(const char *path, int (*cb)(const char *name, void *ud), void *ud);
int nc_plat_run(const char *cwd, char *const argv[], const char *input, size_t input_len,
                int timeout_ms, char **out, size_t *out_len, char **err);
unsigned long nc_plat_now_ms(void);
char *nc_plat_getenv(const char *name);
int nc_plat_make_dirs(const char *path);
int nc_plat_remove_file(const char *path);
int nc_plat_has_console(void);
void nc_plat_sleep_ms(int ms);
void nc_plat_notify(const char *text);
int nc_plat_choose(const char *title, const char *text, const char *const *labels, int count);
int nc_plat_open_url(const char *url);
long nc_plat_pid(void);
int nc_plat_is_nomencode(long pid);
int nc_plat_terminate(long pid);

#define NC_MAX_WORKERS 64

typedef void *(*NcThreadFn)(void *);

/*
 * Runs fn in `count` threads, including the calling thread, and returns after
 * every worker finished. Threads that fail to start are simply not replaced.
 */
int nc_plat_run_threads(int count, NcThreadFn fn, void *arg);

#ifdef _WIN32
wchar_t *nc_utf8_to_wide(const char *s);
char *nc_wide_to_utf8(const wchar_t *s);
#endif

#endif
