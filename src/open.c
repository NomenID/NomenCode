/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#include "open.h"
#include "state.h"
#include "platform.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *page_path(NcArena *a, const char *file, const char *root)
{
    const char *rel = file;
    if (nc_path_under(file, root)) {
        rel = file + strlen(root);
        while (*rel == '/') rel++;
    }

    NcBuf b;
    nc_buf_init(&b);
    nc_buf_putc(&b, '/');
    nc_url_path_encode(&b, rel);
    char *out = nc_arena_strdup(a, b.data ? b.data : "/");
    nc_buf_free(&b);
    return out;
}

static const char *url_host(const char *host)
{
    if (!host || !host[0] || nc_streq(host, "0.0.0.0") || nc_streq(host, "::") ||
        nc_streq(host, "[::]")) {
        return "127.0.0.1";
    }
    return host;
}

static void open_page(const char *url, int browser)
{
    if (browser && nc_plat_open_url(url) != 0) {
        char note[4200];
        snprintf(note, sizeof(note), "Could not open a browser. Open %s", url);
        nc_plat_notify(note);
    }
}

static int ask_conflict(const char *target, const NcServerInfo *running, int *another)
{
    const char *server_host = url_host(running->host);
    char text[4096];
    snprintf(text, sizeof(text),
             "NomenCode is already running at http://%s:%d/ and serves:\n"
             "  %s\n"
             "\n"
             "The document you opened is in another directory:\n"
             "  %s\n"
             "\n"
             "The running server stays as it is unless you replace it.",
             server_host, running->port,
             running->root && running->root[0] ? running->root : "(unknown)",
             target);

    const char *labels[3] = {
        "Use another port",
        "Replace server",
        "Cancel"
    };
    int choice = nc_plat_choose("NomenCode is already running", text, labels, 3);
    if (choice == 0) {
        *another = 1;
        return 0;
    }
    if (choice == 1) return 1;
    if (choice == -2) return -2;
    return -1;
}

int nc_open_run(NcConfig *cfg, const char *target, const NcOpenOptions *opts)
{
    NcArena arena;
    nc_arena_init(&arena);

    const char *label = target && target[0] ? target : ".";
    char *abs = nc_path_abs(&arena, label);
    int is_dir = 0;
    if (nc_plat_stat(abs, &is_dir) != 0) {
        fprintf(stderr, "nomencode: %s: no such file or directory\n", label);
        nc_arena_free(&arena);
        return 2;
    }

    const char *host = opts && opts->host && opts->host[0] ? opts->host : NULL;
    int want = opts && opts->port > 0 ? opts->port : 32919;
    int browser = opts ? opts->browser : 1;
    int gui = opts ? opts->gui : 0;
    int quiet = opts ? opts->quiet : 0;
    int busy = opts ? (int)opts->busy : NC_BUSY_FAIL;

    char *root = is_dir ? abs : nc_dirname(&arena, abs);
    char *page = is_dir ? nc_arena_strdup(&arena, "/") : page_path(&arena, abs, root);
    char *state_dir = nc_state_dir(&arena);

    if (state_dir && busy != NC_BUSY_ANOTHER) {
        NcServerInfo existing;
        if (nc_state_find_covering(&arena, state_dir, abs, &existing)) {
            char *served_page = page_path(&arena, abs, existing.root);
            char url[4096];
            snprintf(url, sizeof(url), "http://%s:%d%s", url_host(existing.host),
                     existing.port, served_page);
            if (!quiet) {
                printf("Using the server already running at http://%s:%d/ (root: %s)\n",
                       url_host(existing.host), existing.port,
                       existing.root && existing.root[0] ? existing.root : root);
                printf("Page: %s\n", url);
                fflush(stdout);
            }
            open_page(url, browser);
            nc_arena_free(&arena);
            return 0;
        }
    }

    if (state_dir && busy == NC_BUSY_FAIL) {
        NcServerInfo running;
        if (nc_state_find_port(&arena, state_dir, want, &running)) {
            if (!gui) {
                fprintf(stderr,
                        "nomencode: http://%s:%d/ is already serving %s (pid %ld)\n"
                        "  keep it and use another port:   nomencode open \"%s\" --another\n"
                        "  replace it with this document:  nomencode open \"%s\" --restart\n"
                        "  stop it first:                  nomencode stop %ld\n",
                        url_host(running.host), running.port,
                        running.root && running.root[0] ? running.root : ".",
                        running.pid, label, label, running.pid);
                nc_arena_free(&arena);
                return NC_SERVER_BUSY;
            }
            int another = 0;
            int choice = ask_conflict(label, &running, &another);
            if (choice == -2) {
                nc_plat_notify("NomenCode is already running. Use "
                               "'nomencode open <file> --another' or '--restart'.");
                nc_arena_free(&arena);
                return NC_SERVER_BUSY;
            }
            if (choice < 0) {
                nc_arena_free(&arena);
                return 1;
            }
            if (choice == 1) busy = NC_BUSY_RESTART;
            else if (another) busy = NC_BUSY_ANOTHER;
        }
    }

    NcServeOptions serve;
    memset(&serve, 0, sizeof(serve));
    serve.host = host;
    serve.port = want;
    serve.busy = (NcBusyPolicy)busy;
    serve.quiet = quiet;
    serve.page = page;
    serve.launch_browser = browser;
    serve.state_dir = state_dir;

    int rc = nc_server_run_options(cfg, root, &serve);
    if (rc == NC_SERVER_BUSY && gui && busy == NC_BUSY_FAIL) {
        const char *labels[2] = {"Use another port", "Cancel"};
        if (nc_plat_choose("Port is already in use",
                           "The port is used by another program. Start NomenCode "
                           "on a free port instead?",
                           labels, 2) == 0) {
            serve.busy = NC_BUSY_ANOTHER;
            rc = nc_server_run_options(cfg, root, &serve);
        }
    } else if (rc == NC_SERVER_BUSY && gui && busy == NC_BUSY_RESTART) {
        nc_plat_notify("Cannot replace the server: the port is used by another "
                       "program. Use --another or a different port.");
    }

    nc_arena_free(&arena);
    return rc;
}

