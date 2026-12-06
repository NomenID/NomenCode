/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#include "config.h"
#include "daemon.h"
#include "parser.h"
#include "render.h"
#include "convert.h"
#include "server.h"
#include "open.h"
#include "state.h"
#include "platform.h"
#include "version.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#endif

typedef struct Options {
    const char *config;
    const char *out;
    const char *host;
    const char *links;
    const char *static_ext;
    const char *deny_body;
    const char *socket_path;
    int port;
    int workers;
    int static_mode;
    int list_mode;
    int deny_status;
    int redirect_status;
    int strict;
    int quiet;
    int full;
    int force;
    int safe;
    int allow_modules;
    int allow_html;
    int no_browser;
    int gui;
    int another;
    int restart;
} Options;

static void usage(FILE *f)
{
    fputs(
        "nomencode " NC_VERSION " - NomenCode parser and converter\n"
        "\n"
        "Usage:\n"
        "  nomencode check <file|dir>...        Validate syntax and references\n"
        "  nomencode run <file>                 Parse and render once, report result\n"
        "  nomencode render <file> [--full]     Render NomenCode to HTML\n"
        "  nomencode ast <file>                 Print the syntax tree as JSON\n"
        "  nomencode md <file>                  Convert NomenCode to Markdown\n"
        "  nomencode from-md <file>             Convert Markdown to NomenCode\n"
        "  nomencode from-html <file>           Convert HTML to NomenCode\n"
        "  nomencode serve <dir>                Serve a directory over HTTP\n"
        "  nomencode daemon [dir]               Run the render daemon for other programs\n"
        "  nomencode open <file>                Serve and open a document in a browser\n"
        "  nomencode stop [pid]                 Stop one server, or all of them\n"
        "  nomencode status                     List running servers\n"
        "  nomencode config [path]              Show the effective configuration\n"
        "  nomencode init [dir]                 Write a starter nomencode.config.json\n"
        "  nomencode help [command]             Show help for a command\n"
        "  nomencode version                    Print the version\n"
        "\n"
        "Options:\n"
        "  --config <path>   Use a specific nomencode.config.json\n"
        "  --strict          Treat warnings as errors\n"
        "  --quiet           Hide warnings and success messages\n"
        "  --full            Wrap rendered HTML in a complete page\n"
        "  -o, --out <path>  Write output to a file (- for stdout)\n"
        "  --host <host>     Bind address for serve (default 127.0.0.1)\n"
        "  --port <port>     Port for serve and open (default 32919)\n"
        "  --socket <path>   Unix socket for daemon\n"
        "  --workers <n>     Render workers for serve and daemon (default 4)\n"
        "  --no-browser      Print the page URL without opening a browser\n"
        "  --desktop         Show the conflict dialog (used by the desktop launcher)\n"
        "  --gui             Same dialog switch for a command line\n"
        "  --another         Keep a running server and use a free port\n"
        "  --restart         Stop the server on the port, then start this one\n"
        "  --static <mode>   allow or deny non-.nomen files (default allow)\n"
        "  --static-ext <l>  Comma-separated extensions to allow (for example .css,.png)\n"
        "  --list <on|off>   Directory listings (default on)\n"
        "  --deny-status <n> Status for denied files (default 404)\n"
        "  --deny-body <s>   Body for denied files\n"
        "  --redirect-status <n>  Default @redirect status, 301 or 302 (default 302)\n"
        "  --force           Overwrite files for init\n"
        "  --safe            Ignore config files and disable templates and modules\n"
        "  --allow-modules   Run modules configured in the config file\n"
        "  --allow-html      Pass ::html blocks through without filtering (trusted files only)\n"
        "  --links <path>    JSON map from link target to href (render)\n"
        "\n"
        "Use '-' as <file> to read from standard input.\n",
        f);
}

