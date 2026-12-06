---
title: Configuration
summary: Config discovery on Windows, Linux, and macOS, plus every supported field.
sort: 70
---

`nomencode.config.json` is optional. Configuration is selected in this order:

1. `--config <path>`
2. The nearest `nomencode.config.json` in the input file's directory or a parent
   directory
3. The user-global config
4. The system-global config
5. Built-in defaults

`nomencode config [path]` prints the candidates, the effective file, where it
came from, and a summary.

## User-global locations

| System | Path |
|---|---|
| Windows | `%USERPROFILE%\.nomen\nomencode\config.json` |
| Linux | `$XDG_CONFIG_HOME/nomen/nomencode/config.json`, or `$HOME/.config/nomen/nomencode/config.json` |
| macOS | `$HOME/Library/Application Support/nomen/nomencode/config.json`, falling back to `$HOME/.config/nomen/nomencode/config.json` |

## System-global locations

| System | Path |
|---|---|
| Windows | `%SystemDrive%\nomen\nomencode\config.json` |
| Linux | `/etc/nomen/nomencode/config.json` |
| macOS | `/Library/Application Support/nomen/nomencode/config.json`, falling back to `/etc/nomen/nomencode/config.json` |

A user-global config is shared by every page the user opens. A system-global
config is shared by every user on the machine.

Relative template and module paths resolve against the directory containing the
selected config file. This applies to global configs too: a config at
`~/.nomen/nomencode/config.json` with `"paths": ["templates"]` reads
`~/.nomen/nomencode/templates`.

## Defaults

| Setting | Default |
|---|---|
| `templates.paths` | `["templates"]` |
| `templates.extensions` | `[".nomen", ".html"]` |
| `templates.depth` | `16` |
| `site.title` | `NomenCode` |
| `serve.host` | `127.0.0.1` |
| `serve.port` | `32919` |
| `serve.index` | `["index.nomen", "index.html"]` |
| `serve.static` | `true` |
| `serve.static_extensions` | `[]` |
| `serve.list` | `true` |
| `serve.denied_status` | `404` |
| `serve.denied_body` | `"Not Found\n"` |
| `serve.redirect_status` | `302` |

## Complete example

```json
{
  "site": {
    "title": "Example"
  },
  "templates": {
    "paths": ["templates"],
    "extensions": [".nomen", ".html"],
    "prefixes": {"UI:": "ui"},
    "depth": 16
  },
  "modules": {},
  "symbols": {
    "-->": "→"
  },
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
`--deny-body`, and `--redirect-status` override the `serve` section.

## Fields

### site

| Key | Type | Meaning |
|---|---|---|
| `title` | string | Default page title |

### templates

| Key | Type | Meaning |
|---|---|---|
| `paths` | array | Template directories |
| `extensions` | array | Extensions to try, in order |
| `prefixes` | object | Name prefix to subdirectory mapping |
| `depth` | number | Maximum template recursion depth, 1–64 |

### modules_enabled

Boolean, default `false`. Modules configured under `modules` are parsed but do
not run until this is `true` or the command line includes `--allow-modules`.

### modules

An object keyed by module name. See [Modules](modules.md).

### symbols

An object mapping literal text to replacement text. The longest matching key
wins. Replacements are plain text.

### serve

| Key | Type | Meaning |
|---|---|---|
| `host` | string | Bind address |
| `port` | number | Port |
| `index` | array | Index files tried for directory requests |
| `static` | boolean or string | `true` / `"allow"`, or `false` / `"deny"` / `"nomen"` |
| `static_extensions` | array | Extensions served when `static` is on; empty means all |
| `list` | boolean | Show directory listings when there is no index |
| `denied_status` | number | Status for denied static requests, 400–599 |
| `denied_body` | string | Body for denied static requests |
| `redirect_status` | number | Default `@redirect` status, 301 or 302 |

## Invalid configurations

If a config file exists but cannot be read or parsed, the command exits with
code `2` and prints the file and the JSON error. `check` and `render` do not
silently fall back to defaults.
