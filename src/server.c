/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#include "server.h"
#include "parser.h"
#include "render.h"
#include "platform.h"
#include "state.h"
#include "net.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <signal.h>
#include <time.h>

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
    return nc_net_send_all(s, data, len);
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

static const char *status_reason(int status)
{
    switch (status) {
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 410: return "Gone";
    case 429: return "Too Many Requests";
    case 451: return "Unavailable For Legal Reasons";
    case 500: return "Internal Server Error";
    default: return "Denied";
    }
}

static int static_allowed(const NcConfig *cfg, const char *path)
{
    if (nc_endswith_ci(path, ".nomen")) return 1;
    if (!cfg || !cfg->serve_static) return 0;
    if (cfg->static_ext_count == 0) return 1;
    const char *ext = nc_extension(path);
    int i;
    for (i = 0; i < cfg->static_ext_count; i++) {
        if (nc_strieq(ext, cfg->static_exts[i])) return 1;
    }
    return 0;
}

static void send_denied(nc_socket s, const NcConfig *cfg, int head_only)
{
    int status = cfg && cfg->denied_status ? cfg->denied_status : 404;
    const char *body = cfg && cfg->denied_body ? cfg->denied_body : "Not Found\n";
    send_response(s, status, status_reason(status), "text/plain; charset=utf-8",
                  body, strlen(body), head_only, NULL);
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
    NcConfig *cfg;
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
    if (!is_dir && !static_allowed(ctx->cfg, full)) return 0;
    nc_buf_puts(&ctx->items, "<li><a href=\"");
    nc_url_path_encode(&ctx->items, name);
    if (is_dir) nc_buf_putc(&ctx->items, '/');
    nc_buf_puts(&ctx->items, "\">");
    html_escape(&ctx->items, name);
    if (is_dir) nc_buf_putc(&ctx->items, '/');
    nc_buf_puts(&ctx->items, "</a></li>\n");
    return 0;
}

