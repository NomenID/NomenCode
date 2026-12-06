/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#include "html.h"
#include "render.h"

#include <stdlib.h>
#include <string.h>

static const char *const allowed_tags[] = {
    "a", "abbr", "b", "bdi", "blockquote", "br", "caption", "cite", "code",
    "col", "colgroup", "data", "dd", "del", "details", "dfn", "div", "dl",
    "dt", "em", "figcaption", "figure", "h1", "h2", "h3", "h4", "h5", "h6",
    "hr", "i", "img", "ins", "kbd", "li", "mark", "ol", "p", "pre", "q", "s",
    "samp", "small", "span", "strong", "sub", "summary", "sup", "table",
    "tbody", "td", "tfoot", "th", "thead", "time", "tr", "u", "ul", "var"
};

static const char *const void_tags[] = { "br", "col", "hr", "img" };

static const char *const drop_content_tags[] = {
    "audio", "button", "canvas", "form", "iframe", "math", "noscript",
    "object", "option", "script", "select", "style", "svg", "template",
    "textarea", "video"
};

static const char *const block_tags[] = {
    "blockquote", "caption", "col", "colgroup", "dd", "details", "div", "dl",
    "dt", "figcaption", "figure", "h1", "h2", "h3", "h4", "h5", "h6", "hr",
    "li", "ol", "p", "pre", "summary", "table", "tbody", "td", "tfoot", "th",
    "thead", "tr", "ul"
};

static const char *const global_attrs[] = {
    "class", "dir", "id", "lang", "style", "title"
};

static const char *const aria_attrs[] = {
    "aria-controls", "aria-describedby", "aria-expanded", "aria-hidden",
    "aria-label", "aria-labelledby", "aria-level", "role"
};

static const char *const style_props[] = {
    "background", "background-color", "border", "border-collapse",
    "border-color", "border-style", "border-width", "clear", "color", "float",
    "font-size", "font-style", "font-weight", "line-height", "margin",
    "max-width", "min-width", "padding", "text-align", "vertical-align",
    "white-space", "width"
};

static int list_has(const char *name, const char *const *list, size_t count)
{
    size_t i;
    for (i = 0; i < count; i++) {
        if (strcmp(name, list[i]) == 0) return 1;
    }
    return 0;
}

#define HAS(list, name) list_has((name), (list), sizeof(list) / sizeof((list)[0]))

static int tag_allowed(const char *name)
{
    return HAS(allowed_tags, name);
}

static int tag_void(const char *name)
{
    return HAS(void_tags, name);
}

int nc_html_drop_content(const char *name)
{
    return HAS(drop_content_tags, name);
}

static int tag_attr_allowed(const char *tag, const char *name)
{
    if (HAS(global_attrs, name) || HAS(aria_attrs, name)) return 1;

    if (strcmp(tag, "a") == 0 && strcmp(name, "href") == 0) return 1;
    if (strcmp(tag, "blockquote") == 0 && strcmp(name, "cite") == 0) return 1;
    if ((strcmp(tag, "col") == 0 || strcmp(tag, "colgroup") == 0) &&
        strcmp(name, "span") == 0) return 1;
    if (strcmp(tag, "data") == 0 && strcmp(name, "value") == 0) return 1;
    if (strcmp(tag, "details") == 0 && strcmp(name, "open") == 0) return 1;
    if (strcmp(tag, "img") == 0 &&
        (strcmp(name, "alt") == 0 || strcmp(name, "height") == 0 ||
         strcmp(name, "src") == 0 || strcmp(name, "width") == 0)) return 1;
    if (strcmp(tag, "ol") == 0 &&
        (strcmp(name, "start") == 0 || strcmp(name, "type") == 0)) return 1;
    if (strcmp(tag, "q") == 0 && strcmp(name, "cite") == 0) return 1;
    if ((strcmp(tag, "td") == 0 || strcmp(tag, "th") == 0) &&
        (strcmp(name, "align") == 0 || strcmp(name, "colspan") == 0 ||
         strcmp(name, "rowspan") == 0 || strcmp(name, "scope") == 0)) return 1;
    if (strcmp(tag, "time") == 0 && strcmp(name, "datetime") == 0) return 1;

    return 0;
}