static int command_usage(FILE *f, const char *cmd)
{
    if (nc_strieq(cmd, "check")) {
        fputs(
            "Usage: nomencode check <file|dir>... [--config <path>] [--strict] [--quiet]\n"
            "\n"
            "Parse files or every .nomen file under a directory and report syntax\n"
            "errors, unresolved templates, and unconfigured modules.\n"
            "\n"
            "  --strict   Treat warnings as errors\n"
            "  --quiet    Hide warnings and success messages\n\n", f);
        return 1;
    }
    if (nc_strieq(cmd, "run")) {
        fputs(
            "Usage: nomencode run <file> [--config <path>] [--strict] [--quiet]\n"
            "\n"
            "Parse and render one document, run templates and modules, then print a\n"
            "summary. The rendered HTML is discarded; use render to keep it.\n\n", f);
        return 1;
    }
    if (nc_strieq(cmd, "render")) {
        fputs(
            "Usage: nomencode render <file> [--full] [-o <path>] [--config <path>]\n"
            "\n"
            "Render NomenCode to HTML. Without --full the output is an HTML fragment.\n"
            "\n"
            "  --full         Wrap the output in a complete HTML page\n"
            "  -o, --out      Write to a file instead of stdout\n\n", f);
        return 1;
    }
    if (nc_strieq(cmd, "ast")) {
        fputs(
            "Usage: nomencode ast <file> [-o <path>] [--config <path>]\n"
            "\n"
            "Print the parsed document as a JSON syntax tree. Templates and modules\n"
            "are listed as nodes but are not executed.\n\n", f);
        return 1;
    }
    if (nc_strieq(cmd, "md")) {
        fputs(
            "Usage: nomencode md <file> [-o <path>] [--config <path>]\n"
            "\n"
            "Render a document as Markdown. Templates are expanded and modules run.\n"
            "Constructs without a Markdown form use inline HTML.\n\n", f);
        return 1;
    }
    if (nc_strieq(cmd, "from-md") || nc_strieq(cmd, "from-html")) {
        fprintf(f,
                "Usage: nomencode %s <file> [-o <path>]\n"
                "\n"
                "Convert %s to NomenCode and print the result.\n"
                "The conversion is best effort; some structures have no NomenCode form.\n\n",
                cmd, nc_strieq(cmd, "from-md") ? "Markdown" : "HTML");
        return 1;
    }
    if (nc_strieq(cmd, "serve")) {
        fputs(
            "Usage: nomencode serve <dir> [--host <host>] [--port <port>] [--workers <n>]\n"
            "       [--another | --restart] [--static allow|deny] [--static-ext <.ext,...>]\n"
            "       [--list on|off] [--deny-status <n>] [--deny-body <text>]\n"
            "\n"
            "Serve a directory over HTTP. .nomen files are rendered; other files are\n"
            "served unchanged unless the static policy denies them. The defaults come\n"
            "from the serve section of the config.\n"
            "\n"
            "  --workers <n>     Requests handled at the same time (default 4)\n"
            "  --another         Keep a server already on the port and use a free port\n"
            "  --restart         Stop the NomenCode server on the port, then start this one\n"
            "  --static deny     Serve only .nomen documents\n"
            "  --list off        Do not list directories without an index\n\n", f);
        return 1;
    }
    if (nc_strieq(cmd, "daemon")) {
        fputs(
            "Usage: nomencode daemon [dir] --socket <path> [--workers <n>]\n"
            "       nomencode daemon [dir] --port <port> [--host <host>] [--workers <n>]\n"
            "\n"
            "Run the render daemon. It keeps the parser warm and answers small binary\n"
            "frames from programs such as Nomen, so one render costs a socket round\n"
            "trip instead of a process launch. --socket is a Unix domain socket; on\n"
            "Windows use --port on the loopback interface instead.\n"
            "\n"
            "  --socket <path>   Unix socket to listen on\n"
            "  --port <port>     TCP port to listen on\n"
            "  --host <host>     TCP bind address (default 127.0.0.1)\n"
            "  --workers <n>     Renders handled at the same time (default 4)\n"
            "  --safe            Ignore config files and disable templates and modules\n\n", f);
        return 1;
    }
    if (nc_strieq(cmd, "open")) {
        fputs(
            "Usage: nomencode open <file> [--host <host>] [--port <port>] [--no-browser]\n"
            "       [--another | --restart] [--desktop | --gui]\n"
            "\n"
            "Serve the file's directory and open the page in the default browser.\n"
            "A server already serving the file's directory or a parent directory is\n"
            "reused. A directory outside the served tree on the port reports the\n"
            "options and exits with code 3; run it again with --another or --restart.\n"
            "With --desktop (used by the file association) or --gui, the same choices\n"
            "appear in a dialog instead.\n"
            "\n"
            "  --no-browser   Print the page URL instead of opening a browser\n"
            "  --desktop      Show the conflict dialog; passed by the desktop launcher\n"
            "  --gui          Same dialog switch for a command line\n"
            "  --another      Keep the running server and use a free port\n"
            "  --restart      Stop the running server and serve this document\n\n", f);
        return 1;
    }
    if (nc_strieq(cmd, "stop")) {
        fputs(
            "Usage: nomencode stop [pid] [--port <port>]\n"
            "\n"
            "Without arguments, stop every running NomenCode server. A pid or\n"
            "--port limits the command to one server.\n\n", f);
        return 1;
    }
    if (nc_strieq(cmd, "status")) {
        fputs(
            "Usage: nomencode status\n"
            "\n"
            "List running servers with their pid, URL, and served directory.\n\n", f);
        return 1;
    }
    if (nc_strieq(cmd, "config")) {
        fputs(
            "Usage: nomencode config [path] [--config <path>]\n"
            "\n"
            "Show the user-global and system-global candidates, the effective config\n"
            "file, and a summary of its settings.\n\n", f);
        return 1;
    }
    if (nc_strieq(cmd, "init")) {
        fputs(
            "Usage: nomencode init [dir] [--force]\n"
            "\n"
            "Write a starter nomencode.config.json. Without dir, use the current\n"
            "directory. --force overwrites an existing file.\n\n", f);
        return 1;
    }
    if (nc_strieq(cmd, "version")) {
        fputs("Usage: nomencode version\n\nPrint the version.\n\n", f);
        return 1;
    }
    if (nc_strieq(cmd, "help")) {
        fputs("Usage: nomencode help [command]\n\nShow general help or help for one command.\n\n", f);
        return 1;
    }
    return 0;
}

