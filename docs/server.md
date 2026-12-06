---
title: Server
summary: Preview a directory, with .nomen pages rendered and static files controlled by policy.
sort: 90
---

```
nomencode serve <dir> [--host <host>] [--port <port>]
```

The server is single-threaded and intended for local preview, not production.

## Routing

- A request for a `.nomen` file is parsed and rendered as HTML.
- Other files are sent unchanged when the static policy allows them.
- A directory request tries the configured index files, then shows a directory
  listing when listings are enabled.
- Extension-less paths try `name.nomen`, `name/index.nomen`, `name.html`, and
  `name/index.html`, skipping candidates the static policy denies.

Defaults come from the `serve` section of the configuration:

```json
{
  "serve": {
    "host": "127.0.0.1",
    "port": 32919,
    "index": ["index.nomen", "index.html"],
    "static": true,
    "static_extensions": [],
    "list": true,
    "denied_status": 404,
    "denied_body": "Not Found\n",
    "redirect_status": 302
  }
}
```

`--host`, `--port`, `--static`, `--static-ext`, `--list`, `--deny-status`,
`--deny-body`, and `--redirect-status` override the config.

## Static files

`.nomen` documents are always served. `serve.static` controls everything else:

| Value | Behavior |
|---|---|
| `true` / `"allow"` | Serve any file in the directory |
| `false` / `"deny"` / `"nomen"` | Serve only `.nomen` documents |

When `serve.static_extensions` is not empty, only files with those extensions
(and `.nomen` documents) are served. Extensions may be written with or without
the leading dot.

Denied requests return `serve.denied_status` and `serve.denied_body`. The
default is `404` with `Not Found`, which hides the file. Use `403` and a message
when a visible refusal is better.

Directory listings follow the same rules: listings are shown only when
`serve.list` is true and static files are enabled. A directory without an index
is otherwise denied.

## Running servers

`nomencode open <file>` uses the file's directory as the server root and opens
the page in the default browser. The Windows installer registers `.nomen` files
for this command; the Linux archives include a desktop entry and MIME type.

If a server for the same directory is already running, `open` reuses it and
opens the page on its port. If another directory is served on the port, `open`
exits with code `3` and prints the commands:

```
nomencode open "D:\docs\page.nomen" --another
nomencode open "D:\docs\page.nomen" --restart
nomencode stop 1234
```

`--another` keeps the running server and starts the new one on a free port.
`--restart` stops the running server and reuses its port. The file association
passes `--gui`, which shows the same choices in a dialog. Without `--gui`, the
command never prompts.

`serve` records its server too. `nomencode status` lists every running server
with its pid, URL, and directory. `nomencode stop` stops all of them, or one
server by pid or `--port`.

The records are `server-<pid>.json` files next to the user-global config. Set
`NOMENCODE_STATE_DIR` to use another directory.

`--no-browser` prints the page URL without launching a browser.

## Errors and redirects

A page with parse errors returns `500` and an HTML page listing diagnostics. A
page with `@redirect` returns `302` by default. The directive accepts
`code=301`, `code=302`, `status=`, `permanent`, and `temporary`;
`serve.redirect_status` sets the default for documents without a code.

## Page metadata

Full pages include `generator`, `nomencode_version`, `nomencode_edition`,
`nomencode_language`, `description`, `og:site_name`, `og:title`,
`og:description`, `og:type`, and `nomencode_document`. Pages served over HTTP
also get `og:url` and `nomencode_url`.

## Security

- Dotfiles and `nomencode.config.json` are not served.
- Path traversal is rejected; decoded paths must stay under the served root.
- Static files can be denied or limited by extension.
- No directory execution, CGI, or upload handling exists.

Template and module paths resolve relative to the config directory, not the
requested URL.

## Stop

Press Ctrl+C. The accept loop checks for cancellation about twice per second.
