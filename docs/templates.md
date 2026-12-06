---
title: Templates
summary: Template calls, parameters, defaults, lookup order, and recursion.
sort: 50
---

Templates are reusable NomenCode or HTML fragments. They are an extension of
this implementation, not part of the core `{}` / `::` syntax.

## Call a template

```text
{{Card|title=Hello|body=Some {b}content{/b}.}}
```

Arguments are separated by `|`. An argument with `key=value` is named; anything
else is positional. Values are trimmed.

## Read parameters

A template body uses triple braces:

```text
:: {{{title}}}
{{{body|No body supplied.}}}
```

Positional parameters are `{{{1}}}`, `{{{2}}}`, and so on. Named parameters use
their key. The text after `|` is the default when the argument is missing or
empty.

A missing parameter without a default renders as an empty string and produces a
warning.

## Where templates live

```json
{
  "templates": {
    "paths": ["templates"],
    "extensions": [".nomen", ".html"],
    "depth": 16
  }
}
```

- `paths` is searched in order. Relative paths resolve against the directory
  containing the config file; absolute paths are accepted.
- `extensions` is tried in order. `{{Card}}` looks for
  `templates/Card.nomen`, then `templates/Card.html`.
- Names may contain subdirectories: `{{ui/Button}}`.

### Name prefixes

Use `prefixes` to map a name prefix to a subdirectory:

```json
{
  "templates": {
    "paths": ["templates"],
    "prefixes": {"UI:": "ui"}
  }
}
```

`{{UI:Button}}` now looks for `templates/ui/Button.nomen`. The longest matching
prefix wins. A prefix may map to an absolute directory.

## NomenCode and HTML templates

A `.nomen` template is parsed as NomenCode. Its parameters are inserted before
parsing, so an argument may contain NomenCode.

An `.html` template is inserted as raw HTML. Its parameters are HTML-escaped.

```text
<span class="badge">{{{text|badge}}}</span>
```

## Recursion

Templates can call other templates. The depth is limited by `templates.depth`
(default 16). Exceeding it produces an error and a recursion diagnostic.

## Validation

`nomencode check` reports missing template files. Template bodies are parsed in
template mode, so `{{{parameter}}}` is accepted there. Nested template problems
are reported when the page is rendered by `run`, `render`, `md`, or `serve`.