static int is_name_start(int c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == ':';
}

static int is_name_char(int c)
{
    return is_name_start(c) || (c >= '0' && c <= '9') || c == '_' || c == '.' ||
           c == '-';
}

static int is_space_char(int c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

static int is_alpha_char(int c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

static int is_digit_char(int c)
{
    return c >= '0' && c <= '9';
}

static char lower_char(int c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : (char)c;
}

static void lower_copy(char *dst, size_t cap, const char *src, size_t n)
{
    size_t i;
    if (cap == 0) return;
    if (n >= cap) n = cap - 1;
    for (i = 0; i < n; i++) dst[i] = lower_char((unsigned char)src[i]);
    dst[n] = '\0';
}

static void trim_range(const char **p, size_t *n)
{
    while (*n > 0 && is_space_char((unsigned char)**p)) {
        (*p)++;
        (*n)--;
    }
    while (*n > 0 && is_space_char((unsigned char)(*p)[*n - 1])) (*n)--;
}

static int ci_starts(const char *s, size_t len, const char *prefix)
{
    size_t n = strlen(prefix);
    size_t i;
    if (len < n) return 0;
    for (i = 0; i < n; i++) {
        if (lower_char((unsigned char)s[i]) != lower_char((unsigned char)prefix[i])) return 0;
    }
    return 1;
}

static int clean_text(const char *value, size_t len, NcBuf *out)
{
    NcBuf tmp;
    size_t i;
    size_t start = 0;
    size_t end;

    nc_buf_init(&tmp);
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)value[i];
        if (c < 0x20 || c == 0x7F) nc_buf_putc(&tmp, ' ');
        else nc_buf_putc(&tmp, (char)c);
    }
    while (start < tmp.len && is_space_char((unsigned char)tmp.data[start])) start++;
    end = tmp.len;
    while (end > start && is_space_char((unsigned char)tmp.data[end - 1])) end--;
    if (end == start || end - start > 512) {
        nc_buf_free(&tmp);
        return 0;
    }
    nc_buf_putn(out, tmp.data + start, end - start);
    nc_buf_free(&tmp);
    return 1;
}

static int clean_class(const char *value, size_t len, NcBuf *out)
{
    size_t i;
    trim_range(&value, &len);
    if (len == 0) return 0;
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)value[i];
        if (!(is_alpha_char(c) || is_digit_char(c) || c == '_' || c == '-' ||
              is_space_char(c))) return 0;
    }
    nc_buf_putn(out, value, len);
    return 1;
}

static int clean_id(const char *value, size_t len, NcBuf *out)
{
    size_t i;
    trim_range(&value, &len);
    if (len == 0 || len > 64) return 0;
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)value[i];
        if (!(is_alpha_char(c) || is_digit_char(c) || c == '_' || c == '-')) return 0;
    }
    nc_buf_putn(out, value, len);
    return 1;
}

static int clean_lang(const char *value, size_t len, NcBuf *out)
{
    size_t i = 0;
    if (len == 0 || value[len - 1] == '-') return 0;
    while (i < len) {
        size_t n = 0;
        while (i < len && value[i] != '-') {
            int c = (unsigned char)value[i];
            if (n == 0) {
                if (!is_alpha_char(c)) return 0;
            } else if (!(is_alpha_char(c) || is_digit_char(c))) {
                return 0;
            }
            n++;
            if (n > 8) return 0;
            i++;
        }
        if (n == 0) return 0;
        if (i < len && value[i] == '-') i++;
    }
    nc_buf_putn(out, value, len);
    return 1;
}

static int clean_datetime(const char *value, size_t len, NcBuf *out)
{
    size_t i;
    trim_range(&value, &len);
    if (len == 0 || len > 64) return 0;
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)value[i];
        if (!(is_digit_char(c) || c == 'T' || c == ':' || c == '+' || c == '-' ||
              c == '.' || c == 'Z' || c == ' ')) return 0;
    }
    nc_buf_putn(out, value, len);
    return 1;
}