static int parse_static_mode(const char *value, int *out)
{
    if (nc_strieq(value, "allow") || nc_strieq(value, "on") ||
        nc_strieq(value, "true") || nc_strieq(value, "yes")) {
        *out = 1;
        return 0;
    }
    if (nc_strieq(value, "deny") || nc_strieq(value, "off") ||
        nc_strieq(value, "false") || nc_strieq(value, "no") ||
        nc_strieq(value, "nomen") || nc_strieq(value, "documents") ||
        nc_strieq(value, "only-nomen")) {
        *out = 0;
        return 0;
    }
    return -1;
}

static void apply_static_exts(NcConfig *cfg, const char *text)
{
    int count = 0;
    const char *p = text;
    while (*p) {
        const char *comma = strchr(p, ',');
        size_t n = comma ? (size_t)(comma - p) : strlen(p);
        while (n > 0 && (*p == ' ' || *p == '\t')) {
            p++;
            n--;
        }
        while (n > 0 && (p[n - 1] == ' ' || p[n - 1] == '\t')) n--;
        if (n > 0) count++;
        if (!comma) break;
        p = comma + 1;
    }

    if (count == 0) {
        cfg->static_exts = NULL;
        cfg->static_ext_count = 0;
        return;
    }

    char **out = (char **)nc_arena_alloc(cfg->arena, sizeof(char *) * (size_t)count);
    int index = 0;
    p = text;
    while (*p) {
        const char *comma = strchr(p, ',');
        size_t n = comma ? (size_t)(comma - p) : strlen(p);
        while (n > 0 && (*p == ' ' || *p == '\t')) {
            p++;
            n--;
        }
        while (n > 0 && (p[n - 1] == ' ' || p[n - 1] == '\t')) n--;
        if (n > 0) {
            char *item = nc_arena_strndup(cfg->arena, p, n);
            out[index++] = item[0] == '.' ? item : nc_arena_printf(cfg->arena, ".%s", item);
        }
        if (!comma) break;
        p = comma + 1;
    }
    cfg->static_exts = out;
    cfg->static_ext_count = index;
}

static NcConfig *load_config_for(const Options *opts, const char *path, NcArena *a, int *ok)
{
    char *err = NULL;
    NcConfig *cfg;
    if (opts->safe) {
        char *base;
        int is_dir = nc_path_is_dir(path);
        if (is_dir) base = nc_path_abs(a, path);
        else base = nc_dirname(a, nc_path_abs(a, path && path[0] ? path : "."));
        cfg = nc_config_defaults(a, base);
        cfg->template_dir_count = 0;
        cfg->template_dirs = NULL;
        cfg->modules_enabled = 0;
    } else if (opts->config) {
        cfg = nc_config_load(a, opts->config, ".", &err);
    } else {
        char *found = nc_config_find(a, path && path[0] ? path : ".");
        char *base;
        int is_dir = nc_path_is_dir(path);
        if (is_dir) base = nc_path_abs(a, path);
        else base = nc_dirname(a, nc_path_abs(a, path));
        cfg = nc_config_load(a, found, base, &err);
    }
    if (!cfg) {
        fprintf(stderr, "nomencode: config: %s\n", err ? err : "invalid configuration");
        *ok = 0;
        return NULL;
    }
    if (opts->allow_modules && !opts->safe) cfg->modules_enabled = 1;
    cfg->allow_html = opts->allow_html && !opts->safe;
    if (opts->static_mode >= 0) cfg->serve_static = opts->static_mode;
    if (opts->list_mode >= 0) cfg->serve_list = opts->list_mode;
    if (opts->deny_status > 0) cfg->denied_status = opts->deny_status;
    if (opts->deny_body) cfg->denied_body = nc_arena_strdup(cfg->arena, opts->deny_body);
    if (opts->redirect_status > 0) cfg->redirect_status = opts->redirect_status;
    if (opts->static_ext) apply_static_exts(cfg, opts->static_ext);
    if (opts->links) {
        if (nc_config_load_links(cfg, opts->links, &err) != 0) {
            fprintf(stderr, "nomencode: links: %s\n", err ? err : "invalid link map");
            *ok = 0;
            return NULL;
        }
    }
    *ok = 1;
    return cfg;
}

static NcParser *make_parser(NcArena *a, NcConfig *cfg, const char *path, const Options *opts)
{
    NcParser *p = nc_parser_new(a, cfg, path);
    p->strict = opts->strict;
    return p;
}

static void print_diags(const char *label, NcParser *p, int quiet)
{
    NcDiag *d = p->diags.head;
    while (d) {
        if (d->severity == NC_SEVERITY_ERROR) {
            fprintf(stderr, "%s:%d:%d: error: %s\n", label, d->line, d->col, d->message);
        } else if (!quiet) {
            fprintf(stderr, "%s:%d:%d: warning: %s\n", label, d->line, d->col, d->message);
        }
        d = d->next;
    }
}

static char *read_stdin(NcArena *a)
{
    NcBuf b;
    nc_buf_init(&b);
    char chunk[8192];
    size_t n;
    while ((n = fread(chunk, 1, sizeof(chunk), stdin)) > 0) {
        nc_buf_putn(&b, chunk, n);
    }
    char *out = nc_arena_strdup(a, b.data ? b.data : "");
    nc_buf_free(&b);
    return out;
}

static NcDoc *parse_path(NcParser *p, const char *path, NcArena *a)
{
    if (nc_streq(path, "-")) {
        char *src = read_stdin(a);
        return nc_parse(p, src, strlen(src));
    }
    return nc_parse_file(p, path);
}

