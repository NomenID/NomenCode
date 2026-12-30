/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#include "config.h"
#include "platform.h"

#include <stdlib.h>
#include <string.h>

static char *resolve_path(NcConfig *cfg, const char *path)
{
    if (nc_path_is_abs(path)) return nc_path_norm(cfg->arena, path);
    return nc_join_path(cfg->arena, cfg->dir, path);
}

static char **read_string_array(NcConfig *cfg, const NcJson *arr, int *count, int resolve)
{
    *count = 0;
    int n = nc_json_array_len(arr);
    if (n <= 0) return NULL;
    char **out = (char **)nc_arena_alloc(cfg->arena, sizeof(char *) * (size_t)n);
    int i;
    for (i = 0; i < n; i++) {
        const char *s = nc_json_get_string(nc_json_array_at(arr, i), NULL);
        if (!s || !s[0]) continue;
        out[*count] = resolve ? resolve_path(cfg, s) : nc_arena_strdup(cfg->arena, s);
        (*count)++;
    }
    return out;
}

NcConfig *nc_config_defaults(NcArena *a, const char *base_dir)
{
    NcConfig *cfg = (NcConfig *)nc_arena_alloc(a, sizeof(NcConfig));
    cfg->arena = a;
    cfg->dir = nc_path_abs(a, base_dir && base_dir[0] ? base_dir : ".");

    cfg->template_dir_count = 1;
    cfg->template_dirs = (char **)nc_arena_alloc(a, sizeof(char *));
    cfg->template_dirs[0] = nc_join_path(a, cfg->dir, "templates");

    cfg->template_ext_count = 2;
    cfg->template_exts = (char **)nc_arena_alloc(a, sizeof(char *) * 2);
    cfg->template_exts[0] = nc_arena_strdup(a, ".nomen");
    cfg->template_exts[1] = nc_arena_strdup(a, ".html");

    cfg->template_depth = 16;
    cfg->modules_enabled = 0;
    cfg->allow_html = 0;
    cfg->site_title = nc_arena_strdup(a, "NomenCode");
    cfg->index_count = 2;
    cfg->index_files = (char **)nc_arena_alloc(a, sizeof(char *) * 2);
    cfg->index_files[0] = nc_arena_strdup(a, "index.nomen");
    cfg->index_files[1] = nc_arena_strdup(a, "index.html");
    cfg->host = nc_arena_strdup(a, "127.0.0.1");
    cfg->port = 32919;
    cfg->serve_workers = 4;
    cfg->serve_static = 1;
    cfg->serve_list = 1;
    cfg->denied_status = 404;
    cfg->denied_body = nc_arena_strdup(a, "Not Found\n");
    cfg->redirect_status = 301;
    return cfg;
}

