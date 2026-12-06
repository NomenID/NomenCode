---
title: HTML
summary: Inline and block HTML, the tag and attribute allowlist, and how unsafe content is removed.
sort: 45
---

NomenCode 3.0 and later accept HTML inside `.nomen` documents. Inline tags sit in normal
text; a block tag alone on a line starts an HTML block. Both forms go through
the same tag and attribute allowlist.

HTML is a fragment, not a full page. `html`, `head`, `body`, `script`, and
`style` are not allowed; the renderer supplies the page around your content.

## Inline HTML

```text
Press <kbd>Ctrl</kbd> + <kbd>C</kbd>, or open <a href="/about">About</a>.
```

Only allowlisted tags become HTML. Other tags stay visible as text. An unclosed
inline tag is closed at the end of the paragraph.

## Block HTML

A line that starts with an allowlisted block tag begins a block:

```text
<div class="infobox">
<h3>Infobox</h3>
<p>Common structure tags and attributes are kept.</p>
</div>
```

The block ends at the next blank line. `pre` ends at `</pre>`, a comment ends at
`-->`, and void tags such as `hr` occupy one line. Lines inside the block are not
parsed as `::` blocks or `@` directives.

Use `::html` when the block contains blank lines:

```text
::html
<div class="infobox">
<h3>Infobox</h3>

<p>Common structure tags and attributes are kept.</p>
</div>
::end
```

## Allowed tags

| Group | Tags |
|---|---|
| Structure | `div`, `span`, `p` |
| Headings | `h1`–`h6` |
| Text | `abbr`, `b`, `bdi`, `cite`, `code`, `dfn`, `em`, `i`, `ins`, `kbd`, `mark`, `q`, `s`, `samp`, `small`, `strong`, `sub`, `sup`, `u`, `var` |
| Blocks | `blockquote`, `pre`, `hr`, `figure`, `figcaption`, `details`, `summary` |
| Lists | `ul`, `ol`, `li`, `dl`, `dt`, `dd` |
| Tables | `table`, `caption`, `colgroup`, `col`, `thead`, `tbody`, `tfoot`, `tr`, `th`, `td` |
| Links and media | `a`, `img` |
| Data and time | `data`, `time` |

`br`, `col`, `hr`, and `img` are void tags. Everything else needs a closing tag;
a self-closing non-void tag such as `<div />` is written as `<div></div>`.

## Attributes

These attributes are accepted on every allowed tag:

| Attribute | Notes |
|---|---|
| `class` | Letters, digits, `_`, `-`, and whitespace |
| `dir` | `ltr`, `rtl`, or `auto` |
| `id` | 1–64 letters, digits, `_`, or `-` |
| `lang` | Language tag such as `en` or `zh-Hans` |
| `style` | Limited inline CSS; see below |
| `title` | Plain text, up to 512 bytes |

These ARIA attributes are also accepted everywhere:

`aria-controls`, `aria-describedby`, `aria-expanded`, `aria-hidden`,
`aria-label`, `aria-labelledby`, `aria-level`, `role`.

Tag-specific attributes:

| Tag | Attributes |
|---|---|
| `a` | `href` |
| `blockquote`, `q` | `cite` |
| `col`, `colgroup` | `span` |
| `data` | `value` |
| `details` | `open` |
| `img` | `alt`, `height`, `src`, `width` |
| `ol` | `start`, `type` |
| `td`, `th` | `align`, `colspan`, `rowspan`, `scope` |
| `time` | `datetime` |

`open` is a boolean attribute. Every other attribute needs a value.

### URL values

`href`, `cite`, and `src` accept relative URLs and `http` / `https` links;
`href` and `cite` also accept `mailto:`. The value is decoded, control
characters are removed, and then these are rejected:

- `javascript:`, `data:`, `vbscript:`, and other schemes
- protocol-relative addresses such as `//example.com`
- backslash forms such as `\\example.com`, `/\example.com`, and `\/example.com`

