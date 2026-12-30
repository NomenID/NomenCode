/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#include "render.h"
#include "convert.h"
#include "platform.h"
#include "json.h"

#include <stdlib.h>
#include <string.h>

#define NC_TEMPLATE_INPUT_LIMIT (1024u * 1024u)
#define NC_TEMPLATE_OUTPUT_LIMIT (1024u * 1024u)
#define NC_TEMPLATE_CALL_LIMIT 512
#define NC_TEMPLATE_BUDGET_LIMIT (4u * 1024u * 1024u)

void nc_escape_html(NcBuf *b, const char *s, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        switch (c) {
        case '&': nc_buf_puts(b, "&amp;"); break;
        case '<': nc_buf_puts(b, "&lt;"); break;
        case '>': nc_buf_puts(b, "&gt;"); break;
        case '"': nc_buf_puts(b, "&quot;"); break;
        case '\'': nc_buf_puts(b, "&#39;"); break;
        default: nc_buf_putc(b, (char)c); break;
        }
    }
}

void nc_escape_html_text(NcBuf *b, const char *s, size_t n)
{
    nc_escape_html(b, s, n);
}

void nc_escape_html_attr(NcBuf *b, const char *s)
{
    nc_escape_html(b, s, strlen(s));
}

static char *arg_lookup(NcInline *node, const char *name)
{
    int index = 0;
    int want_index = -1;
    const char *p = name;
    int all_digits = 1;
    while (*p) {
        if (!nc_is_digit((unsigned char)*p)) {
            all_digits = 0;
            break;
        }
        p++;
    }
    if (all_digits && name[0]) {
        want_index = atoi(name);
    }

    NcArg *a = node->args.head;
    while (a) {
        if (want_index > 0 && !a->key) {
            index++;
            if (index == want_index) return a->value;
        } else if (a->key && strcmp(a->key, name) == 0) {
            return a->value;
        }
        a = a->next;
    }
    return NULL;
}

static char *substitute_params(NcParser *p, NcInline *node, const char *body, size_t len, int escape)
{
    NcBuf out;
    nc_buf_init(&out);
    size_t i = 0;
    while (i < len) {
        if (i + 2 < len && body[i] == '{' && body[i + 1] == '{' && body[i + 2] == '{') {
            const char *close = NULL;
            size_t j;
            for (j = i + 3; j + 2 < len; j++) {
                if (body[j] == '}' && body[j + 1] == '}' && body[j + 2] == '}') {
                    close = body + j;
                    break;
                }
            }
            if (!close) {
                nc_buf_putn(&out, body + i, len - i);
                break;
            }
            size_t inner_len = (size_t)(close - (body + i + 3));
            char *inner = nc_arena_strndup(p->arena, body + i + 3, inner_len);
            nc_trim(inner);
            char *default_value = NULL;
            char *bar = strchr(inner, '|');
            if (bar) {
                *bar = '\0';
                default_value = bar + 1;
                nc_trim(default_value);
            }
            nc_trim(inner);
            char *value = inner[0] ? arg_lookup(node, inner) : NULL;
            if (!value) {
                if (default_value) value = default_value;
                else {
                    nc_diag_warning(p, node->line, node->col,
                                    "template parameter '%s' is not defined", inner);
                    value = (char *)"";
                }
            }
            if (escape) nc_escape_html(&out, value, strlen(value));
            else nc_buf_puts(&out, value);
            i = (size_t)(close - body) + 3;
            continue;
        }
        nc_buf_putc(&out, body[i]);
        i++;
    }
    return nc_buf_take(&out);
}

static void append_child_diags(NcParser *dst, NcParser *src, const char *label)
{
    NcDiag *d = src->diags.head;
    while (d) {
        nc_diag_add(dst, d->severity, d->line, d->col, "[%s] %s", label, d->message);
        d = d->next;
    }
}