static int write_output(const Options *opts, const char *data, size_t len)
{
    if (opts->out && !nc_streq(opts->out, "-")) {
        char *err = NULL;
        if (nc_write_file(opts->out, data, len, &err) != 0) {
            fprintf(stderr, "nomencode: %s\n", err ? err : "write failed");
            free(err);
            return -1;
        }
        return 0;
    }
    if (len) fwrite(data, 1, len, stdout);
    return 0;
}

static void count_inlines(NcInline *n, int *count)
{
    while (n) {
        (*count)++;
        count_inlines(n->children, count);
        n = n->next;
    }
}

static void count_blocks(NcBlock *b, int *blocks, int *inlines)
{
    while (b) {
        (*blocks)++;
        count_inlines(b->inlines, inlines);
        if (b->type == NC_BLOCK_LIST) {
            NcListItem *it = b->items;
            while (it) {
                count_inlines(it->content, inlines);
                count_blocks(it->children, blocks, inlines);
                it = it->next;
            }
        }
        count_blocks(b->children, blocks, inlines);
        b = b->next;
    }
}

typedef struct FileList {
    NcArena *arena;
    char **items;
    int count;
    int cap;
} FileList;

static void file_list_add(FileList *list, char *path)
{
    if (list->count == list->cap) {
        list->cap = list->cap ? list->cap * 2 : 16;
        list->items = (char **)nc_xrealloc(list->items, sizeof(char *) * (size_t)list->cap);
    }
    list->items[list->count++] = path;
}

static void walk_dir(NcArena *a, FileList *list, const char *dir, int depth);

typedef struct WalkCtx {
    NcArena *a;
    FileList *list;
    const char *dir;
    int depth;
} WalkCtx;

static int walk_cb(const char *name, void *ud)
{
    WalkCtx *w = (WalkCtx *)ud;
    if (name[0] == '.') return 0;
    char *full = nc_join_path(w->a, w->dir, name);
    if (nc_path_is_dir(full)) {
        if (w->depth < 32 &&
            !nc_strieq(name, "node_modules") && !nc_strieq(name, "vendor") &&
            !nc_strieq(name, ".git")) {
            walk_dir(w->a, w->list, full, w->depth + 1);
        }
    } else if (nc_endswith_ci(name, ".nomen")) {
        file_list_add(w->list, full);
    }
    return 0;
}

static void walk_dir(NcArena *a, FileList *list, const char *dir, int depth)
{
    WalkCtx w;
    w.a = a;
    w.list = list;
    w.dir = dir;
    w.depth = depth;
    nc_plat_list_dir(dir, walk_cb, &w);
}

static int check_one(const char *path, const Options *opts)
{
    NcArena arena;
    nc_arena_init(&arena);
    int ok = 0;
    NcConfig *cfg = load_config_for(opts, path, &arena, &ok);
    if (!cfg) {
        nc_arena_free(&arena);
        return 1;
    }
    NcParser *p = make_parser(&arena, cfg, path, opts);
    p->in_template = nc_is_template_path(cfg, path);
    NcDoc *doc = parse_path(p, path, &arena);
    if (doc) nc_validate_refs(p, doc);
    print_diags(path, p, opts->quiet);
    int errors = p->diags.errors;
    if (!errors && !opts->quiet) {
        printf("%s: OK\n", path);
    }
    nc_arena_free(&arena);
    return errors ? 1 : 0;
}

static int cmd_check(int count, char **paths, const Options *opts)
{
    int failures = 0;
    int checked = 0;
    int i;
    for (i = 0; i < count; i++) {
        if (nc_path_is_dir(paths[i])) {
            NcArena arena;
            nc_arena_init(&arena);
            FileList list;
            memset(&list, 0, sizeof(list));
            list.arena = &arena;
            walk_dir(&arena, &list, nc_path_abs(&arena, paths[i]), 0);
            int j;
            for (j = 0; j < list.count; j++) {
                checked++;
                failures += check_one(list.items[j], opts);
            }
            if (list.count == 0 && !opts->quiet) {
                fprintf(stderr, "%s: no .nomen files found\n", paths[i]);
            }
            free(list.items);
            nc_arena_free(&arena);
        } else {
            checked++;
            failures += check_one(paths[i], opts);
        }
    }
    if (!opts->quiet) {
        printf("%d file(s) checked, %d error(s)\n", checked, failures);
    }
    return failures ? 1 : 0;
}

static int cmd_run(const char *path, const Options *opts)
{
    NcArena arena;
    nc_arena_init(&arena);
    int ok = 0;
    NcConfig *cfg = load_config_for(opts, path, &arena, &ok);
    if (!cfg) {
        nc_arena_free(&arena);
        return 2;
    }
    unsigned long started = nc_now_ms();
    NcParser *p = make_parser(&arena, cfg, path, opts);
    NcDoc *doc = parse_path(p, path, &arena);
    char *html = NULL;
    if (doc) {
        html = nc_render_html(p, doc, 1);
        if (doc->redirect && doc->redirect[0] && !opts->quiet) {
            int status = doc->redirect_status ? doc->redirect_status : cfg->redirect_status;
            printf("%s: redirect -> %s (%d)\n", path, doc->redirect, status);
        }
    }
    unsigned long elapsed = nc_now_ms() - started;
    print_diags(path, p, opts->quiet);
    int errors = p->diags.errors;
    if (doc && !errors && !opts->quiet) {
        int blocks = 0, inlines = 0;
        count_blocks(doc->blocks, &blocks, &inlines);
        printf("%s: OK - %d block(s), %d inline node(s), %d template node(s), %d module call(s), %lu ms\n",
               path, blocks, inlines, p->template_calls, p->module_calls, elapsed);
    }
    free(html);
    nc_arena_free(&arena);
    return errors ? 1 : 0;
}

