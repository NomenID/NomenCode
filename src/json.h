/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#ifndef NC_JSON_H
#define NC_JSON_H

#include "util.h"

typedef enum NcJsonType {
    NC_JSON_NULL,
    NC_JSON_BOOL,
    NC_JSON_NUMBER,
    NC_JSON_STRING,
    NC_JSON_ARRAY,
    NC_JSON_OBJECT
} NcJsonType;

typedef struct NcJson NcJson;
typedef struct NcJsonMember NcJsonMember;

struct NcJsonMember {
    char *key;
    NcJson *value;
    NcJsonMember *next;
};

struct NcJson {
    NcJsonType type;
    int boolean;
    double number;
    char *string;
    struct {
        NcJson **items;
        int count;
    } array;
    NcJsonMember *members;
};

NcJson *nc_json_parse(NcArena *a, const char *src, size_t len, char **err);
NcJson *nc_json_get(const NcJson *obj, const char *key);
const char *nc_json_get_string(const NcJson *v, const char *def);
int nc_json_get_bool(const NcJson *v, int def);
long nc_json_get_int(const NcJson *v, long def);
int nc_json_array_len(const NcJson *v);
NcJson *nc_json_array_at(const NcJson *v, int i);
int nc_json_is_null(const NcJson *v);

void nc_json_write_string(NcBuf *b, const char *s);
void nc_json_indent(NcBuf *b, int depth);

#endif