`src` accepts only `http`, `https`, and relative URLs, so `data:` images are not
allowed.

### Inline styles

`style` keeps these properties:

`background`, `background-color`, `border`, `border-collapse`, `border-color`,
`border-style`, `border-width`, `clear`, `color`, `float`, `font-size`,
`font-style`, `font-weight`, `line-height`, `margin`, `max-width`, `min-width`,
`padding`, `text-align`, `vertical-align`, `white-space`, `width`.

Values containing `url()`, `expression`, `@import`, `behavior`, or `javascript:`
are dropped. The remaining value may use letters, digits, `#`, `%`, `.`, `,`,
whitespace, parentheses, `-`, `+`, and `/`.

### Other values

| Attribute | Accepted |
|---|---|
| `width`, `height` | Up to five digits, optional `%` |
| `colspan`, `rowspan`, `span` | 1–1000 |
| `scope` | `row`, `col`, `rowgroup`, `colgroup` |
| `align` | `left`, `center`, `right`, `justify` |
| `start` | Optional `-`, up to six digits |
| `type` | `1`, `a`, `A`, `i`, `I` |
| `datetime` | Digits, `T`, `:`, `+`, `-`, `.`, `Z`, and spaces |

## Removed content

These elements are removed. Elements with content also lose everything inside
them:

`script`, `style`, `iframe`, `object`, `embed`, `form`, `button`, `input`,
`select`, `option`, `textarea`, `svg`, `math`, `template`, `audio`, `video`,
`canvas`, `noscript`, `meta`, `link`, `base`, `source`, `track`.

Unknown block tags are unwrapped: the tag disappears, the text stays. Unknown
inline tags stay visible as text. Event attributes such as `onclick` and
`onerror` are never kept.

## Trusted local files

`--allow-html` passes the contents of `::html` blocks through without filtering.
It is meant for files you wrote yourself. Bare block and inline tags are always
filtered, even with this option.

```text
nomencode render trusted.nomen --allow-html
```

## In Nomen

Nomen uses the same allowlist in page bodies, `@nomencode` pages, and
`templates/` pages. The site switch is `html` in `config/nomencode.php` and
`config/plugins/pages.json`; both default to `true`. Setting it to `false`
shows HTML as text.

When the C engine is enabled, text containing bare HTML or `::html` is still
rendered by the PHP side, so the output matches the Pages plugin.

## Examples

An infobox:

```text
<div class="infobox" style="border:1px solid #d0d7de;padding:12px">
<h3>Infobox</h3>
<p>Common structure tags and attributes are kept.</p>
</div>
```

Collapsible details:

```text
<details open>
<summary>More</summary>
<p>The content inside the block is rendered normally.</p>
</details>
```

An inline keyboard shortcut and a date:

```text
Press <kbd>Ctrl</kbd> + <kbd>S</kbd>. Updated <time datetime="2026-12-06">6 December 2026</time>.
```

A figure and a table:

```text
<figure>
<img src="/images/example.png" alt="Example" width="640">
<figcaption>The image and caption are separate elements.</figcaption>
</figure>

<table>
<thead>
<tr><th scope="col">Name</th><th scope="col">Value</th></tr>
</thead>
<tbody>
<tr><td>engine</td><td>Parser implementation</td></tr>
</tbody>
</table>
```

## Limits

- A bare HTML block cannot contain blank lines. Use `::html ... ::end` when it
  needs paragraph breaks.
- `data-*` attributes, `target`, `rel`, `srcset`, and `loading` are not accepted
  as input. `a` links get `rel="noopener nofollow"` and images get
  `loading="lazy"` automatically.
- Inline styles are deliberately small. Layout that needs more belongs in the
  site stylesheet and a `class`.
- In Nomen, HTML is sanitized after template expansion. A parameter that
  contains `onclick` or `javascript:` does not get through.