int nc_open_stop(long pid, int port)
{
    NcArena arena;
    nc_arena_init(&arena);
    char *dir = nc_state_dir(&arena);
    if (!dir) {
        fputs("nomencode: cannot locate the state directory\n", stderr);
        nc_arena_free(&arena);
        return 2;
    }

    NcServerInfo *list = NULL;
    int count = 0;
    nc_state_scan(&arena, dir, &list, &count);
    int found = 0;
    int failed = 0;
    int i;
    for (i = 0; i < count; i++) {
        if (pid > 0 && list[i].pid != pid) continue;
        if (port > 0 && list[i].port != port) continue;
        found++;

        int rc = nc_plat_terminate(list[i].pid);
        if (rc == 0) {
            printf("stopped server %ld\n", list[i].pid);
            nc_state_remove(list[i].path);
        } else if (rc == 1) {
            printf("server %ld is not running\n", list[i].pid);
            nc_state_remove(list[i].path);
        } else {
            fprintf(stderr, "nomencode: cannot stop server %ld\n", list[i].pid);
            failed = 1;
        }
    }

    if (found == 0) {
        if (pid > 0) fprintf(stderr, "nomencode: no server with pid %ld\n", pid);
        else if (port > 0) fprintf(stderr, "nomencode: no server on port %d\n", port);
        else fputs("nomencode: no running server\n", stderr);
    }

    int rc = failed ? 2 : (found ? 0 : 1);
    nc_arena_free(&arena);
    return rc;
}

int nc_open_status(void)
{
    NcArena arena;
    nc_arena_init(&arena);
    char *dir = nc_state_dir(&arena);
    if (!dir) {
        fputs("nomencode: cannot locate the state directory\n", stderr);
        nc_arena_free(&arena);
        return 2;
    }

    NcServerInfo *list = NULL;
    int count = 0;
    nc_state_scan(&arena, dir, &list, &count);
    if (count == 0) {
        puts("no running servers");
        nc_arena_free(&arena);
        return 0;
    }

    int i;
    for (i = 0; i < count; i++) {
        printf("pid %ld  http://%s:%d/  %s\n", list[i].pid, url_host(list[i].host),
               list[i].port, list[i].root && list[i].root[0] ? list[i].root : ".");
    }
    nc_arena_free(&arena);
    return 0;
}