static int clean_role(const char *value, size_t len, NcBuf *out)
{
    size_t i;
    if (len == 0 || len > 64) return 0;
    if (!is_alpha_char((unsigned char)value[0])) return 0;
    for (i = 1; i < len; i++) {
        unsigned char c = (unsigned char)value[i];
        if (!(is_alpha_char(c) || is_digit_char(c) || c == ' ' || c == '-')) return 0;
    }
    nc_buf_putn(out, value, len);
    return 1;
}

static int clean_start(const char *value, size_t len, NcBuf *out)
{
    size_t i = 0;
    trim_range(&value, &len);
    if (len > 0 && value[0] == '-') i = 1;
    if (i >= len || len - i > 6) return 0;
    for (; i < len; i++) {
        if (!is_digit_char((unsigned char)value[i])) return 0;
    }
    nc_buf_putn(out, value, len);
    return 1;
}

static int clean_dimension(const char *value, size_t len, NcBuf *out)
{
    size_t i;
    size_t digits;
    trim_range(&value, &len);
    if (len == 0) return 0;
    digits = len;
    if (value[len - 1] == '%') {
        digits--;
        if (digits == 0) return 0;
    }
    if (digits > 5) return 0;
    for (i = 0; i < digits; i++) {
        if (!is_digit_char((unsigned char)value[i])) return 0;
    }
    nc_buf_putn(out, value, len);
    return 1;
}

static int clean_span(const char *value, size_t len, NcBuf *out)
{
    size_t i;
    unsigned n = 0;
    trim_range(&value, &len);
    if (len == 0 || len > 3) return 0;
    for (i = 0; i < len; i++) {
        if (!is_digit_char((unsigned char)value[i])) return 0;
        n = n * 10 + (unsigned)(value[i] - '0');
    }
    if (n == 0 || n > 1000) return 0;
    nc_buf_putn(out, value, len);
    return 1;
}

static int clean_url(const char *value, size_t len, int image, NcBuf *out)
{
    NcBuf cur;
    NcBuf next;
    NcBuf stripped;
    size_t i;
    int pass;

    nc_buf_init(&cur);
    nc_buf_putn(&cur, value, len);

    for (pass = 0; pass < 3; pass++) {
        int changed;
        nc_buf_init(&next);
        changed = nc_html_entity_decode(cur.data ? cur.data : "", cur.len, &next);
        nc_buf_free(&cur);
        cur = next;
        if (!changed) break;
    }

    nc_buf_init(&stripped);
    for (i = 0; i < cur.len; i++) {
        unsigned char c = (unsigned char)cur.data[i];
        if (c >= 0x20 && c != 0x7F) nc_buf_putc(&stripped, (char)c);
    }
    nc_buf_free(&cur);

    {
        const char *p = stripped.data ? stripped.data : "";
        size_t n = stripped.len;
        trim_range(&p, &n);
        if (n == 0) {
            nc_buf_free(&stripped);
            return 0;
        }
        if (n >= 2) {
            char a = p[0];
            char b = p[1];
            if ((a == '/' || a == '\\') && (b == '/' || b == '\\')) {
                nc_buf_free(&stripped);
                return 0;
            }
        }
        if (is_alpha_char((unsigned char)p[0])) {
            size_t k = 1;
            while (k < n && (is_alpha_char((unsigned char)p[k]) ||
                             is_digit_char((unsigned char)p[k]) || p[k] == '+' ||
                             p[k] == '.' || p[k] == '-')) k++;
            if (k < n && p[k] == ':') {
                char scheme[16];
                lower_copy(scheme, sizeof(scheme), p, k);
                if (image) {
                    if (strcmp(scheme, "http") != 0 && strcmp(scheme, "https") != 0) {
                        nc_buf_free(&stripped);
                        return 0;
                    }
                } else if (strcmp(scheme, "http") != 0 && strcmp(scheme, "https") != 0 &&
                           strcmp(scheme, "mailto") != 0) {
                    nc_buf_free(&stripped);
                    return 0;
                }
            }
        }
        nc_buf_putn(out, p, n);
    }

    nc_buf_free(&stripped);
    return 1;
}

