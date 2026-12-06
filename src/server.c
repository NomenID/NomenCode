/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#include "server.h"
#include "parser.h"
#include "render.h"
#include "platform.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <signal.h>
#include <time.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
typedef SOCKET nc_socket;
#define NC_INVALID INVALID_SOCKET
#define nc_close_socket closesocket
#else
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/select.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <netdb.h>
#include <errno.h>
typedef int nc_socket;
#define NC_INVALID (-1)
#define nc_close_socket close
#endif

static const char FAVICON_LINK[] =
    "<link rel=\"icon\" type=\"image/svg+xml\" href=\"data:image/svg+xml;base64,"
    "PHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCA1MTIgNTEyIiB3aWR0aD0iNTEyIiBoZWlnaHQ9IjUxMiIgcm9sZT0iaW1nIiBhcmlhLWxhYmVsPSJOb21lbkNvZGUiPgogIDxyZWN0IHdpZHRoPSI1MTIiIGhlaWdodD0iNTEyIiByeD0iMTEyIiBmaWxsPSIjMGQxMTE3Ii8+CiAgPHBhdGggZD0iTTE3NSAzNDhWMTcwbDE2MiAxNzhWMTcwIiBmaWxsPSJub25lIiBzdHJva2U9IiNlNmVkZjMiIHN0cm9rZS13aWR0aD0iMzIiIHN0cm9rZS1saW5lY2FwPSJyb3VuZCIgc3Ryb2tlLWxpbmVqb2luPSJyb3VuZCIvPgogIDxwYXRoIGQ9Ik0xNTAgMTIwQzEyNiAxMjAgMTI2IDE0NCAxMjYgMTcyVjIxNkMxMjYgMjQwIDExMCAyNTYgOTIgMjU2QzExMCAyNTYgMTI2IDI3MiAxMjYgMjk2VjM0MEMxMjYgMzY4IDEyNiAzOTIgMTUwIDM5MiIgZmlsbD0ibm9uZSIgc3Ryb2tlPSIjN2FhMmY3IiBzdHJva2Utd2lkdGg9IjMwIiBzdHJva2UtbGluZWNhcD0icm91bmQiIHN0cm9rZS1saW5lam9pbj0icm91bmQiLz4KICA8cGF0aCBkPSJNMzYyIDEyMEMzODYgMTIwIDM4NiAxNDQgMzg2IDE3MlYyMTZDMzg2IDI0MCA0MDIgMjU2IDQyMCAyNTZDNDAyIDI1NiAzODYgMjcyIDM4NiAyOTZWMzQwQzM4NiAzNjggMzg2IDM5MiAzNjIgMzkyIiBmaWxsPSJub25lIiBzdHJva2U9IiM3YWEyZjciIHN0cm9rZS13aWR0aD0iMzAiIHN0cm9rZS1saW5lY2FwPSJyb3VuZCIgc3Ryb2tlLWxpbmVqb2luPSJyb3VuZCIvPgo8L3N2Zz4K"
    "\">\n";

static volatile sig_atomic_t g_stop = 0;

static void on_signal(int sig)
{
    (void)sig;
    g_stop = 1;
}

static int send_all(nc_socket s, const char *data, size_t len)
{
    size_t off = 0;
    while (off < len) {
        int n = (int)send(s, data + off, (int)(len - off), 0);
        if (n <= 0) return -1;
        off += (size_t)n;
    }
    return 0;
}

static void send_response(nc_socket s, int status, const char *reason, const char *type,
                          const char *body, size_t len, int head_only, const char *extra)
{
    char header[1024];
    int n = snprintf(header, sizeof(header),
                     "HTTP/1.1 %d %s\r\n"
                     "Content-Type: %s\r\n"
                     "Content-Length: %lu\r\n"
                     "Cache-Control: no-cache\r\n"
                     "X-Content-Type-Options: nosniff\r\n"
                     "Connection: close\r\n"
                     "%s"
                     "\r\n",
                     status, reason, type, (unsigned long)len, extra ? extra : "");
    if (n < 0) return;
    send_all(s, header, (size_t)n);
    if (!head_only && len) send_all(s, body, len);
}