static void serve_directory(nc_socket s, NcArena *a, NcConfig *cfg, const char *dir,
                            const char *url, int head_only)
{
    ListCtx ctx;
    ctx.a = a;
    ctx.cfg = cfg;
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

static char *with_head_tags(const char *html, const char *extra)
{
    const char *head = strstr(html, "<head>");
    if (!head) return nc_xstrdup(html);
    head += strlen("<head>");
    NcBuf out;
    nc_buf_init(&out);
    nc_buf_putn(&out, html, (size_t)(head - html));
    nc_buf_puts(&out, FAVICON_LINK);
    if (extra && extra[0]) nc_buf_puts(&out, extra);
    nc_buf_puts(&out, head);
    return nc_buf_take(&out);
}

static char *find_fallback(NcArena *a, NcConfig *cfg, const char *full, int *denied);

/* Collect {link:...} targets from raw page text the same way the parser reads
   them (lowercase "{link:", first | or } delimiter) and resolve each one
   against the served tree, relative to the page directory. A target that names
   an existing, servable file maps to itself; everything else is left
   unresolved and stays a red link. Returns an arena array of NcLink plus the
   count, or NULL when nothing resolves. */
static NcLink *resolve_page_links(NcArena *a, NcConfig *cfg, const char *root,
                                  const char *page_path, const char *text,
                                  int *out_count)
{
    *out_count = 0;
    const char *names[64];
    int n = 0;
    int i;
    const char *p = text;
    while (p && *p && n < 64) {
        const char *start = strstr(p, "{link:");
        if (!start) break;
        const char *t = start + 6;
        while (*t == ' ' || *t == '\t') t++;
        const char *end = t;
        while (*end && *end != '|' && *end != '}') end++;
        if (end == t || *end == '\0') {
            p = end;
            continue;
        }
        size_t len = (size_t)(end - t);
        while (len > 0 && (t[len - 1] == ' ' || t[len - 1] == '\t')) len--;
        if (len == 0) {
            p = end;
            continue;
        }
        char *target = nc_arena_strndup(a, t, len);
        int seen = 0;
        for (i = 0; i < n; i++) {
            if (nc_streq(names[i], target)) {
                seen = 1;
                break;
            }
        }
        if (!seen) names[n++] = target;
        p = end;
    }
    if (n == 0) return NULL;

    char *dir = nc_dirname(a, page_path);
    NcLink *out = (NcLink *)nc_arena_alloc(a, sizeof(NcLink) * (size_t)n);
    int count = 0;
    for (i = 0; i < n; i++) {
        const char *target = names[i];
        if (target[0] == '/' || target[0] == '#' || target[0] == '?' ||
            nc_startswith(target, "plugin:") || nc_link_lookup(cfg, target, NULL)) {
            continue;
        }
        char *path = nc_arena_strdup(a, target);
        char *hash = strchr(path, '#');
        if (hash) *hash = '\0';
        char *query = strchr(path, '?');
        if (query) *query = '\0';
        if (!path[0]) continue;
        char *cand = nc_join_path(a, dir, path);
        if (!path_under_root(cand, root)) continue;
        if (!nc_path_is_file(cand)) {
            const char *ext = nc_extension(cand);
            if (ext[0]) continue;
            int denied = 0;
            if (!find_fallback(a, cfg, cand, &denied)) continue;
        }
        if (!static_allowed(cfg, cand)) continue;
        out[count].from = (char *)target;
        out[count].to = (char *)target;
        count++;
    }
    *out_count = count;
    return count ? out : NULL;
}

static void serve_nomen(nc_socket s, NcConfig *cfg, const char *root,
                        const char *path, const char *page_url, int head_only)
{
    NcArena arena;
    nc_arena_init(&arena);

    size_t len = 0;
    char *read_err = NULL;
    char *text = nc_read_file(&arena, path, &len, &read_err);
    if (!text) {
        NcParser *p = nc_parser_new(&arena, cfg, path);
        nc_diag_error(p, 1, 1, "%s: %s", path, read_err ? read_err : "read failed");
        error_page(s, p, path, head_only);
        free(read_err);
        nc_arena_free(&arena);
        return;
    }
    free(read_err);

    /* Resolve {link:...} targets against the served tree and render with a
       per-request config copy carrying the resolved map. */
    int extra_count = 0;
    NcLink *page_links = resolve_page_links(&arena, cfg, root, path, text, &extra_count);
    NcConfig page_cfg = *cfg;
    if (page_links && extra_count > 0) {
        int total = cfg->link_count + extra_count;
        NcLink *merged = (NcLink *)nc_arena_alloc(&arena, sizeof(NcLink) * (size_t)total);
        int i;
        for (i = 0; i < cfg->link_count; i++) merged[i] = cfg->links[i];
        for (i = 0; i < extra_count; i++) merged[cfg->link_count + i] = page_links[i];
        page_cfg.links = merged;
        page_cfg.link_count = total;
    }

    NcParser *p = nc_parser_new(&arena, &page_cfg, path);
    NcDoc *doc = nc_parse(p, text, len);
    if (!doc) {
        error_page(s, p, path, head_only);
        nc_arena_free(&arena);
        return;
    }
    char *html = nc_render_html(p, doc, 1);
    if (p->diags.errors > 0) {
        error_page(s, p, path, head_only);
        free(html);
        nc_arena_free(&arena);
        return;
    }
    if (doc->redirect && doc->redirect[0]) {
        int status = doc->redirect_status ? doc->redirect_status : cfg->redirect_status;
        char extra[1024];
        snprintf(extra, sizeof(extra), "Location: %s\r\n", doc->redirect);
        send_response(s, status, status == 301 ? "Moved Permanently" : "Found",
                      "text/plain; charset=utf-8", "", 0, head_only, extra);
        free(html);
        nc_arena_free(&arena);
        return;
    }
    NcBuf meta;
    nc_buf_init(&meta);
    if (page_url && page_url[0]) {
        nc_buf_puts(&meta, "<meta property=\"og:url\" content=\"");
        nc_escape_html_attr(&meta, page_url);
        nc_buf_puts(&meta, "\">\n<meta name=\"nomencode_url\" content=\"");
        nc_escape_html_attr(&meta, page_url);
        nc_buf_puts(&meta, "\">\n");
    }
    char *page = with_head_tags(html, meta.data);
    free(html);
    send_response(s, 200, "OK", "text/html; charset=utf-8", page, strlen(page), head_only, NULL);
    free(page);
    nc_buf_free(&meta);
    nc_arena_free(&arena);
}

static int try_index(NcArena *a, NcConfig *cfg, const char *dir, char **out)
{
    int i;
    for (i = 0; i < cfg->index_count; i++) {
        char *candidate = nc_join_path(a, dir, cfg->index_files[i]);
        if (!static_allowed(cfg, candidate)) continue;
        if (nc_path_is_file(candidate)) {
            *out = candidate;
            return 1;
        }
    }
    return 0;
}

static char *find_fallback(NcArena *a, NcConfig *cfg, const char *full, int *denied)
{
    static const char *suffixes[] = {".nomen", "/index.nomen", ".html", "/index.html"};
    int i;
    for (i = 0; i < (int)(sizeof(suffixes) / sizeof(suffixes[0])); i++) {
        char *candidate = nc_arena_printf(a, "%s%s", full, suffixes[i]);
        if (!nc_path_is_file(candidate)) continue;
        if (!static_allowed(cfg, candidate)) {
            *denied = 1;
            continue;
        }
        return candidate;
    }
    return NULL;
}

static void handle_request(nc_socket s, NcConfig *cfg, const char *root, const char *base_url)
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
    int denied = 0;
    if (nc_path_is_dir(full)) {
        if (!try_index(&arena, cfg, full, &file)) {
            if (cfg->serve_list && cfg->serve_static) {
                serve_directory(s, &arena, cfg, full, decoded, head_only);
            } else {
                send_denied(s, cfg, head_only);
            }
            nc_arena_free(&arena);
            return;
        }
    } else if (nc_path_is_file(full)) {
        if (static_allowed(cfg, full)) file = full;
        else denied = 1;
    } else {
        const char *ext = nc_extension(full);
        if (!ext[0]) file = find_fallback(&arena, cfg, full, &denied);
    }

    if (!file) {
        if (denied) send_denied(s, cfg, head_only);
        else send_text(s, 404, "Not Found", "Not Found\n", head_only);
        nc_arena_free(&arena);
        return;
    }

    char *page_url = NULL;
    if (base_url && base_url[0]) {
        NcBuf pb;
        nc_buf_init(&pb);
        nc_buf_puts(&pb, base_url);
        nc_url_path_encode(&pb, decoded);
        page_url = nc_buf_take(&pb);
    }

    if (nc_endswith_ci(file, ".nomen")) {
        serve_nomen(s, cfg, root, file, page_url, head_only);
    } else {
        serve_file(s, file, head_only);
    }
    free(page_url);
    nc_arena_free(&arena);
}