static int dangerous_style(const char *v, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        if (v[i] == '<' || v[i] == '>' || v[i] == '{' || v[i] == '}') return 1;
    }
    if (ci_starts(v, n, "javascript:") || ci_starts(v, n, "expression") ||
        ci_starts(v, n, "behavior") || ci_starts(v, n, "@import")) {
        return 1;
    }
    for (i = 0; i + 3 <= n; i++) {
        if ((v[i] == 'u' || v[i] == 'U') && (v[i + 1] == 'r' || v[i + 1] == 'R') &&
            (v[i + 2] == 'l' || v[i + 2] == 'L')) {
            size_t k = i + 3;
            while (k < n && is_space_char((unsigned char)v[k])) k++;
            if (k < n && v[k] == '(') return 1;
        }
    }
    return 0;
}

static int clean_style(const char *value, size_t len, NcBuf *out)
{
    size_t i = 0;
    int count = 0;

    while (i <= len) {
        size_t end = i;
        const char *decl;
        size_t decl_len;
        const char *colon;
        size_t k;

        while (end < len && value[end] != ';') end++;
        decl = value + i;
        decl_len = end - i;
        trim_range(&decl, &decl_len);

        if (decl_len > 0) {
            colon = NULL;
            for (k = 0; k < decl_len; k++) {
                if (decl[k] == ':') {
                    colon = decl + k;
                    break;
                }
            }
            if (colon) {
                const char *prop = decl;
                size_t prop_len = (size_t)(colon - decl);
                const char *val = colon + 1;
                size_t val_len = decl_len - prop_len - 1;
                char prop_lower[32];
                size_t j;
                int safe = 1;

                trim_range(&prop, &prop_len);
                trim_range(&val, &val_len);
                lower_copy(prop_lower, sizeof(prop_lower), prop, prop_len);
                if (prop_len == 0 || prop_len >= sizeof(prop_lower)) safe = 0;
                if (safe && !HAS(style_props, prop_lower)) safe = 0;
                if (safe && val_len == 0) safe = 0;
                if (safe && dangerous_style(val, val_len)) safe = 0;
                if (safe) {
                    for (j = 0; j < val_len; j++) {
                        unsigned char c = (unsigned char)val[j];
                        if (!(is_alpha_char(c) || is_digit_char(c) || c == '#' ||
                              c == '%' || c == '.' || c == ',' || c == ' ' ||
                              c == '\t' || c == '\n' || c == '\r' || c == '(' ||
                              c == ')' || c == '-' || c == '+' || c == '/')) {
                            safe = 0;
                            break;
                        }
                    }
                }
                if (safe) {
                    if (count > 0) nc_buf_putc(out, ';');
                    nc_buf_putn(out, prop_lower, prop_len);
                    nc_buf_putc(out, ':');
                    nc_buf_putn(out, val, val_len);
                    count++;
                }
            }
        }

        if (end >= len) break;
        i = end + 1;
    }

    return count > 0;
}