static void send_text(nc_socket s, int status, const char *reason, const char *text, int head_only)
{
    send_response(s, status, reason, "text/plain; charset=utf-8", text, strlen(text), head_only, NULL);
}

static const char *mime_for(const char *path)
{
    const char *ext = nc_extension(path);
    if (nc_strieq(ext, ".html") || nc_strieq(ext, ".htm")) return "text/html; charset=utf-8";
    if (nc_strieq(ext, ".css")) return "text/css; charset=utf-8";
    if (nc_strieq(ext, ".js") || nc_strieq(ext, ".mjs")) return "text/javascript; charset=utf-8";
    if (nc_strieq(ext, ".json")) return "application/json; charset=utf-8";
    if (nc_strieq(ext, ".xml")) return "application/xml; charset=utf-8";
    if (nc_strieq(ext, ".txt") || nc_strieq(ext, ".md")) return "text/plain; charset=utf-8";
    if (nc_strieq(ext, ".svg")) return "image/svg+xml";
    if (nc_strieq(ext, ".png")) return "image/png";
    if (nc_strieq(ext, ".jpg") || nc_strieq(ext, ".jpeg")) return "image/jpeg";
    if (nc_strieq(ext, ".gif")) return "image/gif";
    if (nc_strieq(ext, ".webp")) return "image/webp";
    if (nc_strieq(ext, ".ico")) return "image/x-icon";
    if (nc_strieq(ext, ".woff")) return "font/woff";
    if (nc_strieq(ext, ".woff2")) return "font/woff2";
    if (nc_strieq(ext, ".ttf")) return "font/ttf";
    if (nc_strieq(ext, ".otf")) return "font/otf";
    if (nc_strieq(ext, ".pdf")) return "application/pdf";
    if (nc_strieq(ext, ".mp4")) return "video/mp4";
    if (nc_strieq(ext, ".webm")) return "video/webm";
    if (nc_strieq(ext, ".mp3")) return "audio/mpeg";
    if (nc_strieq(ext, ".wasm")) return "application/wasm";
    if (nc_strieq(ext, ".map")) return "application/json";
    return "application/octet-stream";
}