static int cmd_render(const char *path, const Options *opts)
{
    NcArena arena;
    nc_arena_init(&arena);
    int ok = 0;
    NcConfig *cfg = load_config_for(opts, path, &arena, &ok);
    if (!cfg) {
        nc_arena_free(&arena);
        return 2;
    }
    NcParser *p = make_parser(&arena, cfg, path, opts);
    NcDoc *doc = parse_path(p, path, &arena);
    if (!doc) {
        print_diags(path, p, opts->quiet);
        nc_arena_free(&arena);
        return 1;
    }
    char *html = nc_render_html(p, doc, opts->full);
    print_diags(path, p, opts->quiet);
    int rc = write_output(opts, html, strlen(html));
    int errors = p->diags.errors;
    free(html);
    nc_arena_free(&arena);
    if (rc != 0) return 2;
    return errors ? 1 : 0;
}

static int cmd_ast(const char *path, const Options *opts)
{
    NcArena arena;
    nc_arena_init(&arena);
    int ok = 0;
    NcConfig *cfg = load_config_for(opts, path, &arena, &ok);
    if (!cfg) {
        nc_arena_free(&arena);
        return 2;
    }
    NcParser *p = make_parser(&arena, cfg, path, opts);
    NcDoc *doc = parse_path(p, path, &arena);
    if (!doc) {
        print_diags(path, p, opts->quiet);
        nc_arena_free(&arena);
        return 1;
    }
    char *json = nc_render_ast(p, doc);
    print_diags(path, p, opts->quiet);
    int rc = write_output(opts, json, strlen(json));
    int errors = p->diags.errors;
    free(json);
    nc_arena_free(&arena);
    if (rc != 0) return 2;
    return errors ? 1 : 0;
}

static int cmd_md(const char *path, const Options *opts)
{
    NcArena arena;
    nc_arena_init(&arena);
    int ok = 0;
    NcConfig *cfg = load_config_for(opts, path, &arena, &ok);
    if (!cfg) {
        nc_arena_free(&arena);
        return 2;
    }
    NcParser *p = make_parser(&arena, cfg, path, opts);
    NcDoc *doc = parse_path(p, path, &arena);
    if (!doc) {
        print_diags(path, p, opts->quiet);
        nc_arena_free(&arena);
        return 1;
    }
    char *md = nc_render_markdown(p, doc);
    print_diags(path, p, opts->quiet);
    int rc = write_output(opts, md, strlen(md));
    int errors = p->diags.errors;
    free(md);
    nc_arena_free(&arena);
    if (rc != 0) return 2;
    return errors ? 1 : 0;
}

static int cmd_convert(const char *path, const Options *opts, int from_markdown)
{
    NcArena arena;
    nc_arena_init(&arena);
    size_t len = 0;
    char *src;
    if (nc_streq(path, "-")) {
        src = read_stdin(&arena);
        len = strlen(src);
    } else {
        char *err = NULL;
        src = nc_read_file(&arena, path, &len, &err);
        if (!src) {
            fprintf(stderr, "nomencode: %s: %s\n", path, err ? err : "read failed");
            free(err);
            nc_arena_free(&arena);
            return 2;
        }
    }
    char *out = from_markdown ? nc_from_markdown(&arena, src, len)
                              : nc_from_html(&arena, src, len);
    int rc = write_output(opts, out, strlen(out));
    nc_arena_free(&arena);
    return rc == 0 ? 0 : 2;
}

static int cmd_serve(const char *dir, const Options *opts)
{
    NcArena arena;
    nc_arena_init(&arena);
    int ok = 0;
    NcConfig *cfg = load_config_for(opts, dir, &arena, &ok);
    if (!cfg) {
        nc_arena_free(&arena);
        return 2;
    }
    NcServeOptions serve;
    memset(&serve, 0, sizeof(serve));
    serve.host = opts->host ? opts->host : cfg->host;
    serve.port = opts->port > 0 ? opts->port : cfg->port;
    serve.workers = opts->workers;
    serve.busy = opts->restart ? NC_BUSY_RESTART
               : opts->another ? NC_BUSY_ANOTHER : NC_BUSY_FAIL;
    serve.quiet = opts->quiet;
    serve.page = "/";
    serve.state_dir = nc_state_dir(&arena);
    int rc = nc_server_run_options(cfg, dir, &serve);
    nc_arena_free(&arena);
    return rc;
}