static int parse_module(NcConfig *cfg, const char *name, const NcJson *v, char **err)
{
    if (!v || v->type != NC_JSON_OBJECT) {
        if (err) *err = nc_arena_printf(cfg->arena, "module '%s' must be an object", name);
        return -1;
    }
    if (cfg->module_count >= 256) {
        if (err) *err = nc_arena_printf(cfg->arena, "too many modules");
        return -1;
    }
    NcModule *m = &cfg->modules[cfg->module_count];
    memset(m, 0, sizeof(*m));
    m->name = nc_arena_strdup(cfg->arena, name);
    m->output = nc_arena_strdup(cfg->arena, "text");
    m->trigger = nc_arena_strdup(cfg->arena, "function");
    m->timeout_ms = 5000;

    NcJson *cmd = nc_json_get(v, "command");
    if (cmd && cmd->type == NC_JSON_STRING) {
        m->shell = nc_arena_strdup(cfg->arena, cmd->string);
    } else if (cmd && cmd->type == NC_JSON_ARRAY) {
        m->argc = nc_json_array_len(cmd);
        if (m->argc <= 0) {
            if (err) *err = nc_arena_printf(cfg->arena, "module '%s' has an empty command", name);
            return -1;
        }
        m->argv = (char **)nc_arena_alloc(cfg->arena, sizeof(char *) * (size_t)(m->argc + 1));
        int i;
        for (i = 0; i < m->argc; i++) {
            const char *s = nc_json_get_string(nc_json_array_at(cmd, i), NULL);
            if (!s) {
                if (err) *err = nc_arena_printf(cfg->arena, "module '%s' command must be strings", name);
                return -1;
            }
            m->argv[i] = nc_arena_strdup(cfg->arena, s);
        }
        m->argv[m->argc] = NULL;
    } else {
        if (err) *err = nc_arena_printf(cfg->arena, "module '%s' has no command", name);
        return -1;
    }

    const char *lang = nc_json_get_string(nc_json_get(v, "language"), NULL);
    if (lang && lang[0]) m->language = nc_arena_strdup(cfg->arena, lang);

    const char *output = nc_json_get_string(nc_json_get(v, "output"), NULL);
    if (output && output[0]) {
        if (!nc_strieq(output, "text") && !nc_strieq(output, "html") &&
            !nc_strieq(output, "nomen") && !nc_strieq(output, "markdown")) {
            if (err) *err = nc_arena_printf(cfg->arena, "module '%s' has unknown output type '%s'", name, output);
            return -1;
        }
        m->output = nc_arena_strdup(cfg->arena, output);
    }

    long timeout = nc_json_get_int(nc_json_get(v, "timeout_ms"), 5000);
    if (timeout < 100) timeout = 100;
    if (timeout > 600000) timeout = 600000;
    m->timeout_ms = (int)timeout;

    NcJson *trigger = nc_json_get(v, "trigger");
    if (trigger && trigger->type == NC_JSON_STRING && trigger->string[0]) {
        m->trigger = nc_arena_strdup(cfg->arena, trigger->string);
    } else if (trigger && trigger->type == NC_JSON_OBJECT) {
        const char *type = nc_json_get_string(nc_json_get(trigger, "type"), m->trigger);
        m->trigger = nc_arena_strdup(cfg->arena, type);
        const char *pattern = nc_json_get_string(nc_json_get(trigger, "pattern"), NULL);
        const char *allow = nc_json_get_string(nc_json_get(trigger, "allow"), NULL);
        const char *prefix = nc_json_get_string(nc_json_get(trigger, "prefix"), NULL);
        if (pattern) {
            const char *star = strchr(pattern, '*');
            if (!star || strchr(star + 1, '*')) {
                if (err) *err = nc_arena_printf(cfg->arena,
                    "module '%s' pattern must contain exactly one '*'", name);
                return -1;
            }
            m->pattern_prefix = nc_arena_strndup(cfg->arena, pattern, (size_t)(star - pattern));
            m->pattern_suffix = nc_arena_strdup(cfg->arena, star + 1);
        }
        if (allow) m->allow = nc_arena_strdup(cfg->arena, allow);
        if (prefix) m->line_prefix = nc_arena_strdup(cfg->arena, prefix);
    }

    if (nc_strieq(m->trigger, "pattern")) {
        if (!m->pattern_prefix || !m->pattern_suffix) {
            if (err) *err = nc_arena_printf(cfg->arena, "module '%s' needs a pattern", name);
            return -1;
        }
    } else if (nc_strieq(m->trigger, "line")) {
        if (!m->line_prefix || !m->line_prefix[0]) {
            if (err) *err = nc_arena_printf(cfg->arena, "module '%s' needs a line prefix", name);
            return -1;
        }
    } else if (!nc_strieq(m->trigger, "function")) {
        if (err) *err = nc_arena_printf(cfg->arena, "module '%s' has unknown trigger '%s'", name, m->trigger);
        return -1;
    }

    cfg->module_count++;
    return 0;
}