static int clean_attr(const char *tag, const char *name, const char *raw, size_t raw_len,
                      NcBuf *out, int *boolean)
{
    NcBuf value;
    int ok = 0;

    *boolean = 0;
    if (!tag_attr_allowed(tag, name)) return 0;
    if (strcmp(tag, "details") == 0 && strcmp(name, "open") == 0) {
        *boolean = 1;
        return 1;
    }

    nc_buf_init(&value);
    nc_html_entity_decode(raw, raw_len, &value);

    if (strcmp(name, "href") == 0 || strcmp(name, "cite") == 0) {
        ok = clean_url(value.data ? value.data : "", value.len, 0, out);
    } else if (strcmp(name, "src") == 0) {
        ok = clean_url(value.data ? value.data : "", value.len, 1, out);
    } else if (strcmp(name, "class") == 0) {
        ok = clean_class(value.data ? value.data : "", value.len, out);
    } else if (strcmp(name, "id") == 0) {
        ok = clean_id(value.data ? value.data : "", value.len, out);
    } else if (strcmp(name, "style") == 0) {
        ok = clean_style(value.data ? value.data : "", value.len, out);
    } else if (strcmp(name, "width") == 0 || strcmp(name, "height") == 0) {
        ok = clean_dimension(value.data ? value.data : "", value.len, out);
    } else if (strcmp(name, "colspan") == 0 || strcmp(name, "rowspan") == 0 ||
               strcmp(name, "span") == 0) {
        ok = clean_span(value.data ? value.data : "", value.len, out);
    } else if (strcmp(name, "scope") == 0) {
        const char *v = value.data ? value.data : "";
        ok = strcmp(v, "row") == 0 || strcmp(v, "col") == 0 ||
             strcmp(v, "rowgroup") == 0 || strcmp(v, "colgroup") == 0;
        if (ok) nc_buf_putn(out, v, value.len);
    } else if (strcmp(name, "align") == 0) {
        const char *v = value.data ? value.data : "";
        ok = strcmp(v, "left") == 0 || strcmp(v, "center") == 0 ||
             strcmp(v, "right") == 0 || strcmp(v, "justify") == 0;
        if (ok) nc_buf_putn(out, v, value.len);
    } else if (strcmp(name, "dir") == 0) {
        const char *v = value.data ? value.data : "";
        ok = strcmp(v, "ltr") == 0 || strcmp(v, "rtl") == 0 || strcmp(v, "auto") == 0;
        if (ok) nc_buf_putn(out, v, value.len);
    } else if (strcmp(name, "start") == 0) {
        ok = clean_start(value.data ? value.data : "", value.len, out);
    } else if (strcmp(name, "type") == 0) {
        const char *v = value.data ? value.data : "";
        ok = strcmp(v, "1") == 0 || strcmp(v, "a") == 0 || strcmp(v, "A") == 0 ||
             strcmp(v, "i") == 0 || strcmp(v, "I") == 0;
        if (ok) nc_buf_putn(out, v, value.len);
    } else if (strcmp(name, "lang") == 0) {
        ok = clean_lang(value.data ? value.data : "", value.len, out);
    } else if (strcmp(name, "datetime") == 0) {
        ok = clean_datetime(value.data ? value.data : "", value.len, out);
    } else if (strcmp(name, "role") == 0) {
        ok = clean_role(value.data ? value.data : "", value.len, out);
    } else {
        ok = clean_text(value.data ? value.data : "", value.len, out);
    }

    nc_buf_free(&value);
    return ok;
}

static int parse_tag_name(const char *s, size_t len, size_t *pos, char *name, size_t cap)
{
    size_t start = *pos;
    size_t i = start;
    if (i >= len || !is_alpha_char((unsigned char)s[i])) return 0;
    i++;
    while (i < len && (is_alpha_char((unsigned char)s[i]) ||
                       is_digit_char((unsigned char)s[i]) || s[i] == '-')) i++;
    if (i - start >= cap) return 0;
    lower_copy(name, cap, s + start, i - start);
    *pos = i;
    return 1;
}

static int parse_attr_name(const char *s, size_t len, size_t *pos, char *name, size_t cap)
{
    size_t start = *pos;
    size_t i = start;
    if (i >= len || !is_name_start((unsigned char)s[i])) return 0;
    i++;
    while (i < len && is_name_char((unsigned char)s[i])) i++;
    if (i - start >= cap) return 0;
    lower_copy(name, cap, s + start, i - start);
    *pos = i;
    return 1;
}

static int parse_attr(const char *s, size_t len, size_t *pos, char *name, size_t cap,
                      const char **value, size_t *value_len, int *has_value)
{
    size_t i = *pos;

    *has_value = 0;
    if (!parse_attr_name(s, len, &i, name, cap)) return 0;

    while (i < len && is_space_char((unsigned char)s[i])) i++;

    if (i < len && s[i] == '=') {
        i++;
        while (i < len && is_space_char((unsigned char)s[i])) i++;
        if (i >= len) return 0;
        *has_value = 1;
        if (s[i] == '"' || s[i] == '\'') {
            char quote = s[i];
            size_t start;
            i++;
            start = i;
            while (i < len && s[i] != quote) i++;
            if (i >= len) return 0;
            *value = s + start;
            *value_len = i - start;
            i++;
        } else {
            size_t start = i;
            while (i < len && !is_space_char((unsigned char)s[i]) && s[i] != '"' &&
                   s[i] != '\'' && s[i] != '=' && s[i] != '<' && s[i] != '>' &&
                   s[i] != '`') i++;
            *value = s + start;
            *value_len = i - start;
        }
    } else {
        *value = s + i;
        *value_len = 0;
    }

    *pos = i;
    return 1;
}