static int cmd_daemon(const char *dir, const Options *opts)
{
    if ((!opts->socket_path || !opts->socket_path[0]) && opts->port <= 0) {
        fputs("nomencode: daemon needs --socket <path> or --port <port>\n", stderr);
        return 2;
    }

    NcArena arena;
    nc_arena_init(&arena);
    int ok = 0;
    NcConfig *cfg = load_config_for(opts, dir && dir[0] ? dir : ".", &arena, &ok);
    if (!cfg) {
        nc_arena_free(&arena);
        return 2;
    }

    NcDaemonOptions daemon;
    memset(&daemon, 0, sizeof(daemon));
    daemon.socket_path = opts->socket_path;
    daemon.host = opts->host;
    daemon.port = opts->port;
    daemon.workers = opts->workers > 0 ? opts->workers : cfg->serve_workers;
    daemon.quiet = opts->quiet;

    int rc = nc_daemon_run(cfg, dir, &daemon);
    nc_arena_free(&arena);
    return rc;
}

static int cmd_open(const char *path, const Options *opts)
{
    NcArena arena;
    nc_arena_init(&arena);
    int ok = 0;
    NcConfig *cfg = load_config_for(opts, path, &arena, &ok);
    if (!cfg) {
        nc_arena_free(&arena);
        return 2;
    }
    NcOpenOptions open;
    memset(&open, 0, sizeof(open));
    open.host = opts->host ? opts->host : cfg->host;
    open.port = opts->port > 0 ? opts->port : cfg->port;
    open.browser = !opts->no_browser;
    open.gui = opts->gui;
    open.quiet = opts->quiet;
    open.busy = opts->restart ? NC_BUSY_RESTART
              : opts->another ? NC_BUSY_ANOTHER : NC_BUSY_FAIL;
    int rc = nc_open_run(cfg, path, &open);
    nc_arena_free(&arena);
    return rc;
}

static int cmd_stop(const char *arg, const Options *opts)
{
    long pid = 0;
    if (arg && arg[0]) {
        char *end = NULL;
        pid = strtol(arg, &end, 10);
        if (!end || *end || pid <= 0) {
            fprintf(stderr, "nomencode: stop needs a numeric pid\n");
            return 2;
        }
    }
    int port = opts->port > 0 ? opts->port : 0;
    if (pid > 0 && port > 0) {
        fputs("nomencode: stop takes a pid or --port, not both\n", stderr);
        return 2;
    }
    return nc_open_stop(pid, port);
}

static int cmd_config(const char *path, const Options *opts)
{
    NcArena arena;
    nc_arena_init(&arena);
    const char *target = path && path[0] ? path : ".";

    char *found;
    if (opts->config) found = nc_path_abs(&arena, opts->config);
    else found = nc_config_find(&arena, target);

    char *user = nc_config_user_global(&arena);
    char *system = nc_config_system_global(&arena);

    printf("user-global:   %s%s\n", user ? user : "(unavailable)",
           user && nc_path_is_file(user) ? " [found]" : "");
    printf("system-global: %s%s\n", system ? system : "(unavailable)",
           system && nc_path_is_file(system) ? " [found]" : "");

    const char *source = "defaults";
    if (opts->config) source = "explicit";
    else if (found && user && nc_streq(found, user)) source = "user-global";
    else if (found && system && nc_streq(found, system)) source = "system-global";
    else if (found) source = "project";

    if (found) printf("effective:     %s (%s)\n", found, source);
    else printf("effective:     defaults (no config file found)\n");

    char *base;
    int is_dir = 0;
    char *abs = nc_path_abs(&arena, target);
    if (nc_plat_stat(abs, &is_dir) == 0 && is_dir) base = abs;
    else base = nc_dirname(&arena, abs);

    char *err = NULL;
    NcConfig *cfg = nc_config_load(&arena, found, base, &err);
    if (!cfg) {
        fprintf(stderr, "nomencode: config: %s\n", err ? err : "invalid configuration");
        nc_arena_free(&arena);
        return 2;
    }

    printf("site title:    %s\n", cfg->site_title ? cfg->site_title : "");
    printf("templates:     ");
    int i;
    for (i = 0; i < cfg->template_dir_count; i++) {
        if (i) printf(", ");
        printf("%s", cfg->template_dirs[i]);
    }
    printf("\nmodules:       %d\n", cfg->module_count);
    printf("symbols:       %d\n", cfg->symbol_count);
    printf("static:        %s\n", cfg->serve_static ? "allow" : "nomen only");
    if (cfg->static_ext_count > 0) {
        printf("static exts:   ");
        for (i = 0; i < cfg->static_ext_count; i++) {
            if (i) printf(", ");
            printf("%s", cfg->static_exts[i]);
        }
        printf("\n");
    }
    printf("listing:       %s\n", cfg->serve_list ? "on" : "off");
    printf("workers:       %d\n", cfg->serve_workers);
    printf("denied:        %d\n", cfg->denied_status);
    printf("redirect:      %d\n", cfg->redirect_status);
    nc_arena_free(&arena);
    return 0;
}