static int parse_prefixes(NcConfig *cfg, const NcJson *obj, char **err)
{
    if (!obj || obj->type != NC_JSON_OBJECT) return 0;
    int n = 0;
    NcJsonMember *m;
    for (m = obj->members; m; m = m->next) n++;
    if (n == 0) return 0;
    cfg->prefixes = (NcTemplatePrefix *)nc_arena_alloc(cfg->arena, sizeof(NcTemplatePrefix) * (size_t)n);
    for (m = obj->members; m; m = m->next) {
        if (m->value->type != NC_JSON_STRING) {
            if (err) *err = nc_arena_printf(cfg->arena, "template prefix '%s' must be a string", m->key);
            return -1;
        }
        cfg->prefixes[cfg->prefix_count].prefix = nc_arena_strdup(cfg->arena, m->key);
        cfg->prefixes[cfg->prefix_count].dir = nc_arena_strdup(cfg->arena, m->value->string);
        cfg->prefix_count++;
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

static char **read_extensions(NcConfig *cfg, const NcJson *arr, int *count)
{
    *count = 0;
    int n = nc_json_array_len(arr);
    if (n <= 0) return NULL;
    char **out = (char **)nc_arena_alloc(cfg->arena, sizeof(char *) * (size_t)n);
    int i;
    for (i = 0; i < n; i++) {
        const char *s = nc_json_get_string(nc_json_array_at(arr, i), NULL);
        if (!s || !s[0]) continue;
        out[*count] = s[0] == '.' ? nc_arena_strdup(cfg->arena, s)
                                  : nc_arena_printf(cfg->arena, ".%s", s);
        (*count)++;
    }
    return out;
}

NcConfig *nc_config_load(NcArena *a, const char *config_path, const char *base_dir, char **err)
{
    if (err) *err = NULL;
    if (!config_path) return nc_config_defaults(a, base_dir);

    size_t len = 0;
    char *read_err = NULL;
    char *text = nc_read_file(a, config_path, &len, &read_err);
    if (!text) {
        if (err) *err = nc_arena_printf(a, "cannot read %s: %s", config_path,
                                        read_err ? read_err : "unknown error");
        free(read_err);
        return NULL;
    }

    char *json_err = NULL;
    NcJson *root = nc_json_parse(a, text, len, &json_err);
    if (!root) {
        if (err) *err = nc_arena_printf(a, "%s: %s", config_path, json_err ? json_err : "invalid JSON");
        return NULL;
    }
    if (root->type != NC_JSON_OBJECT) {
        if (err) *err = nc_arena_printf(a, "%s: top level must be an object", config_path);
        return NULL;
    }

    char *dir = nc_dirname(a, config_path);
    NcConfig *cfg = nc_config_defaults(a, dir);
    cfg->path = nc_arena_strdup(a, config_path);
    cfg->dir = dir;

    NcJson *site = nc_json_get(root, "site");
    const char *title = nc_json_get_string(nc_json_get(root, "title"), NULL);
    if (!title && site) title = nc_json_get_string(nc_json_get(site, "title"), NULL);
    if (title && title[0]) cfg->site_title = nc_arena_strdup(a, title);

    NcJson *templates = nc_json_get(root, "templates");
    if (templates && templates->type == NC_JSON_ARRAY) {
        int count = 0;
        char **dirs = read_string_array(cfg, templates, &count, 1);
        if (count > 0) {
            cfg->template_dirs = dirs;
            cfg->template_dir_count = count;
        }
    } else if (templates && templates->type == NC_JSON_OBJECT) {
        int count = 0;
        char **dirs = read_string_array(cfg, nc_json_get(templates, "paths"), &count, 1);
        if (count > 0) {
            cfg->template_dirs = dirs;
            cfg->template_dir_count = count;
        }
        char **exts = read_string_array(cfg, nc_json_get(templates, "extensions"), &count, 0);
        if (count > 0) {
            cfg->template_exts = exts;
            cfg->template_ext_count = count;
        }
        if (parse_prefixes(cfg, nc_json_get(templates, "prefixes"), err) != 0) return NULL;
        long depth = nc_json_get_int(nc_json_get(templates, "depth"), cfg->template_depth);
        if (depth < 1) depth = 1;
        if (depth > 32) depth = 32;
        cfg->template_depth = (int)depth;
    }

    NcJson *modules = nc_json_get(root, "modules");
    cfg->modules_enabled = nc_json_get_bool(nc_json_get(root, "modules_enabled"), 0);
    if (modules && modules->type == NC_JSON_OBJECT) {
        int n = 0;
        NcJsonMember *m;
        for (m = modules->members; m; m = m->next) n++;
        cfg->modules = (NcModule *)nc_arena_alloc(a, sizeof(NcModule) * (size_t)(n > 0 ? n : 1));
        for (m = modules->members; m; m = m->next) {
            if (parse_module(cfg, m->key, m->value, err) != 0) return NULL;
        }
    }

    NcJson *symbols = nc_json_get(root, "symbols");
    if (symbols && symbols->type == NC_JSON_OBJECT) {
        int n = 0;
        NcJsonMember *m;
        for (m = symbols->members; m; m = m->next) n++;
        if (n > 0) {
            cfg->symbols = (NcSymbol *)nc_arena_alloc(a, sizeof(NcSymbol) * (size_t)n);
            for (m = symbols->members; m; m = m->next) {
                if (m->value->type != NC_JSON_STRING) {
                    if (err) *err = nc_arena_printf(a, "symbol '%s' must map to a string", m->key);
                    return NULL;
                }
                if (!m->key[0]) continue;
                cfg->symbols[cfg->symbol_count].from = nc_arena_strdup(a, m->key);
                cfg->symbols[cfg->symbol_count].to = nc_arena_strdup(a, m->value->string);
                cfg->symbol_count++;
            }
        }
    }

    NcJson *serve = nc_json_get(root, "serve");
    if (serve && serve->type == NC_JSON_OBJECT) {
        const char *host = nc_json_get_string(nc_json_get(serve, "host"), NULL);
        if (host && host[0]) cfg->host = nc_arena_strdup(a, host);
        long port = nc_json_get_int(nc_json_get(serve, "port"), cfg->port);
        if (port > 0 && port < 65536) cfg->port = (int)port;
        long workers = nc_json_get_int(nc_json_get(serve, "workers"), cfg->serve_workers);
        if (workers >= 1 && workers <= NC_MAX_WORKERS) cfg->serve_workers = (int)workers;
        int count = 0;
        char **index = read_string_array(cfg, nc_json_get(serve, "index"), &count, 0);
        if (count > 0) {
            cfg->index_files = index;
            cfg->index_count = count;
        }

        NcJson *static_value = nc_json_get(serve, "static");
        if (static_value && static_value->type != NC_JSON_NULL) {
            int mode = cfg->serve_static;
            if (static_value->type == NC_JSON_BOOL) {
                mode = static_value->boolean ? 1 : 0;
            } else if (static_value->type == NC_JSON_STRING) {
                if (parse_static_mode(static_value->string, &mode) != 0) {
                    if (err) *err = nc_arena_printf(a,
                        "serve.static must be allow, deny, nomen, or a boolean");
                    return NULL;
                }
            } else {
                if (err) *err = nc_arena_printf(a, "serve.static must be a boolean or a string");
                return NULL;
            }
            cfg->serve_static = mode;
        }

        int ext_count = 0;
        char **exts = read_extensions(cfg, nc_json_get(serve, "static_extensions"), &ext_count);
        if (ext_count > 0) {
            cfg->static_exts = exts;
            cfg->static_ext_count = ext_count;
        }

        NcJson *list_value = nc_json_get(serve, "list");
        if (list_value && list_value->type != NC_JSON_NULL) {
            cfg->serve_list = nc_json_get_bool(list_value, cfg->serve_list) ? 1 : 0;
        }

        NcJson *denied_status = nc_json_get(serve, "denied_status");
        if (denied_status && denied_status->type != NC_JSON_NULL) {
            long status = nc_json_get_int(denied_status, 0);
            if (status < 400 || status > 599) {
                if (err) *err = nc_arena_printf(a, "serve.denied_status must be 400-599");
                return NULL;
            }
            cfg->denied_status = (int)status;
        }

        const char *denied_body = nc_json_get_string(nc_json_get(serve, "denied_body"), NULL);
        if (denied_body) cfg->denied_body = nc_arena_strdup(a, denied_body);

        NcJson *redirect_status = nc_json_get(serve, "redirect_status");
        if (redirect_status && redirect_status->type != NC_JSON_NULL) {
            long status = nc_json_get_int(redirect_status, 0);
            if (status != 301 && status != 302) {
                if (err) *err = nc_arena_printf(a, "serve.redirect_status must be 301 or 302");
                return NULL;
            }
            cfg->redirect_status = (int)status;
        }
    }

    return cfg;
}

char *nc_config_find(NcArena *a, const char *start_path)
{
    char *abs = nc_path_abs(a, start_path && start_path[0] ? start_path : ".");
    char *dir;
    int is_dir = 0;
    if (nc_plat_stat(abs, &is_dir) == 0 && is_dir) dir = abs;
    else dir = nc_dirname(a, abs);

    for (;;) {
        char *candidate = nc_join_path(a, dir, "nomencode.config.json");
        if (nc_path_is_file(candidate)) return candidate;
        char *parent = nc_dirname(a, dir);
        if (nc_streq(parent, dir)) break;
        dir = parent;
    }

    char *user = nc_config_user_global(a);
    if (user && nc_path_is_file(user)) return user;
    char *system = nc_config_system_global(a);
    if (system && nc_path_is_file(system)) return system;
    return NULL;
}

static char *env_norm(NcArena *a, const char *name)
{
    char *value = nc_plat_getenv(name);
    if (!value || !value[0]) {
        free(value);
        return NULL;
    }
    char *norm = nc_path_norm(a, value);
    free(value);
    return norm;
}

static char *global_config_path(NcArena *a, const char *base)
{
    char *nomen_dir = nc_join_path(a, base, "nomencode");
    return nc_join_path(a, nomen_dir, "config.json");
}

#if defined(_WIN32)
char *nc_config_user_global(NcArena *a)
{
    char *home = env_norm(a, "USERPROFILE");
    if (!home) {
        char *drive = env_norm(a, "HOMEDRIVE");
        char *rest = env_norm(a, "HOMEPATH");
        if (!drive || !rest) return NULL;
        home = nc_path_norm(a, nc_arena_printf(a, "%s%s", drive, rest));
    }
    return global_config_path(a, nc_join_path(a, home, ".nomen"));
}

char *nc_config_system_global(NcArena *a)
{
    char *drive = env_norm(a, "SystemDrive");
    if (!drive) drive = nc_arena_strdup(a, "C:");
    return global_config_path(a, nc_join_path(a, drive, "nomen"));
}
#elif defined(__APPLE__)
char *nc_config_user_global(NcArena *a)
{
    char *home = env_norm(a, "HOME");
    if (!home) return NULL;
    char *primary = global_config_path(a, nc_join_path(a, home, "Library/Application Support/nomen"));
    if (nc_path_is_file(primary)) return primary;
    char *fallback = global_config_path(a, nc_join_path(a, nc_join_path(a, home, ".config"), "nomen"));
    if (nc_path_is_file(fallback)) return fallback;
    return primary;
}

char *nc_config_system_global(NcArena *a)
{
    char *primary = global_config_path(a, nc_arena_strdup(a, "/Library/Application Support/nomen"));
    if (nc_path_is_file(primary)) return primary;
    char *fallback = global_config_path(a, nc_arena_strdup(a, "/etc/nomen"));
    if (nc_path_is_file(fallback)) return fallback;
    return primary;
}
#else
char *nc_config_user_global(NcArena *a)
{
    char *xdg = env_norm(a, "XDG_CONFIG_HOME");
    if (xdg) return global_config_path(a, nc_join_path(a, xdg, "nomen"));
    char *home = env_norm(a, "HOME");
    if (!home) return NULL;
    return global_config_path(a, nc_join_path(a, nc_join_path(a, home, ".config"), "nomen"));
}

char *nc_config_system_global(NcArena *a)
{
    return global_config_path(a, nc_arena_strdup(a, "/etc/nomen"));
}
#endif

const NcModule *nc_module_find(const NcConfig *cfg, const char *name)
{
    if (!cfg || !name) return NULL;
    int i;
    for (i = 0; i < cfg->module_count; i++) {
        if (nc_strieq(cfg->modules[i].name, name)) return &cfg->modules[i];
    }
    return NULL;
}

static int allow_spec_match(const char *spec, unsigned char c)
{
    size_t i = 0;
    while (spec[i]) {
        if (spec[i + 1] == '-' && spec[i + 2]) {
            if (c >= (unsigned char)spec[i] && c <= (unsigned char)spec[i + 2]) return 1;
            i += 3;
        } else {
            if (c == (unsigned char)spec[i]) return 1;
            i++;
        }
    }
    return 0;
}

int nc_module_allows(const NcModule *m, const char *s, size_t len)
{
    if (len == 0 || len > 64) return 0;
    size_t i;
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (m->allow) {
            if (!allow_spec_match(m->allow, c)) return 0;
        } else {
            if (c <= 0x20 || c == 0x7F) return 0;
        }
    }
    return 1;
}

static int name_has_parent_segment(const char *name)
{
    const char *p = name;
    while (*p) {
        while (*p == '/') p++;
        const char *start = p;
        while (*p && *p != '/') p++;
        size_t n = (size_t)(p - start);
        if (n == 2 && start[0] == '.' && start[1] == '.') return 1;
    }
    return 0;
}

int nc_template_find(NcConfig *cfg, const char *name, char **path_out, int *is_html)
{
    if (path_out) *path_out = NULL;
    if (is_html) *is_html = 0;
    if (!cfg || !name || !name[0]) return 0;

    char *clean = nc_arena_strdup(cfg->arena, name);
    nc_trim(clean);
    if (!clean[0]) return 0;
    if (clean[0] == '/' || strchr(clean, '\\') || name_has_parent_segment(clean)) return 0;

    const char *rest = clean;
    const char *mapped_dir = NULL;
    int best = -1;
    int i;
    for (i = 0; i < cfg->prefix_count; i++) {
        const char *prefix = cfg->prefixes[i].prefix;
        size_t n = strlen(prefix);
        if (n > 0 && nc_startswith(clean, prefix) && (int)n > best) {
            best = (int)n;
            mapped_dir = cfg->prefixes[i].dir;
            rest = clean + n;
        }
    }
    if (rest[0] == '/') rest++;

    for (i = 0; i < cfg->template_dir_count; i++) {
        int j;
        for (j = 0; j < cfg->template_ext_count; j++) {
            char *base;
            if (mapped_dir) {
                if (nc_path_is_abs(mapped_dir)) base = nc_join_path(cfg->arena, mapped_dir, rest);
                else {
                    char *sub = nc_join_path(cfg->arena, cfg->template_dirs[i], mapped_dir);
                    base = nc_join_path(cfg->arena, sub, rest);
                }
            } else {
                base = nc_join_path(cfg->arena, cfg->template_dirs[i], rest);
            }
            char *candidate = nc_arena_printf(cfg->arena, "%s%s", base, cfg->template_exts[j]);
            if (nc_path_is_file(candidate)) {
                if (path_out) *path_out = candidate;
                if (is_html) {
                    const char *ext = nc_extension(candidate);
                    *is_html = nc_strieq(ext, ".html") || nc_strieq(ext, ".htm");
                }
                return 1;
            }
        }
    }
    return 0;
}

int nc_is_template_path(NcConfig *cfg, const char *path)
{
    if (!cfg || !path) return 0;
    char *norm = nc_path_norm(cfg->arena, path);
    int i;
    for (i = 0; i < cfg->template_dir_count; i++) {
        const char *dir = cfg->template_dirs[i];
        size_t n = strlen(dir);
        if (strncmp(norm, dir, n) == 0 && (norm[n] == '/' || norm[n] == '\0')) return 1;
    }
    return 0;
}

int nc_link_lookup(const NcConfig *cfg, const char *target, const char **to)
{
    if (!cfg || !target) return 0;
    int i;
    for (i = 0; i < cfg->link_count; i++) {
        if (nc_streq(cfg->links[i].from, target)) {
            if (to) *to = cfg->links[i].to;
            return 1;
        }
    }
    return 0;
}

int nc_config_load_links(NcConfig *cfg, const char *path, char **err)
{
    if (err) *err = NULL;
    size_t len = 0;
    char *read_err = NULL;
    char *text = nc_read_file(cfg->arena, path, &len, &read_err);
    if (!text) {
        if (err) *err = nc_arena_printf(cfg->arena, "cannot read %s: %s", path,
                                        read_err ? read_err : "unknown error");
        free(read_err);
        return -1;
    }

    char *json_err = NULL;
    NcJson *root = nc_json_parse(cfg->arena, text, len, &json_err);
    if (!root || root->type != NC_JSON_OBJECT) {
        if (err) *err = nc_arena_printf(cfg->arena, "%s: %s", path,
                                        json_err ? json_err : "links must be an object");
        return -1;
    }

    return nc_config_links_json(cfg, root, err);
}

int nc_config_links_json(NcConfig *cfg, const NcJson *root, char **err)
{
    if (err) *err = NULL;
    if (!root || root->type != NC_JSON_OBJECT) {
        if (err) *err = nc_arena_strdup(cfg->arena, "links must be an object");
        return -1;
    }

    int n = 0;
    NcJsonMember *m;
    for (m = root->members; m; m = m->next) n++;
    if (n == 0) return 0;

    cfg->links = (NcLink *)nc_arena_alloc(cfg->arena, sizeof(NcLink) * (size_t)n);
    cfg->link_count = 0;
    for (m = root->members; m; m = m->next) {
        if (m->value->type != NC_JSON_STRING && !nc_json_is_null(m->value)) {
            if (err) *err = nc_arena_printf(cfg->arena, "link '%s' must be a string or null", m->key);
            return -1;
        }
        cfg->links[cfg->link_count].from = nc_arena_strdup(cfg->arena, m->key);
        cfg->links[cfg->link_count].to = m->value->type == NC_JSON_STRING
            ? nc_arena_strdup(cfg->arena, m->value->string)
            : NULL;
        cfg->link_count++;
    }

    return 0;
}
