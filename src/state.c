/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#include "state.h"
#include "config.h"
#include "json.h"
#include "platform.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

char *nc_state_dir(NcArena *a)
{
    char *env = nc_plat_getenv("NOMENCODE_STATE_DIR");
    if (env && env[0]) {
        char *dir = nc_path_abs(a, env);
        free(env);
        return dir;
    }
    free(env);
    char *cfg = nc_config_user_global(a);
    if (!cfg || !cfg[0]) return NULL;
    return nc_dirname(a, cfg);
}

char *nc_state_write(NcArena *a, const char *dir, const NcServerInfo *info)
{
    if (!dir || !dir[0] || !info || info->pid <= 0 || info->port <= 0) return NULL;
    if (nc_plat_make_dirs(dir) != 0) return NULL;

    char *path = nc_arena_printf(a, "%s/server-%ld.json", dir, info->pid);
    NcBuf b;
    nc_buf_init(&b);
    nc_buf_printf(&b, "{\"pid\":%ld,\"port\":%d,\"started\":%ld,\"host\":",
                  info->pid, info->port, info->started ? info->started : (long)time(NULL));
    nc_json_write_string(&b, info->host ? info->host : "");
    nc_buf_puts(&b, ",\"root\":");
    nc_json_write_string(&b, info->root ? info->root : "");
    nc_buf_puts(&b, ",\"page\":");
    nc_json_write_string(&b, info->page ? info->page : "");
    nc_buf_puts(&b, "}\n");

    char *err = NULL;
    int rc = nc_write_file(path, b.data ? b.data : "", b.len, &err);
    free(err);
    nc_buf_free(&b);
    return rc == 0 ? path : NULL;
}

static int state_name(const char *name)
{
    return nc_startswith(name, "server-") && nc_endswith(name, ".json");
}

typedef struct CountCtx {
    int count;
} CountCtx;

static int count_cb(const char *name, void *ud)
{
    CountCtx *ctx = (CountCtx *)ud;
    if (state_name(name)) ctx->count++;
    return 0;
}

static void parse_state(NcArena *a, NcServerInfo *out, const char *path)
{
    size_t len = 0;
    char *err = NULL;
    char *text = nc_read_file(a, path, &len, &err);
    free(err);
    if (!text) return;

    char *json_err = NULL;
    NcJson *root = nc_json_parse(a, text, len, &json_err);
    if (!root || root->type != NC_JSON_OBJECT) return;

    long pid = nc_json_get_int(nc_json_get(root, "pid"), 0);
    long port = nc_json_get_int(nc_json_get(root, "port"), 0);
    if (pid <= 0 || port <= 0 || port > 65535) {
        nc_state_remove(path);
        return;
    }

    int owner = nc_plat_is_nomencode(pid);
    if (owner == 0) {
        nc_state_remove(path);
        return;
    }
    if (owner < 0) return;

    const char *host = nc_json_get_string(nc_json_get(root, "host"), NULL);
    const char *root_path = nc_json_get_string(nc_json_get(root, "root"), NULL);
    const char *page = nc_json_get_string(nc_json_get(root, "page"), NULL);
    long started = nc_json_get_int(nc_json_get(root, "started"), 0);

    out->pid = pid;
    out->port = (int)port;
    out->started = started;
    out->host = nc_arena_strdup(a, host && host[0] ? host : "127.0.0.1");
    out->root = nc_arena_strdup(a, root_path ? root_path : "");
    out->page = nc_arena_strdup(a, page ? page : "");
    out->path = nc_arena_strdup(a, path);
}

typedef struct FillCtx {
    NcArena *a;
    const char *dir;
    NcServerInfo *items;
    int count;
} FillCtx;

static int fill_cb(const char *name, void *ud)
{
    FillCtx *ctx = (FillCtx *)ud;
    if (!state_name(name)) return 0;
    char *path = nc_join_path(ctx->a, ctx->dir, name);
    parse_state(ctx->a, &ctx->items[ctx->count], path);
    if (ctx->items[ctx->count].pid > 0) ctx->count++;
    return 0;
}

static int by_started_desc(const void *a, const void *b)
{
    const NcServerInfo *left = (const NcServerInfo *)a;
    const NcServerInfo *right = (const NcServerInfo *)b;
    if (left->started == right->started) return 0;
    return left->started < right->started ? 1 : -1;
}

int nc_state_scan(NcArena *a, const char *dir, NcServerInfo **list, int *count)
{
    *list = NULL;
    *count = 0;
    if (!dir || !dir[0] || !nc_path_is_dir(dir)) return 0;

    CountCtx cc = {0};
    nc_plat_list_dir(dir, count_cb, &cc);
    if (cc.count == 0) return 0;

    NcServerInfo *items = (NcServerInfo *)nc_arena_alloc(a, sizeof(NcServerInfo) * (size_t)cc.count);
    memset(items, 0, sizeof(NcServerInfo) * (size_t)cc.count);

    FillCtx fc;
    fc.a = a;
    fc.dir = dir;
    fc.items = items;
    fc.count = 0;
    nc_plat_list_dir(dir, fill_cb, &fc);

    if (fc.count > 1) qsort(items, (size_t)fc.count, sizeof(NcServerInfo), by_started_desc);
    *list = items;
    *count = fc.count;
    return fc.count;
}

int nc_state_find_port(NcArena *a, const char *dir, int port, NcServerInfo *out)
{
    NcServerInfo *list = NULL;
    int count = 0;
    nc_state_scan(a, dir, &list, &count);
    int i;
    for (i = 0; i < count; i++) {
        if (list[i].port == port) {
            if (out) *out = list[i];
            return 1;
        }
    }
    return 0;
}

int nc_state_find_covering(NcArena *a, const char *dir, const char *path, NcServerInfo *out)
{
    NcServerInfo *list = NULL;
    int count = 0;
    nc_state_scan(a, dir, &list, &count);
    int best = -1;
    size_t best_len = 0;
    int i;
    for (i = 0; i < count; i++) {
        if (!list[i].root || !list[i].root[0]) continue;
        if (!nc_path_under(path, list[i].root)) continue;
        size_t len = strlen(list[i].root);
        if (best < 0 || len > best_len) {
            best = i;
            best_len = len;
        }
    }
    if (best < 0) return 0;
    if (out) *out = list[best];
    return 1;
}

void nc_state_remove(const char *path)
{
    if (path && path[0]) nc_plat_remove_file(path);
}
