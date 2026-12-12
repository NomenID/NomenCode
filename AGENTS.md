# Agent notes

Instructions for coding agents and contributors working on NomenCode.

## Build and test

Windows, from a normal command prompt:

```
build.bat
```

This writes `build\nomencode.exe` and the GUI launcher
`build\nomencode-open.exe`. The script finds Visual Studio through `vswhere`, so
it does not depend on a specific installation directory.

Linux and macOS:

```
make
```

or, for all platforms:

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Run the integration suite from the repository root:

```
python tests/run.py
```

Set `NC_BIN` to test a binary outside the default locations. The suite needs
Python; the example site also uses `node` and `python` for its modules, and those
tests are skipped when a runtime is missing.

All changes must keep the three-OS CI matrix green: Ubuntu, macOS, and Windows.

## Platform rules

- The project is C11 with no third-party dependencies.
- Keep operating-system code in `src/platform.c`, plus the clearly marked path
  blocks in `src/config.c` and `src/server.c`.
- Do not break UTF-8 paths. Windows file and environment access goes through
  the wide-character helpers in `src/platform.c`.
- The HTTP server is IPv4. `serve` and `daemon` share the worker runner in
  `src/platform.c` (pthreads on POSIX, `_beginthreadex` on Windows). Do not add
  a third-party threading library.
- New source files need an `SPDX-License-Identifier` line:
  `GPL-2.0-only OR GPL-3.0-only`.

## Configuration behavior
Configuration is discovered in this order:

1. `--config <path>`
2. `nomencode.config.json` in the input file's directory or a parent directory
3. User-global configuration:
   - Windows: `%USERPROFILE%\.nomen\nomencode\config.json`
   - Linux: `$XDG_CONFIG_HOME/nomen/nomencode/config.json`, or
     `$HOME/.config/nomen/nomencode/config.json`
   - macOS: `$HOME/Library/Application Support/nomen/nomencode/config.json`,
     with `$HOME/.config/nomen/nomencode/config.json` as fallback
4. System-global configuration:
   - Windows: `%SystemDrive%\nomen\nomencode\config.json`
   - Linux: `/etc/nomen/nomencode/config.json`
   - macOS: `/Library/Application Support/nomen/nomencode/config.json`, with
     `/etc/nomen/nomencode/config.json` as fallback

Relative template and module paths resolve against the directory containing the
selected config file. `nomencode config` prints the effective path and source.

## Safe mode and modules

An unresolved `{link:...}` target renders as
`<a href="<target>?nc-redlink=1" class="nc-redlink">` (MediaWiki-style: the
target stays as the href, marked for tools); targets that look protocol-relative
(`//`, `\\`) get only the marker. `serve` additionally resolves `{link:...}`
targets against the served tree relative to the page directory, so links to
existing files render normally.

Modules are configured under `modules` but do not run unless the config sets
`"modules_enabled": true` or the command line includes `--allow-modules`.
`--safe` ignores config discovery and disables file templates and modules; other
programs use it when parsing untrusted input. `--links <path>` loads a JSON
object that maps link targets to hrefs; a null value renders a red link.

## Code conventions

- All parser and syntax-tree allocations use `NcArena`; render output is a
  separately allocated string.
- Do not add compatibility shims for unused behavior. Remove dead code.
- Comments are short and only explain constraints the code cannot show. This is
  a public repository: no internal notes, credentials, hostnames, or absolute
  developer paths.
- Keep CLI output in English and keep `.nomen` syntax compatible with the user
  documentation in `README.nomen` and `docs/*.nomen`.

## Documentation

- User documentation lives in `docs/*.nomen`; `docs/_order.json` sets the order
  used when the docs are imported into the website.
- `README.nomen` is the source for the README. `README.md` is generated with
  `nomencode md README.nomen`; the test suite checks that the two match.
- `scripts/pages-import.py` turns `docs/*.nomen` into the Markdown wrappers that
  the Nomen Pages importer accepts.

## Tests

Add or update a case in `tests/run.py` when changing parsing, rendering,
conversion, configuration discovery, or the server. At minimum run:

```
build/nomencode check examples/site
python tests/run.py
```

Do not commit `build/`, compiled binaries, private notes, or temporary scripts.

## Serve workers and the render daemon

`serve` runs `--workers` threads (default 4, maximum 64) that all accept from
the same listener. The listener is non-blocking, so a worker that loses an
accept race returns to `select` instead of blocking; accepted sockets are
switched back to blocking with a 10s receive timeout.

`nomencode daemon` uses the same runner and answers NC01 frames:

```
request:  u32 magic, u32 header length, header JSON, u32 body length, body
response: u32 magic, u32 status, u32 body length, body
```

Ops are `render` (the header may carry a `links` object), `version`, and
`ping`. Status 0 is ok, 1 means the document had errors, 2 is a bad request.
All integers are big-endian. Limits: 1 MiB header, 16 MiB body, 64 MiB
response. `--socket` is POSIX only; Windows uses `--port` on loopback.

Thread safety: parser, config, and render code keep no mutable file-scope
state. Each request opens its own `NcArena` and copies the config by value
before attaching its own links, so the shared config stays read-only.