static int template_output_ok(NcParser *p, const char *text, int line, int col)
{
    size_t len = text ? strlen(text) : 0;
    if (len > NC_TEMPLATE_OUTPUT_LIMIT) {
        nc_diag_error(p, line, col, "template output exceeds 1 MiB");
        return 0;
    }
    p->template_bytes += len;
    if (p->template_bytes > NC_TEMPLATE_BUDGET_LIMIT) {
        nc_diag_error(p, line, col, "template expansion budget exceeded");
        return 0;
    }
    return 1;
}

int nc_expand_template(NcParser *p, NcInline *node, NcExpansion *out)
{
    memset(out, 0, sizeof(*out));
    if (p->template_expansions >= NC_TEMPLATE_CALL_LIMIT) {
        nc_diag_error(p, node->line, node->col, "template expansion limit reached");
        return 0;
    }
    p->template_expansions++;
    char *path = NULL;
    int is_html = 0;
    if (!nc_template_find(p->cfg, node->text, &path, &is_html)) {
        nc_diag_error(p, node->line, node->col, "template '%s' was not found", node->text);
        return 0;
    }
    size_t len = 0;
    char *err = NULL;
    char *body = nc_read_file(p->arena, path, &len, &err);
    if (!body) {
        nc_diag_error(p, node->line, node->col, "cannot read template '%s'", node->text);
        free(err);
        return 0;
    }
    if (len > NC_TEMPLATE_INPUT_LIMIT) {
        nc_diag_error(p, node->line, node->col, "template '%s' exceeds 1 MiB", node->text);
        return 0;
    }

    if (is_html) {
        out->kind = NC_EXPAND_HTML;
        out->text = substitute_params(p, node, body, len, 1);
        if (!template_output_ok(p, out->text, node->line, node->col)) return 0;
        return 1;
    }

    char *expanded = substitute_params(p, node, body, len, 0);
    if (!template_output_ok(p, expanded, node->line, node->col)) return 0;
    NcParser *child = nc_parser_new(p->arena, p->cfg, path);
    child->strict = p->strict;
    child->current_title = p->current_title;
    NcDoc *doc = nc_parse(child, expanded, strlen(expanded));
    append_child_diags(p, child, node->text);
    p->template_calls += child->template_calls;
    p->module_calls += child->module_calls;
    out->kind = NC_EXPAND_DOC;
    out->doc = doc;
    return 1;
}

static void module_json(NcParser *p, const char *name, const char *match,
                        const char *trigger_text, NcArgList *args, NcBuf *out)
{
    const NcModule *m = nc_module_find(p->cfg, name);
    const char *trigger = m ? m->trigger : "function";
    nc_buf_puts(out, "{");
    nc_buf_puts(out, "\"module\":");
    nc_json_write_string(out, name);
    nc_buf_puts(out, ",\"trigger\":");
    nc_json_write_string(out, trigger);
    nc_buf_puts(out, ",\"match\":");
    nc_json_write_string(out, match ? match : "");
    nc_buf_puts(out, ",\"text\":");
    nc_json_write_string(out, trigger_text ? trigger_text : "");
    nc_buf_puts(out, ",\"args\":[");
    NcArg *a = args ? args->head : NULL;
    int first = 1;
    while (a) {
        if (!first) nc_buf_putc(out, ',');
        first = 0;
        nc_json_write_string(out, a->value ? a->value : "");
        a = a->next;
    }
    nc_buf_puts(out, "],\"named\":{");
    a = args ? args->head : NULL;
    first = 1;
    while (a) {
        if (a->key) {
            if (!first) nc_buf_putc(out, ',');
            first = 0;
            nc_json_write_string(out, a->key);
            nc_buf_putc(out, ':');
            nc_json_write_string(out, a->value ? a->value : "");
        }
        a = a->next;
    }
    nc_buf_puts(out, "},\"page\":{\"title\":");
    nc_json_write_string(out, p->current_title ? p->current_title : "");
    nc_buf_puts(out, ",\"path\":");
    nc_json_write_string(out, p->path ? p->path : "");
    nc_buf_puts(out, "}}");
}

static int parse_nomen_output(NcParser *p, const char *text, const char *label, NcExpansion *out)
{
    NcParser *child = nc_parser_new(p->arena, p->cfg, label);
    child->strict = p->strict;
    child->current_title = p->current_title;
    NcDoc *doc = nc_parse(child, text, strlen(text));
    append_child_diags(p, child, label);
    out->kind = NC_EXPAND_DOC;
    out->doc = doc;
    return 1;
}

