---
title: Conversions
summary: NomenCode to Markdown, Markdown to NomenCode, and HTML to NomenCode.
sort: 80
---

## NomenCode to Markdown

```
nomencode md page.nomen
```

The document is parsed first, so templates are expanded and modules run.
Formatting maps to Markdown:

| NomenCode | Markdown |
|---|---|
| `::` headings | `##` headings |
| `{b}` | `**bold**` |
| `{i}` | `*italic*` |
| `{s}` | `~~strikethrough~~` |
| `{code}` | backtick code span |
| `{link:...}` / `{url:...}` | `[label](target)` |
| `{img:...}` | `![alt](src)` |
| `::*` / `::#` | `-` / `1.` lists |
| `::>` | `> ` quote |
| `::code` | fenced code block |
| `::table` | pipe table |
| `::html` | raw HTML |
| `::---` | `---` |

`{u}`, `{mark}`, `{sub}`, `{sup}`, and `{small}` become inline HTML because
Markdown has no equivalent.

HTML template output and HTML module output are inserted as raw HTML.

## Markdown to NomenCode

```
nomencode from-md page.md
```

Supported:

- ATX headings (`#` through `######`) and setext headings
- Unordered and ordered lists, including nested lists
- Block quotes
- Fenced and indented code blocks
- Horizontal rules
- Emphasis, strong emphasis, strikethrough
- Inline code spans
- Inline links, reference links, images
- Autolinks
- Backslash escapes
- HTML entities

Mapping notes:

- NomenCode has no level-1 heading, so `#` and `##` both become `::`.
- Tables map to `::table` blocks; task lists remain paragraph text.
- Raw HTML in Markdown is kept; NomenCode renders it through the same allowlist
  as other HTML in a document.
- Reference definitions are removed from the output.

## HTML to NomenCode

```
nomencode from-html page.html
```

Common elements map directly:

| HTML | NomenCode |
|---|---|
| `h1`–`h6` | `::` through `::::::` |
| `p` | paragraph |
| `ul` / `ol` / `li` | `::*` / `::#` lists |
| `blockquote` | `::>` |
| `pre` / `code` | `::code` block |
| `strong` / `b` | `{b}` |
| `em` / `i` | `{i}` |
| `u`, `s`, `del`, `sub`, `sup`, `mark`, `small` | matching tags |
| `a` | `{link:...}` or `{url:...}` |
| `img` | `{img:...}` |
| `br` | `{br}` |
| `hr` | `::---` |

`script`, `style`, and `head` are dropped. Unknown elements are unwrapped.
`table` maps to a `::table` block. HTML entities are decoded.

## Limits

Conversions are best effort. Neither direction can preserve every document.
Round-tripping through Markdown will lose NomenCode features that Markdown does
not have, such as template calls that were expanded, custom module output, and
heading-level distinctions.
