---
title: Development
summary: Source layout, building, tests, library use, and licensing.
sort: 100
---

## Source layout

```
src/
  main.c        command line entry point
  parser.c      blocks, inline syntax, diagnostics
  html.c        HTML allowlist and fragment sanitizing
  config.c      config discovery, template lookup
  template.c    template and module expansion
  render_html.c HTML renderer
  render_md.c   Markdown renderer
  ast.c         JSON syntax tree
  from_md.c     Markdown -> NomenCode
  from_html.c   HTML -> NomenCode
  server.c      HTTP server and page rendering
  state.c       running-server records for open, stop, and status
  open.c        opens a document in a browser and stops those servers
  version.h     tool, language, and edition strings
  json.c        JSON parser and writer
  util.c        memory, strings, paths, UTF-8
  platform.c    files, directories, processes, clock
  win/          Windows GUI launcher for .nomen files
```

Operating-system code lives in `platform.c`, with small marked path blocks in
`config.c` and `server.c`. The project is C11 and has no third-party
dependencies. The Windows installer source is in `installer/`; the icon source
is in `assets/brand/`.

## Build

```
build.bat                 # Windows, MSVC
make                      # Linux and macOS
```

or:

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

## Tests

```
python tests/run.py
```

The suite uses Python and, for the example site, `node` and `python`. Tests that
need a missing runtime are skipped. Set `NC_BIN` to test a specific binary.

GitHub Actions runs the same suite on Ubuntu, macOS, and Windows.

## Contributing

- Add or update a test when changing parsing, rendering, conversion,
  configuration discovery, or the server.
- Keep public files free of private paths, credentials, and internal notes.
- New source files need an `SPDX-License-Identifier` line.
- Keep CLI output in English.

## Library use

The command-line tool is a thin wrapper around the same API. A host program
links the files in `src/` and includes `config.h`, `parser.h`, and `render.h`:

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

All parser, configuration, and syntax-tree allocations live in the arena and are
released together. Rendered output is a separately allocated string.

## License

NomenCode is dual-licensed under GPL-2.0-only or GPL-3.0-only, at your option.
Later GPL versions do not apply. Full texts are in `LICENSES/GPL-2.0-only.txt`
and `LICENSES/GPL-3.0-only.txt`.