static int cmd_init(const char *dir, const Options *opts)
{
    NcArena arena;
    nc_arena_init(&arena);
    char *abs = nc_path_abs(&arena, dir && dir[0] ? dir : ".");
    char *path = nc_join_path(&arena, abs, "nomencode.config.json");
    if (nc_path_exists(path) && !opts->force) {
        fprintf(stderr, "nomencode: %s already exists (use --force to overwrite)\n", path);
        nc_arena_free(&arena);
        return 1;
    }
    const char *sample =
        "{\n"
        "  \"site\": {\n"
        "    \"title\": \"My NomenCode site\"\n"
        "  },\n"
        "  \"templates\": {\n"
        "    \"paths\": [\"templates\"],\n"
        "    \"extensions\": [\".nomen\", \".html\"],\n"
        "    \"prefixes\": {}\n"
        "  },\n"
        "  \"modules\": {},\n"
        "  \"serve\": {\n"
        "    \"host\": \"127.0.0.1\",\n"
        "    \"port\": 32919,\n"
        "    \"index\": [\"index.nomen\", \"index.html\"],\n"
        "    \"static\": \"allow\",\n"
        "    \"list\": true\n"
        "  }\n"
        "}\n";
    char *err = NULL;
    if (nc_write_file(path, sample, strlen(sample), &err) != 0) {
        fprintf(stderr, "nomencode: %s\n", err ? err : "write failed");
        free(err);
        nc_arena_free(&arena);
        return 2;
    }
    printf("wrote %s\n", path);
    nc_arena_free(&arena);
    return 0;
}

