/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#ifndef NC_CONFIG_H
#define NC_CONFIG_H

#include "util.h"
#include "json.h"

typedef struct NcTemplatePrefix {
    char *prefix;
    char *dir;
} NcTemplatePrefix;

typedef struct NcSymbol {
    char *from;
    char *to;
} NcSymbol;

typedef struct NcLink {
    char *from;
    char *to;
} NcLink;

typedef struct NcModule {
    char *name;
    char *shell;
    char **argv;
    int argc;
    char *language;
    char *output;
    char *trigger;
    char *pattern_prefix;
    char *pattern_suffix;
    char *allow;
    char *line_prefix;
    int timeout_ms;
} NcModule;

typedef struct NcConfig {
    NcArena *arena;
    char *path;
    char *dir;
    char **template_dirs;
    int template_dir_count;
    char **template_exts;
    int template_ext_count;
    NcTemplatePrefix *prefixes;
    int prefix_count;
    NcModule *modules;
    int module_count;
    NcSymbol *symbols;
    int symbol_count;
    NcLink *links;
    int link_count;
    int modules_enabled;
    int template_depth;
    int allow_html;
    char *site_title;
    char **index_files;
    int index_count;
    char *host;
    int port;
    int serve_workers;
    int serve_static;
    int serve_list;
    char **static_exts;
    int static_ext_count;
    int denied_status;
    char *denied_body;
    int redirect_status;
} NcConfig;

char *nc_config_find(NcArena *a, const char *start_path);
char *nc_config_user_global(NcArena *a);
char *nc_config_system_global(NcArena *a);
NcConfig *nc_config_load(NcArena *a, const char *config_path, const char *base_dir, char **err);
NcConfig *nc_config_defaults(NcArena *a, const char *base_dir);

const NcModule *nc_module_find(const NcConfig *cfg, const char *name);
int nc_module_allows(const NcModule *m, const char *s, size_t len);
int nc_link_lookup(const NcConfig *cfg, const char *target, const char **to);
int nc_config_load_links(NcConfig *cfg, const char *path, char **err);
int nc_config_links_json(NcConfig *cfg, const NcJson *root, char **err);

int nc_template_find(NcConfig *cfg, const char *name, char **path_out, int *is_html);
int nc_is_template_path(NcConfig *cfg, const char *path);

#endif
