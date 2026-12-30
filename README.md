<h1>NomenCode</h1>

<img src="assets/brand/nomencode.svg" width="72" height="72" alt="NomenCode icon" loading="lazy">

[![CI](https://github.com/NomenID/NomenCode/actions/workflows/ci.yml/badge.svg)](https://github.com/NomenID/NomenCode/actions/workflows/ci.yml)

A C11 implementation of the NomenCode content language, with a command-line toolchain and a small web server. NomenCode documents use the `.nomen` extension.

The core syntax is the native NomenCode syntax: `{tag}` for inline formatting and `::` for block elements. This implementation adds templates, external modules, document directives, converters, and a development server.

```
.nomen source
   |
   +-- parser ------ syntax tree ------ HTML
   |                              \---- Markdown
   +-- converters: Markdown -> NomenCode, HTML -> NomenCode
   +-- modules: external commands called over JSON stdin/stdout
   +-- server: renders .nomen, serves other files unchanged
```

## Documentation

The full reference is kept in <a href="docs/index.nomen" rel="noopener nofollow"><code>docs/</code></a> and published at [https://nomenid.org/w/nomencode](https://nomenid.org/w/nomencode).

- <a href="docs/install.nomen" rel="noopener nofollow">Installation</a>
- <a href="docs/cli.nomen" rel="noopener nofollow">Command line</a>
- <a href="docs/profiles.nomen" rel="noopener nofollow">Profiles</a>
- <a href="docs/language.nomen" rel="noopener nofollow">Language versions</a>
- <a href="docs/syntax.nomen" rel="noopener nofollow">Syntax</a>
- <a href="docs/html.nomen" rel="noopener nofollow">HTML</a>
- <a href="docs/templates.nomen" rel="noopener nofollow">Templates</a>
- <a href="docs/modules.nomen" rel="noopener nofollow">Modules</a>
- <a href="docs/configuration.nomen" rel="noopener nofollow">Configuration</a>
- <a href="docs/conversions.nomen" rel="noopener nofollow">Conversions</a>
- <a href="docs/server.nomen" rel="noopener nofollow">Server</a>
- <a href="docs/development.nomen" rel="noopener nofollow">Development</a>

## Platforms

Windows, Linux, and macOS are supported from the same source. CI builds and runs the test suite on all three.

## Build

Windows, from a normal command prompt:

```
build.bat
```

This writes `build\nomencode.exe` and the GUI launcher `build\nomencode-open.exe`. The script locates Visual Studio through `vswhere`.

Windows releases also provide a setup executable that installs the program, documentation, examples, and license texts, plus a single-file portable executable. The setup registers `.nomen` files with NomenCode through a small launcher, so double-clicking a document does not open a console window.

Release binaries are published on [https://dl.caellab.com/file/nomencode/](https://dl.caellab.com/file/nomencode/) and mirrored on [https://github.com/NomenID/NomenCode/releases](https://github.com/NomenID/NomenCode/releases).

All platforms, with CMake:

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

The binary is `build/nomencode` on Linux and macOS, and `build/Release/nomencode.exe` with a multi-config Visual Studio generator.

Linux and macOS can also use the Makefile:

```
make
```

The source is C11 and has no third-party dependencies.

## Commands

```
nomencode check <file|dir>...        Validate syntax and references
nomencode run <file>                 Parse and render once, report result
nomencode render <file> [--full]     Render NomenCode to HTML
nomencode ast <file>                 Print the syntax tree as JSON
nomencode md <file>                  Convert NomenCode to Markdown
nomencode from-md <file>             Convert Markdown to NomenCode
nomencode from-html <file>           Convert HTML to NomenCode
nomencode serve <dir>                Serve a directory over HTTP
nomencode daemon [dir]               Run the render daemon for other programs
nomencode open <file>                Serve and open a document in a browser
nomencode stop [pid]                 Stop one server, or all of them
nomencode status                     List running servers
nomencode config [path]              Show the effective configuration
nomencode init [dir]                 Write a starter nomencode.config.json
nomencode help [command]             Show help for a command
nomencode version                    Print the version
```

Options:

| Option | Meaning |
| --- | --- |
| `--config <path>` | Use a specific `nomencode.config.json` |
| `--strict` | Treat warnings as errors |
| `--quiet` | Hide warnings and success messages |
| `--full` | Wrap rendered HTML in a complete page |
| `-o`, `--out <path>` | Write output to a file (`-` means stdout) |
| `--host <host>` | Bind address for `serve` and `open` |
| `--port <port>` | Port for `serve`, `open`, and `daemon` (default 32919) |
| `--socket <path>` | Unix domain socket for `daemon` |
| `--workers <n>` | Requests handled at the same time by `serve` and `daemon` (default 4) |
| `--no-browser` | Print the page URL without opening a browser (`open`) |
| `--desktop` | Show the conflict dialog; used by the desktop launcher (`open`) |
| `--gui` | Same dialog switch for a command line (`open`) |
| `--another` | Keep a running server and use a free port |
| `--restart` | Stop the server on the port, then start this one |
| `--static <mode>` | `allow` or `deny` non-`.nomen` files |
| `--static-ext <list>` | Comma-separated extensions to allow, such as `.css,.png` |
| `--list <on\\|off>` | Directory listings (default `on`) |
| `--deny-status <n>` | Status for denied files (default `404`) |
| `--deny-body <text>` | Body for denied files |
| `--redirect-status <n>` | Default `@redirect` status, `301` or `302` (default `301`) |
| `--force` | Overwrite files for `init` |
| `--safe` | Ignore config files; disable templates and modules |
| `--allow-modules` | Run modules configured in the config file |
| `--allow-html` | Pass `::html` blocks through without filtering (trusted files only) |
| `--links <path>` | JSON map from link target to href (`render`) |

Use `-` as the input file to read from standard input.

`check` walks directories recursively, skips hidden directories and `node_modules` / `vendor`, and validates every `.nomen` file it finds. Template directories are parsed in template mode, so `{{{parameter}}}` is accepted there.

## Syntax

### Blocks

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

A code block runs until `::end`:

<pre><code>::code php
echo &quot;hello&quot;;
::end</code></pre>

Paragraphs are separated by blank lines. Lines inside a paragraph are joined with a space when rendered.

A table runs from `::table` to `::end`. The first row is the header; an optional second row of `---` cells sets alignment (`:---` left, `---:` right, `:---:` center). Cell text uses the normal inline syntax, and a literal `|` is written `\|`:

<pre><code>::table
| Key | Meaning |
| :--- | ---: |
| engine | Parser implementation |
| {code}html{/code} | Allow ::html blocks |
::end</code></pre>

Common HTML can be written directly. A block-level tag alone on a line starts an HTML block and ends at the next blank line; `pre` ends at `</pre>` and comments end at `-->`. Inline tags stay inside normal text. `::html` ... `::end` is the explicit form for blocks that contain blank lines.

Both forms pass through a tag and attribute allowlist. `script`, `style`, iframes, form controls, SVG, MathML, event attributes, and `javascript:` / `data:` URLs are removed. `--allow-html` passes `::html` contents through unchanged for trusted local files.

<pre><code>::html
&lt;div class=&quot;infobox&quot;&gt;
&lt;h3&gt;Infobox&lt;/h3&gt;
&lt;p&gt;Kept because the elements are on the allowlist.&lt;/p&gt;
&lt;/div&gt;
::end</code></pre>

### Inline

| Form | Result |
| --- | --- |
| `{b}text{/b}` | Bold |
| `{i}text{/i}` | Italic |
| `{u}text{/u}` | Underline |
| `{s}text{/s}` | Strikethrough |
| <code>{code}text{/code}</code> | Inline code, content is not parsed |
| `{sub}text{/sub}` / `{sup}text{/sup}` | Subscript / superscript |
| `{mark}text{/mark}` | Highlight |
| `{small}text{/small}` | Small text |
| `{link:/about\|About}` | Internal link |
| `{url:https://example.com\|Example}` | External link |
| `{img:/logo.png\|Logo}` | Image |
| `{br}` | Line break |

`{b}`, `{strong}`, `{i}`, `{em}`, `{s}`, and `{del}` are aliases.

Literal braces are written with a backslash: `\{b}`. `<offnomen>...</offnomen>` keeps its content as text. Unregistered tags and functions produce a warning and stay as literal text.

Internal link targets:

- `/path`, `#anchor`, and `?query` become links.
- `plugin:slug` points to `/special/plugins#plugin-slug`.
- Any other target becomes a red link (`a.nc-redlink`): the target stays as the `href` with `?nc-redlink=1` appended, so the link still works if the page appears later.

External links accept `http`, `https`, `mailto`, and relative targets. Other schemes are rejected.

### Directives

Directives occupy their own line:

```text
@title Page title
@description A short description
@redirect|target=/about.nomen
@redirect|target=/new.nomen|code=301
@redirect|target=/temporary.nomen|302
```

`@redirect` can appear on any line of its own; it changes how the page is delivered, not what the body contains. Served pages answer with `301` by default. `code=301`, `code=302`, `status=`, `permanent`, and `temporary` select the status; a positional `301` or `302` after the target also works. The `serve.redirect_status` setting changes the default for documents without an explicit code. `render --full` writes a meta refresh instead of a status code; without `--full` the fragment has no redirect markup.

## Templates

A template invocation uses double braces:

```text
{{Card|title=Hello|body=Some {b}content{/b}.}}
```

Arguments are positional or `key=value`, separated by `|`. A template body can read them with triple braces, including defaults:

```text
:: {{{title}}}
{{{body|No body supplied.}}}
```

Template files live in the directories listed in `templates.paths`, with the extensions in `templates.extensions` tried in order:

```json
{
  "templates": {
    "paths": ["templates"],
    "extensions": [".nomen", ".html"],
    "prefixes": {
      "UI:": "ui"
    }
  }
}
```

- Relative paths resolve against the directory containing the config file. Absolute paths are accepted.
- `{{Card}}` looks for `templates/Card.nomen`, then `templates/Card.html`.
- `{{UI:Button}}` resolves the `UI:` prefix to the `ui` subdirectory, so it looks for `templates/ui/Button.nomen`.
- `.nomen` templates are parsed as NomenCode. `.html` templates are inserted as raw HTML, and their parameters are HTML-escaped.
- Template recursion is limited by `templates.depth` (default 16, range 1–32). A render also limits template input and expansion output to 1 MiB, allows at most 512 template expansions, and stops after 4 MiB of total expansion output.

## Modules

A module runs an external command. The command receives one JSON object on standard input and writes its result on standard output. The working directory is the directory containing `nomencode.config.json`, so relative script paths work as written.

Modules are off by default. Add `"modules_enabled": true` to the config, or pass `--allow-modules` on the command line. `--safe` ignores config files and never starts modules or expands file templates.

```json
{
  "modules_enabled": true,
  "modules": {
    "upper": {
      "command": ["python", "modules/upper.py"],
      "language": "python",
      "output": "text"
    },
    "emoji": {
      "command": ["node", "modules/emoji.js"],
      "language": "js",
      "output": "html",
      "trigger": {
        "type": "pattern",
        "pattern": ":*:",
        "allow": "a-z0-9_+-"
      }
    },
    "notice": {
      "command": ["node", "modules/notice.js"],
      "output": "html",
      "trigger": {
        "type": "line",
        "prefix": "!! "
      }
    }
  }
}
```

### Triggers

| `trigger.type` | Invocation |
| --- | --- |
| `function` (default) | `{{#upper\|hello}}` or `{{#upper:hello}}` |
| `pattern` | Inline text matching a pattern with one `*`, e.g. `:smile:` |
| `line` | A line starting with `trigger.prefix`, e.g. `!! text` |

For function triggers, the first argument may follow the module name with `:`, and the remaining arguments are separated by `|`. `{{#upper:hello|again}}` passes two arguments.

Pattern triggers only match characters allowed by `allow`. If `allow` is omitted, the `*` part may contain any non-whitespace bytes up to 64 characters.

### Protocol

Input:

```json
{
  "module": "emoji",
  "trigger": "pattern",
  "match": "smile",
  "text": ":smile:",
  "args": ["hello", "again"],
  "named": {"mode": "short"},
  "page": {
    "title": "Page title",
    "path": "/path/to/page.nomen"
  }
}
```

Output can be plain text or a JSON object:

```json
{"html": "<span class=\"emoji\">😄</span>"}
```

Accepted JSON keys are `html`, `text`, `nomen`, and `markdown`. If the output is not JSON, the module's `output` setting decides how to read it:

| `output` | Meaning |
| --- | --- |
| `text` (default) | Escaped text |
| `html` | Raw HTML |
| `nomen` | Parsed as NomenCode |
| `markdown` | Converted to NomenCode, then parsed |

`command` may be a string. In that case it runs through `cmd.exe /c` on Windows and `/bin/sh -c` elsewhere. Prefer the array form; it avoids shell quoting.

`timeout_ms` defaults to 5000 and is clamped to 100–600000.

A module that exits with a non-zero status, or exceeds its timeout, becomes an error diagnostic.

### Declarative replacements

`symbols` maps literal text to replacement text. It runs during inline parsing, before modules and before `{tag}` handling. The longest matching key wins, and replacements are plain text:

```json
{
  "symbols": {
    "-->": "→",
    "<->": "↔"
  }
}
```

Use a module when the replacement needs arguments, page context, or code.

## Configuration

`nomencode.config.json` is optional. Configuration is selected in this order:

1. `--config <path>`
1. The nearest `nomencode.config.json` in the input file's directory or a parent directory
1. The user-global config
1. The system-global config

`nomencode config [path]` prints the effective path, where it came from, the template directories, and the module and symbol counts.

User-global locations:

| System | Path |
| --- | --- |
| Windows | `%USERPROFILE%\.nomen\nomencode\config.json` |
| Linux | `$XDG_CONFIG_HOME/nomen/nomencode/config.json`, or `$HOME/.config/nomen/nomencode/config.json` |
| macOS | `$HOME/Library/Application Support/nomen/nomencode/config.json`, falling back to `$HOME/.config/nomen/nomencode/config.json` |

System-global locations:

| System | Path |
| --- | --- |
| Windows | `%SystemDrive%\nomen\nomencode\config.json` |
| Linux | `/etc/nomen/nomencode/config.json` |
| macOS | `/Library/Application Support/nomen/nomencode/config.json`, falling back to `/etc/nomen/nomencode/config.json` |

Relative template and module paths resolve against the directory containing the selected config file. Without any config file, the defaults are:

| Setting | Default |
| --- | --- |
| `templates.paths` | `["templates"]` |
| `templates.extensions` | `[".nomen", ".html"]` |
| `templates.depth` | `16` |
| `site.title` | `NomenCode` |
| `serve.host` | `127.0.0.1` |
| `serve.port` | `32919` |
| `serve.index` | `["index.nomen", "index.html"]` |
| `serve.static` | `true` |
| `serve.static_extensions` | `[]` (all files) |
| `serve.list` | `true` |
| `serve.denied_status` | `404` |
| `serve.denied_body` | `"Not Found\n"` |
| `serve.redirect_status` | `301` |

A complete configuration:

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
    "redirect_status": 301
  }
}
```

Command-line `--host`, `--port`, `--static`, `--static-ext`, `--list`, `--deny-status`, `--deny-body`, and `--redirect-status` override the `serve` section.

## Server

`nomencode serve examples/site` starts a development server:

- A request for a `.nomen` file parses and renders it as a page.
- Other files are sent unchanged when the static policy allows them.
- A directory request uses the configured index files, or shows a directory listing when no index exists and listings are enabled.
- Extension-less paths try `name.nomen`, `name/index.nomen`, `name.html`, and `name/index.html`, skipping candidates the static policy denies.
- Dotfiles and `nomencode.config.json` are not served. Path traversal is rejected.
- A page with parse errors returns `500` and an HTML page listing diagnostics.
- A page with `@redirect` returns `301` or `302` with a `Location` header.

`serve` handles `--workers` requests at the same time (default 4, maximum 64). A slow or stalled client no longer holds up the others.

### Render daemon

`nomencode daemon [dir] --socket <path>` keeps the parser warm for programs that render many documents, such as Nomen pages. It answers small binary frames over a Unix domain socket (or a loopback port on Windows with `--port`), so one render costs a socket round trip instead of a process launch.

```text
request:  u32 magic "NC01", u32 header length, header JSON,
          u32 body length, body
response: u32 magic "NC01", u32 status, u32 body length, body
```

The header is `{"op":"render","links":{"target":"href"}}`, `{"op":"version"}`, or `{"op":"ping"}`; status `0` is success, `1` means the document had errors, and `2` is a bad request. Add `--safe` when the host expects the same behavior as `render --safe`.

### Static files

`serve.static` controls everything except `.nomen` documents:

| Value | Behavior |
| --- | --- |
| `true` / `"allow"` | Serve any file in the directory |
| `false` / `"deny"` / `"nomen"` | Serve only `.nomen` documents |

When `serve.static_extensions` is not empty, only those extensions (and `.nomen` documents) are served.

The command line accepts `--static allow|deny`, `--static-ext .css,.png`, and `--list on|off`. A denied request uses `serve.denied_status` (default `404`) and `serve.denied_body`; set them to `403` and a message when a visible refusal is better than hiding the file.

Directories without an index follow the same rules: listings are shown only when `serve.list` is true and static files are enabled, otherwise the request is denied. This keeps a static-only build from exposing a file listing.

### Running servers

`nomencode open <file>` serves the file's directory and opens the page in the default browser. The default port is 32919.

If a server for the same directory or a parent directory is already running, `open` reuses it and opens the page on its port. If a directory outside the served tree is on the port, `open` exits with code `3` and prints the options:

```
nomencode open "D:\docs\page.nomen" --another
nomencode open "D:\docs\page.nomen" --restart
nomencode stop 1234
```

`--another` keeps the running server and starts the new one on a free port. `--restart` stops the running server and reuses its port. When the file association launches `open` (`--desktop`), the same three choices appear in a dialog; `--gui` does the same from a command line, and without either flag the command never prompts.

`serve` records its server too, so `nomencode status` lists every running server with its pid, URL, and directory, and `nomencode stop` accepts an optional pid or `--port`. State files live next to the user-global config (`server-<pid>.json` under the same directory, or `NOMENCODE_STATE_DIR`).

### Page metadata

Full pages include `generator`, `nomencode_version`, `nomencode_edition`, `nomencode_language`, `description`, `og:site_name`, `og:title`, `og:description`, `og:type`, and `nomencode_document`. Pages served over HTTP also get `og:url` and `nomencode_url` for the requested address.

The server is meant for local preview and small sites, not as a production web server.

The Windows installer registers NomenCode for `.nomen` files, so double-clicking a file opens it without a console window. The Linux archives include a desktop entry and MIME type for the same behavior; see <a href="docs/install.nomen" rel="noopener nofollow">Installation</a>.

## Conversions

`md` renders the parsed document as Markdown. Templates are expanded, modules run, and formatting maps to `**`, `*`, `~~`, backtick code spans, links, images, lists, quotes, and fenced code. Constructs without a Markdown equivalent use inline HTML (`<u>`, `<mark>`, `<sub>`, `<sup>`, `<small>`).

`from-md` and `from-html` are best-effort:

- Markdown headings map to NomenCode headings. Because NomenCode has no level-1 heading, `#` and `##` both become `::`.
- Markdown tables map to `::table` blocks; task lists still remain paragraph text.
- HTML `table` maps to a `::table` block.
- Unknown HTML elements are unwrapped. `script`, `style`, and `head` are dropped.
- HTML entities are decoded.
- Neither converter can represent every document exactly.

## Project layout

```
src/
  main.c        command line entry point
  parser.c      blocks, inline syntax, diagnostics
  config.c      nomencode.config.json and template lookup
  template.c    template and module expansion
  render_html.c HTML renderer
  render_md.c   Markdown renderer
  ast.c         JSON syntax tree
  from_md.c     Markdown -> NomenCode
  from_html.c   HTML -> NomenCode
  server.c      static file server and page rendering
  state.c       running-server records for open, stop, and status
  open.c        opens a document in a browser and stops those servers
  version.h     tool, language, and edition strings
  json.c        JSON parser and writer
  util.c        memory, strings, paths, UTF-8
  platform.c    files, directories, processes, clock
  win/          Windows GUI launcher for .nomen files
examples/site/  runnable example with templates and modules
assets/brand/   icon source (SVG, PNG, ICO)
installer/      Inno Setup script for the Windows installer
docs/           documentation sources (also published online)
tests/run.py    integration tests
CMakeLists.txt  CMake build for all platforms
LICENSES/       GPLv2 and GPLv3 texts
AGENTS.md       build and contribution notes for coding agents
```

## Library use

The command-line tool is a thin wrapper around the same API. A minimal host program links the files in `src/` and uses `config.h`, `parser.h`, and `render.h`:

```c
NcArena arena;
nc_arena_init(&arena);

NcConfig *cfg = nc_config_defaults(&arena, ".");
NcParser *p = nc_parser_new(&arena, cfg, "page.nomen");
NcDoc *doc = nc_parse(p, source, strlen(source));
char *html = nc_render_html(p, doc, 1);

fputs(html, stdout);
free(html);
nc_arena_free(&arena);
```

All parser, configuration, and syntax-tree allocations live in the arena and are released together. Rendered output is a separately allocated string.

## Tests

```
python tests/run.py
```

The suite covers the example site, HTML/Markdown conversion, syntax errors, strict mode, template recursion, configuration discovery, static policy, server conflicts, and the HTTP server. Set `NC_BIN` to test a different binary. GitHub Actions runs the same suite on Ubuntu, macOS, and Windows.

## License

NomenCode is dual-licensed under the GNU General Public License, version 2 only, or version 3 only. You may choose either license:

```
SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only
```

Later versions of the GPL do not apply. The full texts are in `LICENSES/GPL-2.0-only.txt` and `LICENSES/GPL-3.0-only.txt`.