static int seen_attr(char seen[][32], int count, const char *name)
{
    int i;
    for (i = 0; i < count; i++) {
        if (strcmp(seen[i], name) == 0) return 1;
    }
    return 0;
}

static int is_self_closing(const char *s, size_t len, size_t pos)
{
    while (pos < len && is_space_char((unsigned char)s[pos])) pos++;
    return pos + 1 < len && s[pos] == '/' && s[pos + 1] == '>';
}

int nc_html_markup(const char *s, size_t len, size_t *consumed, NcBuf *out,
                   int *kind, char *name, size_t name_cap, int *self_closing)
{
    size_t i;

    if (consumed) *consumed = 0;
    if (kind) *kind = 0;
    if (self_closing) *self_closing = 0;
    if (len < 3 || s[0] != '<') return NC_HTML_NOT_TAG;

    if (s[1] == '!') {
        if (len >= 4 && s[2] == '-' && s[3] == '-') {
            const char *end = NULL;
            for (i = 4; i + 2 < len; i++) {
                if (s[i] == '-' && s[i + 1] == '-' && s[i + 2] == '>') {
                    end = s + i + 3;
                    break;
                }
            }
            if (!end) return NC_HTML_NOT_TAG;
            *consumed = (size_t)(end - s);
            return NC_HTML_DECLARATION;
        }
        if (len >= 9 && ci_starts(s, len, "<![CDATA[")) {
            const char *end = NULL;
            for (i = 9; i + 2 < len; i++) {
                if (s[i] == ']' && s[i + 1] == ']' && s[i + 2] == '>') {
                    end = s + i + 3;
                    break;
                }
            }
            if (!end) return NC_HTML_NOT_TAG;
            *consumed = (size_t)(end - s);
            return NC_HTML_DECLARATION;
        }
        if (is_alpha_char((unsigned char)s[2])) {
            const char *end = memchr(s + 2, '>', len - 2);
            if (!end) return NC_HTML_NOT_TAG;
            *consumed = (size_t)(end - s) + 1;
            return NC_HTML_DECLARATION;
        }
        return NC_HTML_NOT_TAG;
    }

    if (s[1] == '?') {
        const char *end = NULL;
        for (i = 2; i + 1 < len; i++) {
            if (s[i] == '?' && s[i + 1] == '>') {
                end = s + i + 2;
                break;
            }
        }
        if (!end) return NC_HTML_NOT_TAG;
        *consumed = (size_t)(end - s);
        return NC_HTML_DECLARATION;
    }

    if (s[1] == '/') {
        i = 2;
        if (!parse_tag_name(s, len, &i, name, name_cap)) return NC_HTML_NOT_TAG;
        while (i < len && is_space_char((unsigned char)s[i])) i++;
        if (i >= len || s[i] != '>') return NC_HTML_NOT_TAG;
        *consumed = i + 1;
        *kind = 2;
        if (tag_allowed(name) && !tag_void(name)) {
            nc_buf_puts(out, "</");
            nc_buf_puts(out, name);
            nc_buf_putc(out, '>');
            return NC_HTML_ALLOWED;
        }
        return NC_HTML_DISALLOWED;
    }

    i = 1;
    if (!parse_tag_name(s, len, &i, name, name_cap)) return NC_HTML_NOT_TAG;

    {
        NcBuf attrs;
        char seen[32][32];
        int seen_count = 0;
        int done = 0;
        int self = 0;
        int has_href = 0;

        nc_buf_init(&attrs);
        while (!done) {
            char attr[32];
            const char *value = NULL;
            size_t value_len = 0;
            int has_value = 0;
            NcBuf cleaned;
            int boolean = 0;

            while (i < len && is_space_char((unsigned char)s[i])) i++;
            if (i >= len) {
                nc_buf_free(&attrs);
                return NC_HTML_NOT_TAG;
            }
            if (s[i] == '>') {
                i++;
                done = 1;
                break;
            }
            if (s[i] == '/' && i + 1 < len && s[i + 1] == '>') {
                i += 2;
                self = 1;
                done = 1;
                break;
            }

            if (!parse_attr(s, len, &i, attr, sizeof(attr), &value, &value_len, &has_value)) {
                nc_buf_free(&attrs);
                return NC_HTML_NOT_TAG;
            }
            (void)has_value;

            nc_buf_init(&cleaned);
            if (clean_attr(name, attr, value ? value : "", value_len, &cleaned, &boolean)) {
                if (!seen_attr(seen, seen_count, attr)) {
                    if (seen_count < 32) {
                        lower_copy(seen[seen_count], sizeof(seen[0]), attr, strlen(attr));
                        seen_count++;
                    }
                    nc_buf_putc(&attrs, ' ');
                    nc_buf_puts(&attrs, attr);
                    if (!boolean) {
                        nc_buf_puts(&attrs, "=\"");
                        nc_escape_html_attr(&attrs, cleaned.data ? cleaned.data : "");
                        nc_buf_putc(&attrs, '"');
                    }
                    if (strcmp(attr, "href") == 0) has_href = 1;
                }
            }
            nc_buf_free(&cleaned);
        }

        if (!tag_allowed(name)) {
            nc_buf_free(&attrs);
            *consumed = i;
            *kind = self ? 3 : 1;
            *self_closing = self;
            return NC_HTML_DISALLOWED;
        }

        nc_buf_putc(out, '<');
        nc_buf_puts(out, name);
        if (attrs.len > 0) nc_buf_putn(out, attrs.data, attrs.len);
        if (strcmp(name, "a") == 0 && has_href) {
            nc_buf_puts(out, " rel=\"noopener nofollow\"");
        }
        if (strcmp(name, "img") == 0) {
            nc_buf_puts(out, " loading=\"lazy\"");
        }
        nc_buf_putc(out, '>');
        if (self && !tag_void(name)) {
            nc_buf_puts(out, "</");
            nc_buf_puts(out, name);
            nc_buf_putc(out, '>');
        }
        nc_buf_free(&attrs);

        *consumed = i;
        *kind = (self || tag_void(name)) ? 3 : 1;
        *self_closing = self;
        return NC_HTML_ALLOWED;
    }
}

