/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

/*
 * Render daemon: a small request/response service for hosts such as Nomen.
 * It keeps the parser warm so one render costs a socket round trip instead of
 * a process launch. The frame format is deliberately binary and tiny:
 *
 *   request:  u32 magic "NC01", u32 header length, header JSON,
 *             u32 body length, body
 *   response: u32 magic "NC01", u32 status, u32 body length, body
 *
 * header: {"op":"render","links":{"target":"href"}} or {"op":"version"}.
 * status 0 means ok, 1 means the document had errors, 2 means a bad request.
 * All integers are big-endian.
 */

#include "daemon.h"
#include "json.h"
#include "net.h"
#include "parser.h"
#include "platform.h"
#include "render.h"
#include "util.h"
#include "version.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NC_RPC_MAGIC 0x4E433031u
#define NC_RPC_MAX_HEADER (1024 * 1024)
#define NC_RPC_MAX_BODY (16 * 1024 * 1024)
#define NC_RPC_MAX_RESPONSE (64 * 1024 * 1024)

static volatile sig_atomic_t g_daemon_stop = 0;

static void on_daemon_signal(int sig)
{
    (void)sig;
    g_daemon_stop = 1;
}

static unsigned int read_u32(const unsigned char *p)
{
    return ((unsigned int)p[0] << 24) | ((unsigned int)p[1] << 16) |
           ((unsigned int)p[2] << 8) | (unsigned int)p[3];
}

static void write_u32(unsigned char *p, unsigned int v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

static int send_frame(nc_socket s, unsigned int status, const char *body, size_t len)
{
    unsigned char head[12];
    if (len > 0xFFFFFFFFu) return -1;
    write_u32(head, NC_RPC_MAGIC);
    write_u32(head + 4, status);
    write_u32(head + 8, (unsigned int)len);
    if (nc_net_send_all(s, head, sizeof(head)) != 0) return -1;
    if (len && nc_net_send_all(s, body, len) != 0) return -1;
    return 0;
}

static void send_status(nc_socket s, unsigned int status, const char *text)
{
    send_frame(s, status, text, strlen(text));
}

static char *read_blob(nc_socket s, unsigned int len)
{
    char *data = (char *)nc_xmalloc((size_t)len + 1);
    if (len && nc_net_recv_all(s, data, len) != 0) {
        free(data);
        return NULL;
    }
    data[len] = '\0';
    return data;
}

static void handle_render(nc_socket s, NcConfig *base_cfg)
{
    unsigned char head[8];
    if (nc_net_recv_all(s, head, sizeof(head)) != 0) return;
    if (read_u32(head) != NC_RPC_MAGIC) {
        send_status(s, 2, "bad magic");
        return;
    }

    unsigned int header_len = read_u32(head + 4);
    if (header_len > NC_RPC_MAX_HEADER) {
        send_status(s, 2, "header too large");
        return;
    }
    char *header = read_blob(s, header_len);
    if (!header) return;

    unsigned char len_buf[4];
    if (nc_net_recv_all(s, len_buf, sizeof(len_buf)) != 0) {
        free(header);
        return;
    }
    unsigned int body_len = read_u32(len_buf);
    if (body_len > NC_RPC_MAX_BODY) {
        free(header);
        send_status(s, 2, "body too large");
        return;
    }
    char *body = read_blob(s, body_len);
    if (!body) {
        free(header);
        return;
    }

    NcArena arena;
    nc_arena_init(&arena);

    char *json_err = NULL;
    NcJson *root = nc_json_parse(&arena, header, header_len, &json_err);
    if (!root || root->type != NC_JSON_OBJECT) {
        send_status(s, 2, json_err ? json_err : "header must be a JSON object");
        goto done;
    }

    const char *op = nc_json_get_string(nc_json_get(root, "op"), "render");
    if (nc_strieq(op, "ping")) {
        send_status(s, 0, "pong");
        goto done;
    }
    if (nc_strieq(op, "version")) {
        send_status(s, 0, NC_VERSION);
        goto done;
    }
    if (!nc_strieq(op, "render")) {
        send_status(s, 2, "unknown op");
        goto done;
    }

    NcConfig cfg = *base_cfg;
    cfg.arena = &arena;
    cfg.links = NULL;
    cfg.link_count = 0;

    NcJson *links = nc_json_get(root, "links");
    if (links && links->type != NC_JSON_NULL) {
        char *link_err = NULL;
        if (nc_config_links_json(&cfg, links, &link_err) != 0) {
            send_status(s, 2, link_err ? link_err : "links must be an object");
            goto done;
        }
    }

    NcParser *p = nc_parser_new(&arena, &cfg, "inline.nomen");
    NcDoc *doc = nc_parse(p, body, body_len);
    if (!doc) {
        send_status(s, 1, "");
        goto done;
    }

    char *html = nc_render_html(p, doc, 0);
    size_t html_len = strlen(html);
    if (html_len > NC_RPC_MAX_RESPONSE) {
        free(html);
        send_status(s, 2, "response too large");
        goto done;
    }
    send_frame(s, p->diags.errors > 0 ? 1 : 0, html, html_len);
    free(html);

done:
    nc_arena_free(&arena);
    free(body);
    free(header);
}

typedef struct DaemonWorker {
    nc_socket ls;
    NcConfig *cfg;
} DaemonWorker;

static void *daemon_worker(void *raw)
{
    DaemonWorker *w = (DaemonWorker *)raw;
    while (!g_daemon_stop) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(w->ls, &rfds);
        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 500000;
        int sel = select((int)(w->ls + 1), &rfds, NULL, NULL, &tv);
        if (sel <= 0) continue;

        struct sockaddr_in peer;
        socklen_t plen = (socklen_t)sizeof(peer);
        nc_socket cs = accept(w->ls, (struct sockaddr *)&peer, &plen);
        if (cs == NC_INVALID) continue;

        nc_net_set_nonblocking(cs, 0);
        nc_net_set_timeout_ms(cs, 30000);
        nc_net_set_nodelay(cs);
        handle_render(cs, w->cfg);
        nc_close_socket(cs);
    }
    return NULL;
}

