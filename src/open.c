/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#include "open.h"
#include "server.h"
#include "platform.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *state_dir(NcArena *a)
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

static char *page_path(NcArena *a, const char *file, const char *root)
{
    size_t n = strlen(root);
    const char *rel = file;
    if (strncmp(file, root, n) == 0) rel = file + n;
    while (*rel == '/') rel++;

    NcBuf b;
    nc_buf_init(&b);
    nc_buf_putc(&b, '/');
    nc_url_path_encode(&b, rel);
    char *out = nc_arena_strdup(a, b.data ? b.data : "/");
    nc_buf_free(&b);
    return out;
}

int nc_open_run(NcConfig *cfg, const char *target, const char *host, int port, int browser)
{
    NcArena arena;
    nc_arena_init(&arena);

    char *abs = nc_path_abs(&arena, target && target[0] ? target : ".");
    int is_dir = 0;
    if (nc_plat_stat(abs, &is_dir) != 0) {
        fprintf(stderr, "nomencode: %s: no such file or directory\n",
                target && target[0] ? target : ".");
        nc_arena_free(&arena);
        return 2;
    }

    char *root = is_dir ? abs : nc_dirname(&arena, abs);
    char *page = is_dir ? nc_arena_strdup(&arena, "/") : page_path(&arena, abs, root);

    NcServeOptions opts;
    memset(&opts, 0, sizeof(opts));
    opts.host = host;
    opts.port = port > 0 ? port : 32919;
    opts.fallback_if_busy = 1;
    opts.page = page;
    opts.launch_browser = browser;
    opts.state_dir = state_dir(&arena);

    int rc = nc_server_run_options(cfg, root, &opts);
    nc_arena_free(&arena);
    return rc;
}

typedef struct StopCtx {
    NcArena *a;
    const char *dir;
    int found;
    int failed;
} StopCtx;

static int stop_cb(const char *name, void *ud)
{
    StopCtx *ctx = (StopCtx *)ud;
    if (!nc_startswith(name, "server-") || !nc_endswith(name, ".json")) return 0;

    char *end = NULL;
    long pid = strtol(name + 7, &end, 10);
    if (!end || !nc_streq(end, ".json") || pid <= 0) return 0;

    ctx->found++;
    int owner = nc_plat_is_nomencode(pid);
    if (owner == 0) {
        printf("server %ld is not running\n", pid);
        char *path = nc_join_path(ctx->a, ctx->dir, name);
        nc_plat_remove_file(path);
        return 0;
    }
    if (owner < 0) {
        fprintf(stderr, "nomencode: cannot verify server %ld\n", pid);
        ctx->failed = 1;
        return 0;
    }

    int rc = nc_plat_terminate(pid);
    if (rc == 0) {
        printf("stopped server %ld\n", pid);
    } else if (rc == 1) {
        printf("server %ld is not running\n", pid);
    } else {
        fprintf(stderr, "nomencode: cannot stop server %ld\n", pid);
        ctx->failed = 1;
    }
    if (rc != -1) {
        char *path = nc_join_path(ctx->a, ctx->dir, name);
        nc_plat_remove_file(path);
    }
    return 0;
}

int nc_open_stop(void)
{
    NcArena arena;
    nc_arena_init(&arena);
    char *dir = state_dir(&arena);
    if (!dir) {
        fputs("nomencode: cannot locate the state directory\n", stderr);
        nc_arena_free(&arena);
        return 2;
    }

    StopCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.a = &arena;
    ctx.dir = dir;
    nc_plat_list_dir(dir, stop_cb, &ctx);

    if (ctx.found == 0) fputs("nomencode: no running server\n", stderr);
    int rc = ctx.failed ? 2 : (ctx.found ? 0 : 1);
    nc_arena_free(&arena);
    return rc;
}
