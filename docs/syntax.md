---
title: Syntax
summary: Block elements, inline formatting, links, directives, and escaping.
sort: 40
---

NomenCode uses `::` at the start of a line for block elements and `{...}` inside
text for inline elements.

## Blocks

```text
:: Heading level 2
::: Heading level 3
:::: Heading level 4
::::: Heading level 5
:::::: Heading level 6

::* Unordered item
::** Nested unordered item
::# Ordered item
::## Nested ordered item

::> Quote line
::> Second quote line

::---
```

A list item's nesting level is the number of `*` or `#` characters. Items of a
different type at the same level start a new list.

A code block runs until `::end`:

```text
::code php
echo "hello";
::end
```

The language name is optional. Code block content is not parsed.

Paragraphs are separated by blank lines. Lines inside one paragraph are joined
with a space when rendered.

## Tables

A table runs from `::table` to `::end`. The first row is the header. An optional
second row of `---` cells sets alignment: `:---` left, `---:` right, `:---:`
center.

```text
::table
| Key | Meaning |
| :--- | ---: |
| engine | Parser implementation |
| {code}html{/code} | Allow ::html blocks |
::end
```

Cell text uses inline syntax. A `|` inside `{...}` or `{code}...{/code}` does not
split the cell; a literal pipe is written `\|`.

## HTML

Common HTML can be written directly. A block-level tag alone on a line starts an
HTML block and ends at the next blank line; `pre` ends at `</pre>` and comments
end at `-->`. Inline tags stay inside normal text.

```text
<div class="infobox">
<h3>Infobox</h3>
<p>Common structure tags and attributes are kept.</p>
</div>

Text with <kbd>Ctrl</kbd> and <a href="/about">a link</a>.
```

`::html` is the explicit form for blocks that contain blank lines:

```text
::html
<div class="infobox">
<h3>Infobox</h3>

<p>Common structure tags and attributes are kept.</p>
</div>
::end
```

Both forms pass through the same allowlist. `script`, `style`, iframes, form
controls, SVG, MathML, event attributes, and `javascript:` / `data:` URLs are
removed. Inline styles are limited to colors, borders, spacing, size, and
alignment. `--allow-html` passes `::html` contents through unchanged for a
trusted local file.

## Inline

| Form | Result |
|---|---|
| `{b}text{/b}` | Bold |
| `{i}text{/i}` | Italic |
| `{u}text{/u}` | Underline |
| `{s}text{/s}` | Strikethrough |
| `{code}text{/code}` | Inline code, content is not parsed |
| `{sub}text{/sub}` | Subscript |
| `{sup}text{/sup}` | Superscript |
| `{mark}text{/mark}` | Highlight |
| `{small}text{/small}` | Small text |
| `{link:/about|About}` | Internal link |
| `{url:https://example.com|Example}` | External link |
| `{img:/logo.png|Logo}` | Image |
| `{br}` | Line break |

`{strong}`, `{em}`, and `{del}` are aliases for `{b}`, `{i}`, and `{s}`.

Tags can be nested:

```text
{b}Bold with {i}italic{/i} inside{/b}
```

## Links

- `/path`, `#anchor`, and `?query` become links.
- `plugin:slug` points to `/special/plugins#plugin-slug`.
- Any other target becomes a red link (`span.nc-redlink`).

External links accept `http`, `https`, `mailto`, and relative targets. Other
schemes are rejected.

## Escaping

Write a literal brace or other syntax character with a backslash:

```text
\{b\} is shown as text.
```

`<offnomen>...</offnomen>` keeps its content as unparsed text.

Unknown tags and functions produce a warning and remain literal text.
Unclosed tags also stay literal. `--strict` turns warnings into errors.

## Directives

Directives occupy their own line:

```text
@title Page title
@description A short description
@redirect|target=/about.nomen
```

`@title` and `@description` set page metadata. `@redirect` must appear before any
content. The server answers a redirect with `302`; `render --full` emits a meta
refresh.

## Heading levels

NomenCode has no level-1 heading. The first heading level is `::`, which renders
as `h2`. Markdown `#` is converted to the same level.
