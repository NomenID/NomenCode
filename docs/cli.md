---
title: Command line
summary: Command reference, options, stdin support, and exit codes.
sort: 30
---

Every command has its own help page:

```
nomencode help <command>
nomencode <command> --help
```

## Global options

| Option | Meaning |
|---|---|
| `--config <path>` | Use a specific `nomencode.config.json` |
| `--strict` | Treat warnings as errors |
| `--quiet` | Hide warnings and success messages |
| `--full` | Wrap rendered HTML in a complete page |
| `--allow-html` | Pass `::html` blocks through without filtering (trusted files only) |
| `-o`, `--out <path>` | Write output to a file (`-` means stdout) |
| `--host <host>` | Bind address for `serve` and `open` |
| `--port <port>` | Port for `serve` and `open` (default 32919) |
| `--no-browser` | Print the page URL without opening a browser (`open`) |
| `--another` | Keep a running server and use a free port |
| `--restart` | Stop the server on the port, then start this one |
| `--static <mode>` | `allow` or `deny` non-`.nomen` files |
| `--static-ext <list>` | Comma-separated extensions to allow |
| `--list <on\|off>` | Directory listings (default `on`) |
| `--deny-status <n>` | Status for denied files (default `404`) |
| `--deny-body <text>` | Body for denied files |
| `--redirect-status <n>` | Default `@redirect` status, `301` or `302` |
| `--gui` | Show the conflict dialog instead of printing options (`open`) |
| `--force` | Overwrite files for `init` |

Use `-` as the input file to read from standard input.

## check

```
nomencode check <file|dir>...
```

Parses files or every `.nomen` file under a directory. Directories are walked
recursively; hidden directories, `node_modules`, and `vendor` are skipped.
Template files are checked in template mode.

Reports syntax errors, unclosed blocks, unresolved templates, unconfigured
modules, and warnings. Exit code is `1` when errors were found.

## run

```
nomencode run <file>
```

Parses and renders once, executing templates and modules. Prints block and
inline counts, template and module counts, elapsed time, and diagnostics. The
rendered HTML is discarded.

## render

```
nomencode render <file> [--full] [-o <path>]
```

Writes HTML. Without `--full`, the output is a fragment. With `--full`, it is a
complete page with a title, the NomenCode meta tags, and a small default
stylesheet. `@redirect` becomes a meta refresh in full pages.

```
nomencode render index.nomen --full -o index.html
```

## ast

```
nomencode ast <file> [-o <path>]
```

Prints the syntax tree as JSON. Template and module nodes appear in the tree but
are not executed.

## md

```
nomencode md <file> [-o <path>]
```

Renders the document as Markdown. Templates are expanded and modules run.
Formatting maps to Markdown where possible; the rest becomes inline HTML.

## from-md

```
nomencode from-md <file> [-o <path>]
```

Converts Markdown to NomenCode. The result is written to stdout or the output
file. See [Conversions](conversions.md) for the mapping.

## from-html

```
nomencode from-html <file> [-o <path>]
```

Converts HTML to NomenCode. `script`, `style`, and `head` are dropped; unknown
elements are unwrapped.

## serve

```
nomencode serve <dir> [--host <host>] [--port <port>]
                [--another | --restart] [--static allow|deny]
                [--static-ext <.ext,...>] [--list on|off]
                [--deny-status <n>] [--deny-body <text>]
```

Serves a directory over HTTP. `.nomen` files are rendered; other files follow
the static policy. The defaults come from the `serve` section of the
configuration. See [Server](server.md).

When the port is taken by another NomenCode server, the command prints
`--another`, `--restart`, and `--port` and exits with code `3`.

## open

```
nomencode open <file> [--host <host>] [--port <port>] [--no-browser]
               [--another | --restart] [--gui]
```

Serves the file's directory and opens the page in the default browser. A
running server for the same directory is reused. A server for another directory
on the port produces the same exit code `3` and options as `serve`.

`--another` and `--restart` choose the conflict action without a prompt.
`--gui` shows a dialog with the three choices; the file association uses it.
`--no-browser` prints the page URL instead of opening a browser.

## stop

```
nomencode stop [pid] [--port <port>]
```

Stops every running server, or one server by pid or port.

## status

```
nomencode status
```

Lists running servers with their pid, URL, and served directory.

## config

```
nomencode config [path]
```

Prints the user-global and system-global candidates, the effective config file,
where it came from, template directories, and module and symbol counts. This is
the quickest way to diagnose configuration discovery.

## init

```
nomencode init [dir] [--force]
```

Writes a starter `nomencode.config.json` in the current or given directory.
Without `--force`, an existing file is left alone.

## version

```
nomencode version
```

Prints the version number.

## Exit codes

| Code | Meaning |
|---|---|
| `0` | Success |
| `1` | Parse, render, or validation errors |
| `2` | Usage error, configuration error, or I/O failure |
| `3` | A NomenCode server is already using the port; choose `--another` or `--restart` |