static nc_socket bind_listener(const char *host, int port, int *actual)
{
    return nc_net_listen_tcp(host, port, actual);
}

static const char *browse_host(const char *host)
{
    if (!host || !host[0] || nc_streq(host, "0.0.0.0") || nc_streq(host, "::") ||
        nc_streq(host, "[::]")) {
        return "127.0.0.1";
    }
    return host;
}

typedef struct ServeWorker {
    nc_socket ls;
    NcConfig *cfg;
    const char *root;
    const char *base_url;
} ServeWorker;

static void *serve_worker(void *raw)
{
    ServeWorker *w = (ServeWorker *)raw;
    while (!g_stop) {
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

        /* A worker may lose the race to another worker; keep the client blocking. */
        nc_net_set_nonblocking(cs, 0);
        nc_net_set_timeout_ms(cs, 10000);
        nc_net_set_nodelay(cs);
        handle_request(cs, w->cfg, w->root, w->base_url);
        nc_close_socket(cs);
    }
    return NULL;
}

int nc_server_run_options(NcConfig *cfg, const char *root_arg, const NcServeOptions *opts)
{
    if (nc_net_global_init() != 0) {
        fputs("nomencode: cannot initialize the network stack\n", stderr);
        return 1;
    }
#ifndef _WIN32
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
    int fell_back = 0;
    int restarted = 0;
    nc_socket ls = NC_INVALID;
    NcBusyPolicy busy = opts ? opts->busy : NC_BUSY_FAIL;
    const char *state_dir = opts && opts->state_dir && opts->state_dir[0] ? opts->state_dir : NULL;
    const char *scan_dir = state_dir;
    if (!scan_dir && busy == NC_BUSY_RESTART) scan_dir = nc_state_dir(&arena);

    if (busy == NC_BUSY_RESTART && scan_dir) {
        NcServerInfo found;
        if (nc_state_find_port(&arena, scan_dir, want, &found)) {
            nc_plat_terminate(found.pid);
            nc_state_remove(found.path);
            restarted = 1;
        }
    }

    if (busy == NC_BUSY_ANOTHER) {
        ls = bind_listener(host, want, &actual);
        if (ls == NC_INVALID) {
            fell_back = 1;
            ls = bind_listener(host, 0, &actual);
        }
    } else {
        ls = bind_listener(host, want, &actual);
        if (ls == NC_INVALID && restarted) {
            int attempt;
            for (attempt = 0; attempt < 20 && ls == NC_INVALID; attempt++) {
                nc_plat_sleep_ms(100);
                ls = bind_listener(host, want, &actual);
            }
        }
    }

    if (ls == NC_INVALID) {
        if (!opts || !opts->quiet) {
            NcServerInfo found;
            memset(&found, 0, sizeof(found));
            int known = scan_dir && nc_state_find_port(&arena, scan_dir, want, &found);
            if (known) {
                fprintf(stderr, "nomencode: %s:%d is already serving %s (pid %ld)\n",
                        host, want, found.root && found.root[0] ? found.root : ".", found.pid);
            } else {
                fprintf(stderr, "nomencode: cannot bind %s:%d\n", host, want);
            }
            if (busy == NC_BUSY_FAIL) {
                fputs("  start another server:  --another\n", stderr);
                if (known) fputs("  replace the server:    --restart\n", stderr);
                fputs("  use another port:      --port <port>\n", stderr);
            }
        }
        nc_arena_free(&arena);
        nc_net_global_cleanup();
        return NC_SERVER_BUSY;
    }

    const char *shown_host = browse_host(host);
    char page_url[4096];
    page_url[0] = '\0';
    if (opts && opts->page && opts->page[0]) {
        snprintf(page_url, sizeof(page_url), "http://%s:%d%s", shown_host, actual, opts->page);
    }

    if (!opts || !opts->quiet) {
        printf("NomenCode server: http://%s:%d/  (root: %s)\n", shown_host, actual, root);
        if (page_url[0]) printf("Page: %s\n", page_url);
        fflush(stdout);
    }

    if (fell_back) {
        char note[4200];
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
        char note[4200];
        snprintf(note, sizeof(note), "Could not open a browser. Open %s", page_url);
        nc_plat_notify(note);
    }

    char *state = NULL;
    if (state_dir) {
        NcServerInfo info;
        memset(&info, 0, sizeof(info));
        info.pid = nc_plat_pid();
        info.port = actual;
        info.started = (long)time(NULL);
        info.host = host;
        info.root = root;
        info.page = opts && opts->page ? opts->page : "/";
        state = nc_state_write(&arena, state_dir, &info);
    }

    char *base_url = nc_arena_printf(&arena, "http://%s:%d", shown_host, actual);

    ServeWorker worker;
    worker.ls = ls;
    worker.cfg = cfg;
    worker.root = root;
    worker.base_url = base_url;

    int workers = opts && opts->workers > 0 ? opts->workers
                : (cfg && cfg->serve_workers > 0 ? cfg->serve_workers : 4);
    nc_net_set_nonblocking(ls, 1);
    nc_plat_run_threads(workers, serve_worker, &worker);

    nc_close_socket(ls);
    if (state) nc_state_remove(state);
    nc_arena_free(&arena);
    nc_net_global_cleanup();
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
