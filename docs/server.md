---
title: Server
summary: Preview a directory, with .nomen pages rendered and other files served unchanged.
sort: 90
---

```
nomencode serve <dir> [--host <host>] [--port <port>]
```

The server is single-threaded and intended for local preview, not production.

## Routing

- A request for a `.nomen` file is parsed and rendered as HTML.
- Other files are sent unchanged with a content type based on their extension.
- A directory request tries the configured index files, then shows a directory
  listing.
- Extension-less paths try `name.nomen`, `name/index.nomen`, `name.html`, and
  `name/index.html`.

Defaults come from the `serve` section of the configuration:

```json
{
  "serve": {
    "host": "127.0.0.1",
    "port": 8080,
    "index": ["index.nomen", "index.html"]
  }
}
```

`--host` and `--port` override the config.

## Errors and redirects

A page with parse errors returns `500` and an HTML page listing diagnostics. A
page with `@redirect` returns `302` with a `Location` header.

## Security

- Dotfiles and `nomencode.config.json` are not served.
- Path traversal is rejected; decoded paths must stay under the served root.
- No directory execution, CGI, or upload handling exists.

Template and module paths resolve relative to the config directory, not the
requested URL.

## Stop

Press Ctrl+C. The accept loop checks for cancellation about twice per second.