static int hex_digit(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static char *url_decode(NcArena *a, const char *s)
{
    NcBuf b;
    nc_buf_init(&b);
    while (*s) {
        if (*s == '%' && s[1] && s[2]) {
            int h1 = hex_digit((unsigned char)s[1]);
            int h2 = hex_digit((unsigned char)s[2]);
            if (h1 >= 0 && h2 >= 0) {
                unsigned char c = (unsigned char)((h1 << 4) | h2);
                if (c != 0) nc_buf_putc(&b, (char)c);
                s += 3;
                continue;
            }
        }
        if (*s == '\\') nc_buf_putc(&b, '/');
        else nc_buf_putc(&b, *s);
        s++;
    }
    char *out = nc_arena_strdup(a, b.data ? b.data : "");
    nc_buf_free(&b);
    return out;
}

static int path_blocked(const char *path)
{
    if (!path) return 1;
    const char *p = path;
    while (*p) {
        while (*p == '/') p++;
        const char *start = p;
        while (*p && *p != '/') p++;
        size_t n = (size_t)(p - start);
        if (n == 0) continue;
        if (start[0] == '.') {
            if (!(n == 1 && start[0] == '.')) return 1;
        }
        if (n == strlen("nomencode.config.json") &&
            nc_strncmp_ci(start, "nomencode.config.json", n) == 0) return 1;
    }
    return 0;
}

static int path_under_root(const char *path, const char *root)
{
    size_t n = strlen(root);
    if (n == 0) return 0;
    if (n == 1 && root[0] == '/') return path[0] == '/';
    if (strncmp(path, root, n) != 0) return 0;
    if (root[n - 1] == '/') return 1;
    if (path[n] == '\0' || path[n] == '/') return 1;
    return 0;
}

static void html_escape(NcBuf *b, const char *s)
{
    while (*s) {
        switch (*s) {
        case '&': nc_buf_puts(b, "&amp;"); break;
        case '<': nc_buf_puts(b, "&lt;"); break;
        case '>': nc_buf_puts(b, "&gt;"); break;
        case '"': nc_buf_puts(b, "&quot;"); break;
        default: nc_buf_putc(b, *s); break;
        }
        s++;
    }
}

typedef struct ListCtx {
    NcArena *a;
    const char *dir;
    NcBuf items;
} ListCtx;

static int list_cb(const char *name, void *ud)
{
    ListCtx *ctx = (ListCtx *)ud;
    if (name[0] == '.') return 0;
    if (nc_strncmp_ci(name, "nomencode.config.json", strlen("nomencode.config.json")) == 0) return 0;
    char *full = nc_join_path(ctx->a, ctx->dir, name);
    int is_dir = nc_path_is_dir(full);
    nc_buf_puts(&ctx->items, "<li><a href=\"");
    nc_url_path_encode(&ctx->items, name);
    if (is_dir) nc_buf_putc(&ctx->items, '/');
    nc_buf_puts(&ctx->items, "\">");
    html_escape(&ctx->items, name);
    if (is_dir) nc_buf_putc(&ctx->items, '/');
    nc_buf_puts(&ctx->items, "</a></li>\n");
    return 0;
}

static void serve_directory(nc_socket s, NcArena *a, const char *dir, const char *url, int head_only)
{
    ListCtx ctx;
    ctx.a = a;
    ctx.dir = dir;
    nc_buf_init(&ctx.items);
    nc_plat_list_dir(dir, list_cb, &ctx);

    NcBuf page;
    nc_buf_init(&page);
    nc_buf_puts(&page, "<!doctype html>\n<html lang=\"en\"><head><meta charset=\"utf-8\">");
    nc_buf_puts(&page, "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">");
    nc_buf_puts(&page, FAVICON_LINK);
    nc_buf_puts(&page, "<title>Index of ");
    html_escape(&page, url);
    nc_buf_puts(&page, "</title><style>body{font:16px/1.6 -apple-system,\"Segoe UI\",sans-serif;"
                       "max-width:760px;margin:40px auto;padding:0 20px;color:#1f2328}"
                       "a{color:#3168d9;text-decoration:none}a:hover{text-decoration:underline}"
                       "ul{list-style:none;padding:0}li{padding:4px 0}</style></head><body><h1>Index of ");
    html_escape(&page, url);
    nc_buf_puts(&page, "</h1><ul>\n");
    if (url[1]) nc_buf_puts(&page, "<li><a href=\"../\">../</a></li>\n");
    nc_buf_putn(&page, ctx.items.data ? ctx.items.data : "", ctx.items.len);
    nc_buf_puts(&page, "</ul></body></html>\n");

    send_response(s, 200, "OK", "text/html; charset=utf-8", page.data, page.len, head_only, NULL);
    nc_buf_free(&page);
    nc_buf_free(&ctx.items);
}

static void serve_file(nc_socket s, const char *path, int head_only)
{
    FILE *f = nc_plat_fopen(path, "rb");
    if (!f) {
        send_text(s, 403, "Forbidden", "Forbidden\n", head_only);
        return;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size < 0) {
        fclose(f);
        send_text(s, 500, "Internal Server Error", "read error\n", head_only);
        return;
    }

    char header[1024];
    int n = snprintf(header, sizeof(header),
                     "HTTP/1.1 200 OK\r\n"
                     "Content-Type: %s\r\n"
                     "Content-Length: %ld\r\n"
                     "Cache-Control: no-cache\r\n"
                     "X-Content-Type-Options: nosniff\r\n"
                     "Connection: close\r\n"
                     "\r\n",
                     mime_for(path), size);
    if (n < 0) {
        fclose(f);
        return;
    }
    send_all(s, header, (size_t)n);
    if (!head_only) {
        char buf[16384];
        size_t got;
        while ((got = fread(buf, 1, sizeof(buf), f)) > 0) {
            if (send_all(s, buf, got) != 0) break;
        }
    }
    fclose(f);
}

static void error_page(nc_socket s, NcParser *p, const char *path, int head_only)
{
    NcBuf b;
    nc_buf_init(&b);
    nc_buf_puts(&b, "<!doctype html>\n<html lang=\"en\"><head><meta charset=\"utf-8\">");
    nc_buf_puts(&b, "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">");
    nc_buf_puts(&b, FAVICON_LINK);
    nc_buf_puts(&b, "<title>NomenCode error</title><style>body{font:16px/1.6 -apple-system,"
                    "\"Segoe UI\",sans-serif;max-width:860px;margin:40px auto;padding:0 20px;color:#1f2328}"
                    "pre{background:#f6f8fa;border:1px solid #e5e7eb;padding:16px;border-radius:6px;"
                    "white-space:pre-wrap;font:14px/1.6 ui-monospace,Consolas,monospace}"
                    ".e{color:#b42318}.w{color:#9a6700}</style></head><body><h1>NomenCode error</h1><p>");
    html_escape(&b, path);
    nc_buf_puts(&b, "</p><pre>");
    NcDiag *d = p->diags.head;
    while (d) {
        char line[64];
        snprintf(line, sizeof(line), "%d:%d: ", d->line, d->col);
        nc_buf_puts(&b, d->severity == NC_SEVERITY_ERROR ? "<span class=\"e\">" : "<span class=\"w\">");
        html_escape(&b, line);
        html_escape(&b, d->message);
        nc_buf_puts(&b, "</span>\n");
        d = d->next;
    }
    nc_buf_puts(&b, "</pre></body></html>\n");

    send_response(s, 500, "Internal Server Error", "text/html; charset=utf-8",
                  b.data ? b.data : "", b.len, head_only, NULL);
    nc_buf_free(&b);
}

static char *with_favicon(const char *html)
{
    const char *head = strstr(html, "<head>");
    if (!head) return nc_xstrdup(html);
    head += strlen("<head>");
    NcBuf out;
    nc_buf_init(&out);
    nc_buf_putn(&out, html, (size_t)(head - html));
    nc_buf_puts(&out, FAVICON_LINK);
    nc_buf_puts(&out, head);
    return nc_buf_take(&out);
}

static void serve_nomen(nc_socket s, NcConfig *cfg, const char *path, int head_only)
{
    NcArena arena;
    nc_arena_init(&arena);
    NcParser *p = nc_parser_new(&arena, cfg, path);
    NcDoc *doc = nc_parse_file(p, path);
    if (!doc) {
        error_page(s, p, path, head_only);
        nc_arena_free(&arena);
        return;
    }
    char *html = nc_render_html(p, doc, 1);
    if (doc->redirect && doc->redirect[0]) {
        char extra[1024];
        snprintf(extra, sizeof(extra), "Location: %s\r\n", doc->redirect);
        send_response(s, 302, "Found", "text/plain; charset=utf-8", "", 0, head_only, extra);
        free(html);
        nc_arena_free(&arena);
        return;
    }
    if (p->diags.errors > 0) {
        error_page(s, p, path, head_only);
        free(html);
        nc_arena_free(&arena);
        return;
    }
    char *page = with_favicon(html);
    free(html);
    send_response(s, 200, "OK", "text/html; charset=utf-8", page, strlen(page), head_only, NULL);
    free(page);
    nc_arena_free(&arena);
}

static int try_index(NcArena *a, NcConfig *cfg, const char *dir, char **out)
{
    int i;
    for (i = 0; i < cfg->index_count; i++) {
        char *candidate = nc_join_path(a, dir, cfg->index_files[i]);
        if (nc_path_is_file(candidate)) {
            *out = candidate;
            return 1;
        }
    }
    return 0;
}

static void handle_request(nc_socket s, NcConfig *cfg, const char *root)
{
    char req[16384];
    size_t used = 0;
    for (;;) {
        if (used + 2 >= sizeof(req)) break;
        int n = (int)recv(s, req + used, (int)(sizeof(req) - used - 1), 0);
        if (n <= 0) return;
        used += (size_t)n;
        req[used] = '\0';
        if (strstr(req, "\r\n\r\n") || strstr(req, "\n\n")) break;
    }

    req[used] = '\0';
    char method[16];
    char target[4096];
    char version[32];
    if (sscanf(req, "%15s %4095s %31s", method, target, version) != 3) {
        send_text(s, 400, "Bad Request", "Bad Request\n", 0);
        return;
    }
    int head_only = nc_strieq(method, "HEAD");
    if (!nc_strieq(method, "GET") && !head_only) {
        send_text(s, 405, "Method Not Allowed", "Method Not Allowed\n", 0);
        return;
    }

    NcArena arena;
    nc_arena_init(&arena);
    char *decoded = url_decode(&arena, target);
    char *q = strchr(decoded, '?');
    if (q) *q = '\0';

    if (decoded[0] != '/') {
        send_text(s, 400, "Bad Request", "Bad Request\n", head_only);
        nc_arena_free(&arena);
        return;
    }
    if (path_blocked(decoded)) {
        send_text(s, 404, "Not Found", "Not Found\n", head_only);
        nc_arena_free(&arena);
        return;
    }

    char *rel = decoded + 1;
    char *full = nc_join_path(&arena, root, rel);
    if (!path_under_root(full, root)) {
        send_text(s, 403, "Forbidden", "Forbidden\n", head_only);
        nc_arena_free(&arena);
        return;
    }

    char *file = NULL;
    if (nc_path_is_dir(full)) {
        if (!try_index(&arena, cfg, full, &file)) {
            serve_directory(s, &arena, full, decoded, head_only);
            nc_arena_free(&arena);
            return;
        }
    } else if (nc_path_is_file(full)) {
        file = full;
    } else {
        const char *ext = nc_extension(full);
        if (!ext[0]) {
            char *try1 = nc_arena_printf(&arena, "%s.nomen", full);
            if (nc_path_is_file(try1)) file = try1;
            if (!file) {
                char *try2 = nc_arena_printf(&arena, "%s/index.nomen", full);
                if (nc_path_is_file(try2)) file = try2;
            }
            if (!file) {
                char *try3 = nc_arena_printf(&arena, "%s.html", full);
                if (nc_path_is_file(try3)) file = try3;
            }
            if (!file) {
                char *try4 = nc_arena_printf(&arena, "%s/index.html", full);
                if (nc_path_is_file(try4)) file = try4;
            }
        }
    }

    if (!file) {
        send_text(s, 404, "Not Found", "Not Found\n", head_only);
        nc_arena_free(&arena);
        return;
    }

    if (nc_endswith_ci(file, ".nomen")) {
        serve_nomen(s, cfg, file, head_only);
    } else {
        serve_file(s, file, head_only);
    }
    nc_arena_free(&arena);
}

static nc_socket bind_listener(const char *host, int port, int *actual)
{
    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", port);

    struct addrinfo hints;
    struct addrinfo *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;
    if (getaddrinfo(host, port_str, &hints, &res) != 0 || !res) return NC_INVALID;

    nc_socket ls = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (ls == NC_INVALID) {
        freeaddrinfo(res);
        return NC_INVALID;
    }
    int yes = 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, (const char *)&yes, sizeof(yes));
    if (bind(ls, res->ai_addr, (int)res->ai_addrlen) != 0 || listen(ls, 32) != 0) {
        nc_close_socket(ls);
        freeaddrinfo(res);
        return NC_INVALID;
    }
    freeaddrinfo(res);

    *actual = port;
    struct sockaddr_in bound;
    memset(&bound, 0, sizeof(bound));
    socklen_t blen = (socklen_t)sizeof(bound);
    if (getsockname(ls, (struct sockaddr *)&bound, &blen) == 0) {
        *actual = ntohs(bound.sin_port);
    }
    return ls;
}

static const char *browse_host(const char *host)
{
    if (!host || !host[0] || nc_streq(host, "0.0.0.0") || nc_streq(host, "::") ||
        nc_streq(host, "[::]")) {
        return "127.0.0.1";
    }
    return host;
}

static char *write_state(NcArena *a, const char *dir, int port)
{
    if (!dir || !dir[0] || nc_plat_make_dirs(dir) != 0) return NULL;
    char *path = nc_arena_printf(a, "%s/server-%ld.json", dir, nc_plat_pid());
    char body[128];
    snprintf(body, sizeof(body), "{\"pid\":%ld,\"port\":%d}\n", nc_plat_pid(), port);
    char *err = NULL;
    if (nc_write_file(path, body, strlen(body), &err) != 0) {
        free(err);
        return NULL;
    }
    return path;
}

int nc_server_run_options(NcConfig *cfg, const char *root_arg, const NcServeOptions *opts)
{
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fputs("nomencode: cannot initialize winsock\n", stderr);
        return 1;
    }
#else
    signal(SIGPIPE, SIG_IGN);
#endif
    signal(SIGINT, on_signal);
#ifdef SIGTERM
    signal(SIGTERM, on_signal);
#endif

    const char *host = opts && opts->host && opts->host[0] ? opts->host
                     : (cfg && cfg->host && cfg->host[0] ? cfg->host : "127.0.0.1");
    int want = opts && opts->port > 0 ? opts->port : (cfg && cfg->port > 0 ? cfg->port : 32919);

    NcArena arena;
    nc_arena_init(&arena);
    char *root = nc_path_abs(&arena, root_arg && root_arg[0] ? root_arg : ".");
    size_t root_len = strlen(root);
    if (root_len > 1 && root[root_len - 1] == '/' && !(root_len == 3 && root[1] == ':')) {
        root[root_len - 1] = '\0';
    }

    int actual = 0;
    nc_socket ls = bind_listener(host, want, &actual);
    int fell_back = 0;
    if (ls == NC_INVALID && want > 0 && opts && opts->fallback_if_busy) {
        fell_back = 1;
        ls = bind_listener(host, 0, &actual);
    }
    if (ls == NC_INVALID) {
        fprintf(stderr, "nomencode: cannot bind %s:%d\n", host, want);
        nc_arena_free(&arena);
#ifdef _WIN32
        WSACleanup();
#endif
        return 1;
    }

    char page_url[4096];
    page_url[0] = '\0';
    if (opts && opts->page && opts->page[0]) {
        snprintf(page_url, sizeof(page_url), "http://%s:%d%s", browse_host(host), actual, opts->page);
    }

    if (!opts || !opts->quiet) {
        printf("NomenCode server: http://%s:%d/  (root: %s)\n", host, actual, root);
        if (page_url[0]) printf("Page: %s\n", page_url);
        fflush(stdout);
    }

    if (fell_back) {
        char note[1200];
        if (page_url[0]) {
            snprintf(note, sizeof(note),
                     "Port %d is already in use. NomenCode is serving on %s instead.",
                     want, page_url);
        } else {
            snprintf(note, sizeof(note),
                     "Port %d is already in use. NomenCode is serving on port %d instead.",
                     want, actual);
        }
        nc_plat_notify(note);
    }

    if (opts && opts->launch_browser && page_url[0] && nc_plat_open_url(page_url) != 0) {
        char note[1200];
        snprintf(note, sizeof(note), "Could not open a browser. Open %s", page_url);
        nc_plat_notify(note);
    }

    char *state = opts && opts->state_dir ? write_state(&arena, opts->state_dir, actual) : NULL;

    while (!g_stop) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(ls, &rfds);
        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 500000;
        int sel = select((int)(ls + 1), &rfds, NULL, NULL, &tv);
        if (sel <= 0) continue;
        struct sockaddr_in peer;
        socklen_t plen = (socklen_t)sizeof(peer);
        nc_socket cs = accept(ls, (struct sockaddr *)&peer, &plen);
        if (cs == NC_INVALID) continue;
#ifdef _WIN32
        DWORD timeout = 10000;
        setsockopt(cs, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout, sizeof(timeout));
#else
        struct timeval rtv;
        rtv.tv_sec = 10;
        rtv.tv_usec = 0;
        setsockopt(cs, SOL_SOCKET, SO_RCVTIMEO, &rtv, sizeof(rtv));
#endif
        handle_request(cs, cfg, root);
        nc_close_socket(cs);
    }

    nc_close_socket(ls);
    if (state) nc_plat_remove_file(state);
    nc_arena_free(&arena);
#ifdef _WIN32
    WSACleanup();
#endif
    return 0;
}

int nc_server_run(NcConfig *cfg, const char *root, const char *host, int port)
{
    NcServeOptions opts;
    memset(&opts, 0, sizeof(opts));
    opts.host = host;
    opts.port = port;
    return nc_server_run_options(cfg, root, &opts);
}
