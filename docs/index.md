---
title: NomenCode
summary: A C11 implementation of the NomenCode content language, with converters and a development server.
sort: 10
---

NomenCode reads `.nomen` documents, renders HTML, converts content between
NomenCode, Markdown, and HTML, and can serve a directory as a small website.

The native syntax uses `{tag}` for inline formatting and `::` for block elements.
HTML fragments are accepted through a tag and attribute allowlist. Templates,
external modules, and document directives are extensions provided by this
implementation.

## Quick start

1. Download a binary from [dl.caellab.com](https://dl.caellab.com/file/nomencode/)
   (mirror: [GitHub Releases](https://github.com/NomenID/NomenCode/releases)) or build
   from source. See [Installation](install.md).
2. Validate a page:

   ```
   nomencode check index.nomen
   ```

3. Render it:

   ```
   nomencode render index.nomen --full
   ```

4. Preview a directory:

   ```
   nomencode serve .
   ```

5. Open one document in the browser:

   ```
   nomencode open index.nomen
   ```

## Documentation

- [Installation](install.md): release binaries and building from source
- [Command line](cli.md): every command and option
- [Syntax](syntax.md): blocks, inline formatting, links, directives
- [HTML](html.md): inline and block HTML, allowlist, URL and style rules
- [Templates](templates.md): transclusion, parameters, lookup order
- [Modules](modules.md): external commands, triggers, JSON protocol, symbols
- [Configuration](configuration.md): file discovery, global and system paths
- [Conversions](conversions.md): Markdown and HTML conversion
- [Server](server.md): routing, indexes, static policy, redirects, running servers
- [Development](development.md): source layout, tests, library use, license

## Example

```text
@title Hello

:: Welcome

This page uses {b}bold{/b}, {i}italic{/i}, and a {link:/about|link}.

::* First item
::* Second item

{{Card|title=Card title|body=Template content.}}
```

The complete syntax reference is in [Syntax](syntax.md).

## License

NomenCode is dual-licensed under GPL-2.0-only or GPL-3.0-only, at your option.
Later GPL versions do not apply. See the repository's `LICENSE` and `LICENSES/`
directory.