static size_t skip_element(const char *s, size_t len, size_t pos, const char *name)
{
    size_t depth = 1;
    size_t i = pos;

    while (i < len) {
        if (s[i] != '<') {
            i++;
            continue;
        }
        if (i + 1 < len && s[i + 1] == '/') {
            size_t j = i + 2;
            size_t start = j;
            while (j < len && (is_alpha_char((unsigned char)s[j]) ||
                               is_digit_char((unsigned char)s[j]) || s[j] == '-')) j++;
            if (j > start && j - start < 64) {
                char close_name[64];
                lower_copy(close_name, sizeof(close_name), s + start, j - start);
                if (strcmp(close_name, name) == 0) {
                    while (j < len && is_space_char((unsigned char)s[j])) j++;
                    if (j < len && s[j] == '>') {
                        depth--;
                        if (depth == 0) return j + 1;
                    }
                }
            }
        } else if (i + 1 < len && is_alpha_char((unsigned char)s[i + 1])) {
            size_t j = i + 1;
            size_t start = j;
            while (j < len && (is_alpha_char((unsigned char)s[j]) ||
                               is_digit_char((unsigned char)s[j]) || s[j] == '-')) j++;
            if (j > start && j - start < 64) {
                char open_name[64];
                lower_copy(open_name, sizeof(open_name), s + start, j - start);
                if (strcmp(open_name, name) == 0 && !is_self_closing(s, len, j)) depth++;
            }
        }
        i++;
    }

    return len;
}