int nc_daemon_run(NcConfig *cfg, const char *root_arg, const NcDaemonOptions *opts)
{
    if (nc_net_global_init() != 0) {
        fputs("nomencode: cannot initialize the network stack\n", stderr);
        return 1;
    }
#ifndef _WIN32
    signal(SIGPIPE, SIG_IGN);
#endif
    signal(SIGINT, on_daemon_signal);
#ifdef SIGTERM
    signal(SIGTERM, on_daemon_signal);
#endif

    NcArena arena;
    nc_arena_init(&arena);
    char *root = nc_path_abs(&arena, root_arg && root_arg[0] ? root_arg : ".");

    nc_socket ls = NC_INVALID;
    char *endpoint = NULL;
    if (opts && opts->socket_path && opts->socket_path[0]) {
        char *err = NULL;
        ls = nc_net_listen_unix(&arena, opts->socket_path, &err);
        if (ls == NC_INVALID) {
            fprintf(stderr, "nomencode: %s\n", err ? err : "cannot create the socket");
            nc_arena_free(&arena);
            nc_net_global_cleanup();
            return 2;
        }
        endpoint = nc_arena_printf(&arena, "unix:%s", opts->socket_path);
    } else {
        int port = opts ? opts->port : 0;
        const char *host = opts && opts->host && opts->host[0] ? opts->host : "127.0.0.1";
        int actual = 0;
        ls = nc_net_listen_tcp(host, port, &actual);
        if (ls == NC_INVALID) {
            fprintf(stderr, "nomencode: cannot bind %s:%d\n", host, port);
            nc_arena_free(&arena);
            nc_net_global_cleanup();
            return 2;
        }
        endpoint = nc_arena_printf(&arena, "tcp://%s:%d", host, actual);
    }

    int workers = opts && opts->workers > 0 ? opts->workers
                : (cfg && cfg->serve_workers > 0 ? cfg->serve_workers : 4);

    if (!opts || !opts->quiet) {
        printf("NomenCode render daemon: %s (root: %s, workers: %d)\n",
               endpoint, root, workers);
        fflush(stdout);
    }

    DaemonWorker worker;
    worker.ls = ls;
    worker.cfg = cfg;

    nc_net_set_nonblocking(ls, 1);
    nc_plat_run_threads(workers, daemon_worker, &worker);

    nc_close_socket(ls);
#ifndef _WIN32
    if (opts && opts->socket_path && opts->socket_path[0]) unlink(opts->socket_path);
#endif
    nc_arena_free(&arena);
    nc_net_global_cleanup();
    return 0;
}