static int nc_main(int argc, char **argv)
{
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
    if (argc < 2) {
        usage(stderr);
        return 2;
    }
    const char *cmd = argv[1];
    if (nc_strieq(cmd, "help")) {
        if (argc >= 3) {
            if (command_usage(stdout, argv[2])) return 0;
            fprintf(stderr, "nomencode: unknown command '%s'\n", argv[2]);
            usage(stderr);
            return 2;
        }
        usage(stdout);
        return 0;
    }
    if (nc_strieq(cmd, "--help") || nc_strieq(cmd, "-h")) {
        usage(stdout);
        return 0;
    }
    if (nc_strieq(cmd, "version") || nc_strieq(cmd, "--version")) {
        printf("nomencode " NC_VERSION "\n");
        return 0;
    }

    int i;
    for (i = 2; i < argc; i++) {
        if (nc_strieq(argv[i], "-h") || nc_strieq(argv[i], "--help")) {
            if (!command_usage(stdout, cmd)) usage(stdout);
            return 0;
        }
    }

    Options opts;
    memset(&opts, 0, sizeof(opts));
    opts.static_mode = -1;
    opts.list_mode = -1;
    char **pos = (char **)nc_xmalloc(sizeof(char *) * (size_t)argc);
    int pos_count = 0;
    for (i = 2; i < argc; i++) {
        const char *arg = argv[i];
        if (nc_streq(arg, "--config") && i + 1 < argc) {
            opts.config = argv[++i];
        } else if (nc_streq(arg, "--out") || nc_streq(arg, "-o")) {
            if (i + 1 < argc) opts.out = argv[++i];
        } else if (nc_streq(arg, "--host")) {
            if (i + 1 < argc) opts.host = argv[++i];
        } else if (nc_streq(arg, "--port")) {
            if (i + 1 < argc) opts.port = atoi(argv[++i]);
        } else if (nc_streq(arg, "--socket")) {
            if (i + 1 < argc) opts.socket_path = argv[++i];
        } else if (nc_streq(arg, "--workers")) {
            if (i + 1 < argc) {
                int value = atoi(argv[++i]);
                if (value < 1 || value > NC_MAX_WORKERS) {
                    fprintf(stderr, "nomencode: --workers needs a number from 1 to %d\n",
                            NC_MAX_WORKERS);
                    free(pos);
                    return 2;
                }
                opts.workers = value;
            }
        } else if (nc_streq(arg, "--strict")) {
            opts.strict = 1;
        } else if (nc_streq(arg, "--quiet")) {
            opts.quiet = 1;
        } else if (nc_streq(arg, "--full")) {
            opts.full = 1;
        } else if (nc_streq(arg, "--force")) {
            opts.force = 1;
        } else if (nc_streq(arg, "--safe")) {
            opts.safe = 1;
        } else if (nc_streq(arg, "--allow-modules")) {
            opts.allow_modules = 1;
        } else if (nc_streq(arg, "--allow-html")) {
            opts.allow_html = 1;
        } else if (nc_streq(arg, "--links")) {
            if (i + 1 < argc) opts.links = argv[++i];
        } else if (nc_streq(arg, "--no-browser")) {
            opts.no_browser = 1;
        } else if (nc_streq(arg, "--desktop")) {
            opts.gui = 1;
        } else if (nc_streq(arg, "--gui")) {
            opts.gui = 1;
        } else if (nc_streq(arg, "--another")) {
            opts.another = 1;
        } else if (nc_streq(arg, "--restart")) {
            opts.restart = 1;
        } else if (nc_streq(arg, "--no-static")) {
            opts.static_mode = 0;
        } else if (nc_streq(arg, "--static")) {
            if (i + 1 < argc) {
                if (parse_static_mode(argv[++i], &opts.static_mode) != 0) {
                    fputs("nomencode: --static needs allow or deny\n", stderr);
                    free(pos);
                    return 2;
                }
            }
        } else if (nc_streq(arg, "--static-ext")) {
            if (i + 1 < argc) opts.static_ext = argv[++i];
        } else if (nc_streq(arg, "--no-list")) {
            opts.list_mode = 0;
        } else if (nc_streq(arg, "--list")) {
            if (i + 1 < argc) {
                const char *value = argv[++i];
                if (nc_strieq(value, "on") || nc_strieq(value, "true") || nc_strieq(value, "yes")) {
                    opts.list_mode = 1;
                } else if (nc_strieq(value, "off") || nc_strieq(value, "false") ||
                           nc_strieq(value, "no")) {
                    opts.list_mode = 0;
                } else {
                    fputs("nomencode: --list needs on or off\n", stderr);
                    free(pos);
                    return 2;
                }
            }
        } else if (nc_streq(arg, "--deny-status")) {
            if (i + 1 < argc) {
                int value = atoi(argv[++i]);
                if (value < 400 || value > 599) {
                    fputs("nomencode: --deny-status needs a status from 400 to 599\n", stderr);
                    free(pos);
                    return 2;
                }
                opts.deny_status = value;
            }
        } else if (nc_streq(arg, "--deny-body")) {
            if (i + 1 < argc) opts.deny_body = argv[++i];
        } else if (nc_streq(arg, "--redirect-status")) {
            if (i + 1 < argc) {
                int value = atoi(argv[++i]);
                if (value != 301 && value != 302) {
                    fputs("nomencode: --redirect-status needs 301 or 302\n", stderr);
                    free(pos);
                    return 2;
                }
                opts.redirect_status = value;
            }
        } else if (arg[0] == '-' && arg[1] != '\0') {
            fprintf(stderr, "nomencode: unknown option %s\n", arg);
            free(pos);
            return 2;
        } else {
            pos[pos_count++] = argv[i];
        }
    }

    if (opts.another && opts.restart) {
        fputs("nomencode: --another and --restart cannot be used together\n", stderr);
        free(pos);
        return 2;
    }

    int rc = 2;
    if (nc_strieq(cmd, "check")) {
        if (pos_count < 1) {
            fputs("nomencode: check needs at least one file or directory\n", stderr);
        } else {
            rc = cmd_check(pos_count, pos, &opts);
        }
    } else if (nc_strieq(cmd, "run")) {
        if (pos_count != 1) fputs("nomencode: run needs one file\n", stderr);
        else rc = cmd_run(pos[0], &opts);
    } else if (nc_strieq(cmd, "render")) {
        if (pos_count != 1) fputs("nomencode: render needs one file\n", stderr);
        else rc = cmd_render(pos[0], &opts);
    } else if (nc_strieq(cmd, "ast")) {
        if (pos_count != 1) fputs("nomencode: ast needs one file\n", stderr);
        else rc = cmd_ast(pos[0], &opts);
    } else if (nc_strieq(cmd, "md")) {
        if (pos_count != 1) fputs("nomencode: md needs one file\n", stderr);
        else rc = cmd_md(pos[0], &opts);
    } else if (nc_strieq(cmd, "from-md")) {
        if (pos_count != 1) fputs("nomencode: from-md needs one file\n", stderr);
        else rc = cmd_convert(pos[0], &opts, 1);
    } else if (nc_strieq(cmd, "from-html")) {
        if (pos_count != 1) fputs("nomencode: from-html needs one file\n", stderr);
        else rc = cmd_convert(pos[0], &opts, 0);
    } else if (nc_strieq(cmd, "serve")) {
        if (pos_count != 1) fputs("nomencode: serve needs one directory\n", stderr);
        else rc = cmd_serve(pos[0], &opts);
    } else if (nc_strieq(cmd, "daemon")) {
        if (pos_count > 1) fputs("nomencode: daemon takes one optional directory\n", stderr);
        else rc = cmd_daemon(pos_count == 1 ? pos[0] : ".", &opts);
    } else if (nc_strieq(cmd, "open")) {
        if (pos_count != 1) fputs("nomencode: open needs one file\n", stderr);
        else rc = cmd_open(pos[0], &opts);
    } else if (nc_strieq(cmd, "stop")) {
        if (pos_count > 1) fputs("nomencode: stop takes one optional pid\n", stderr);
        else rc = cmd_stop(pos_count == 1 ? pos[0] : NULL, &opts);
    } else if (nc_strieq(cmd, "status")) {
        if (pos_count != 0) fputs("nomencode: status takes no arguments\n", stderr);
        else rc = nc_open_status();
    } else if (nc_strieq(cmd, "config")) {
        if (pos_count > 1) fputs("nomencode: config takes one optional path\n", stderr);
        else rc = cmd_config(pos_count == 1 ? pos[0] : ".", &opts);
    } else if (nc_strieq(cmd, "init")) {
        if (pos_count > 1) fputs("nomencode: init takes one optional directory\n", stderr);
        else rc = cmd_init(pos_count == 1 ? pos[0] : ".", &opts);
    } else {
        fprintf(stderr, "nomencode: unknown command '%s'\n", cmd);
        usage(stderr);
    }

    free(pos);
    return rc;
}

#ifdef _WIN32
int wmain(int argc, wchar_t **wargv)
{
    char **argv = (char **)nc_xcalloc(sizeof(char *) * (size_t)(argc + 1));
    int i;
    for (i = 0; i < argc; i++) {
        argv[i] = nc_wide_to_utf8(wargv[i]);
        if (!argv[i]) argv[i] = nc_xstrdup("");
    }
    int rc = nc_main(argc, argv);
    for (i = 0; i < argc; i++) free(argv[i]);
    free(argv);
    return rc;
}
#else
int main(int argc, char **argv)
{
    return nc_main(argc, argv);
}
#endif