char *nc_html_sanitize(NcArena *arena, const char *src, size_t len)
{
    NcBuf out;
    char stack[64][32];
    int stack_len = 0;
    size_t i = 0;

    nc_buf_init(&out);
    while (i < len) {
        if (src[i] == '<') {
            NcBuf tag;
            size_t consumed = 0;
            int kind = 0;
            int self = 0;
            char name[64];
            int result;

            nc_buf_init(&tag);
            result = nc_html_markup(src + i, len - i, &consumed, &tag, &kind,
                                    name, sizeof(name), &self);
            if (result == NC_HTML_ALLOWED) {
                if (kind == 2) {
                    if (stack_len > 0 && strcmp(stack[stack_len - 1], name) == 0) {
                        stack_len--;
                        nc_buf_putn(&out, tag.data ? tag.data : "", tag.len);
                    }
                } else {
                    if (kind == 1 && stack_len < 64) {
                        strncpy(stack[stack_len], name, sizeof(stack[0]) - 1);
                        stack[stack_len][sizeof(stack[0]) - 1] = '\0';
                        stack_len++;
                    }
                    nc_buf_putn(&out, tag.data ? tag.data : "", tag.len);
                }
                i += consumed;
            } else if (result == NC_HTML_DISALLOWED) {
                i += consumed;
                if (kind == 1 && !self && nc_html_drop_content(name)) {
                    i = skip_element(src, len, i, name);
                }
            } else if (result == NC_HTML_DECLARATION) {
                i += consumed;
            } else {
                if (ci_starts(src + i, len - i, "<!--") ||
                    ci_starts(src + i, len - i, "<?") ||
                    ci_starts(src + i, len - i, "<![CDATA[")) {
                    i = len;
                } else {
                    nc_buf_puts(&out, "&lt;");
                    i++;
                }
            }
            nc_buf_free(&tag);
        } else {
            size_t j = i;
            NcBuf decoded;
            while (j < len && src[j] != '<') j++;
            nc_buf_init(&decoded);
            nc_html_entity_decode(src + i, j - i, &decoded);
            nc_escape_html_text(&out, decoded.data ? decoded.data : "", decoded.len);
            nc_buf_free(&decoded);
            i = j;
        }
    }

    while (stack_len > 0) {
        stack_len--;
        nc_buf_puts(&out, "</");
        nc_buf_puts(&out, stack[stack_len]);
        nc_buf_putc(&out, '>');
    }

    {
        size_t start = 0;
        size_t end = out.len;
        char *result;
        while (start < end && is_space_char((unsigned char)out.data[start])) start++;
        while (end > start && is_space_char((unsigned char)out.data[end - 1])) end--;
        result = nc_arena_strndup(arena, out.data ? out.data + start : "", end - start);
        nc_buf_free(&out);
        return result;
    }
}

int nc_html_block(const char *line, char *tag, size_t tag_cap, int *end_mode)
{
    const char *p = line;
    size_t spaces = 0;
    size_t i;

    if (tag_cap == 0) return 0;

    while (p[spaces] == ' ' || p[spaces] == '\t') spaces++;
    if (spaces > 3) return 0;

    if (strncmp(p + spaces, "<!--", 4) == 0) {
        strncpy(tag, "!--", tag_cap - 1);
        tag[tag_cap - 1] = '\0';
        if (end_mode) *end_mode = 2;
        return 1;
    }

    p += spaces;
    if (*p != '<') return 0;
    p++;
    if (*p == '/') p++;
    if (!is_alpha_char((unsigned char)*p)) return 0;

    i = 0;
    while (p[i] && (is_alpha_char((unsigned char)p[i]) ||
                    is_digit_char((unsigned char)p[i]) || p[i] == '-')) i++;
    if (i == 0 || i >= tag_cap) return 0;
    if (!(is_space_char((unsigned char)p[i]) || p[i] == '/' || p[i] == '>')) {
        return 0;
    }

    lower_copy(tag, tag_cap, p, i);
    if (!HAS(block_tags, tag)) return 0;

    if (strcmp(tag, "pre") == 0) *end_mode = 1;
    else if (tag_void(tag)) *end_mode = 3;
    else *end_mode = 0;
    return 1;
}