int nc_expand_module(NcParser *p, const char *name, const char *match,
                     const char *trigger_text, NcArgList *args,
                     int line, int col, NcExpansion *out)
{
    memset(out, 0, sizeof(*out));
    const NcModule *m = nc_module_find(p->cfg, name);
    if (!m) {
        nc_diag_error(p, line, col, "module '%s' is not configured", name);
        return 0;
    }
    if (!p->cfg->modules_enabled) {
        nc_diag_error(p, line, col,
                      "module '%s' is disabled; start nomencode with --allow-modules", name);
        return 0;
    }

    NcBuf input;
    nc_buf_init(&input);
    module_json(p, name, match, trigger_text, args, &input);

    char *argv_stack[4];
    char *const *argv;
    if (m->shell) {
#ifdef _WIN32
        argv_stack[0] = (char *)"cmd.exe";
        argv_stack[1] = (char *)"/c";
#else
        argv_stack[0] = (char *)"/bin/sh";
        argv_stack[1] = (char *)"-c";
#endif
        argv_stack[2] = m->shell;
        argv_stack[3] = NULL;
        argv = argv_stack;
    } else {
        argv = m->argv;
    }

    char *stdout_text = NULL;
    size_t stdout_len = 0;
    char *err = NULL;
    int rc = nc_plat_run(p->cfg->dir, argv, input.data ? input.data : "", input.len,
                         m->timeout_ms, &stdout_text, &stdout_len, &err);
    nc_buf_free(&input);

    if (rc != 0) {
        char detail[400];
        detail[0] = '\0';
        if (err && err[0]) {
            snprintf(detail, sizeof(detail), ": %.300s", err);
        }
        nc_diag_error(p, line, col, "module '%s' failed%s", name, detail);
        free(stdout_text);
        free(err);
        return 0;
    }
    free(err);
    if (!stdout_text) stdout_text = nc_xstrdup("");

    const char *kind = m->output;
    const char *payload = stdout_text;
    const char *trimmed = stdout_text;
    while (*trimmed == ' ' || *trimmed == '\t' || *trimmed == '\r' || *trimmed == '\n') trimmed++;
    if (*trimmed == '{') {
        char *json_err = NULL;
        NcJson *obj = nc_json_parse(p->arena, trimmed, strlen(trimmed), &json_err);
        if (obj && obj->type == NC_JSON_OBJECT) {
            const char *html = nc_json_get_string(nc_json_get(obj, "html"), NULL);
            const char *nomen = nc_json_get_string(nc_json_get(obj, "nomen"), NULL);
            const char *markdown = nc_json_get_string(nc_json_get(obj, "markdown"), NULL);
            const char *text = nc_json_get_string(nc_json_get(obj, "text"), NULL);
            if (html) {
                kind = "html";
                payload = html;
            } else if (nomen) {
                kind = "nomen";
                payload = nomen;
            } else if (markdown) {
                kind = "markdown";
                payload = markdown;
            } else if (text) {
                kind = "text";
                payload = text;
            }
        }
    }

    int ok = 1;
    if (nc_strieq(kind, "html")) {
        out->kind = NC_EXPAND_HTML;
        out->text = nc_arena_strdup(p->arena, payload);
    } else if (nc_strieq(kind, "nomen")) {
        ok = parse_nomen_output(p, payload, name, out);
    } else if (nc_strieq(kind, "markdown")) {
        char *converted = nc_from_markdown(p->arena, payload, strlen(payload));
        ok = parse_nomen_output(p, converted, name, out);
    } else {
        out->kind = NC_EXPAND_TEXT;
        out->text = nc_arena_strdup(p->arena, payload);
    }
    free(stdout_text);
    return ok;
}

int nc_expand_module_block(NcParser *p, NcBlock *block, NcExpansion *out)
{
    return nc_expand_module(p, block->name, block->match, block->trigger_text,
                            &block->args, block->line, 1, out);
}
