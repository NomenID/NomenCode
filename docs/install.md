---
title: Installation
summary: Use a release binary or build NomenCode on Windows, Linux, and macOS.
sort: 20
---

## Release binaries

Each release contains these files:

| System | Asset |
|---|---|
| Windows x86_64 (installer) | `nomencode-<version>-windows-x86_64-setup.exe` |
| Windows x86_64 (portable) | `nomencode-<version>-windows-x86_64.exe` |
| Linux x86_64 | `nomencode-<version>-linux-x86_64.tar.gz` |
| macOS universal | `nomencode-<version>-macos-universal.tar.gz` |

Download from <https://dl.caellab.com/file/nomencode/>; the same files are mirrored on
<https://github.com/NomenID/NomenCode/releases>.

Version 3.1 adds a static file policy, redirect status codes, and controls for
running servers; see [Server](server.md). Safe HTML from 3.0 is described in
[HTML](html.md).

For version 3.1 the direct links are:

| System | Download |
|---|---|
| Windows installer | <https://dl.caellab.com/file/nomencode/nomencode-3.1-windows-x86_64-setup.exe> |
| Windows portable | <https://dl.caellab.com/file/nomencode/nomencode-3.1-windows-x86_64.exe> |
| Linux x86_64 | <https://dl.caellab.com/file/nomencode/nomencode-3.1-linux-x86_64.tar.gz> |
| macOS universal | <https://dl.caellab.com/file/nomencode/nomencode-3.1-macos-universal.tar.gz> |

The Windows installer places the program, README, license texts, examples, and
documentation under the user's profile and adds the install directory to the
user `PATH`. It does not require administrator rights. It also registers `.nomen`
files with NomenCode through `nomencode-open.exe`, a small launcher that starts
the server without a console window. The portable executable is a single file
with no installer, no file association, and no bundled documentation.

The Linux and macOS archives contain the binary, README, license texts, examples,
and documentation sources. The Linux archive also contains a desktop entry and a
MIME type for `.nomen` files.

## Windows

Run the setup executable and follow the wizard. Open a new terminal after
installation so the updated `PATH` is visible.

Double-clicking a `.nomen` file starts the server, opens the page in the default
browser, and keeps the console hidden. The server uses port 32919. If a server
for the same directory is already running, its address is reused; if another
directory is served on the port, a dialog offers another port, replacing the
running server, or canceling. `nomencode status` lists the servers and
`nomencode stop` stops them.

To use the portable build, run `nomencode.exe` from the directory where it was
saved, or add that directory to `PATH` yourself.

To build from source:

```
build.bat
```

This writes `build\nomencode.exe`. The script finds Visual Studio through
`vswhere`, so a normal command prompt is enough. The C++ build tools workload
must be installed.

CMake also works:

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

## Linux and macOS

Extract the archive and make the binary executable:

```
tar -xzf nomencode-<version>-linux-x86_64.tar.gz
chmod +x nomencode-<version>/nomencode
```

To build from source with GCC or Clang:

```
make
```

Or with CMake:

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

The macOS release is a universal binary for Intel and Apple Silicon. The archive
does not register a document handler; run `nomencode open page.nomen` to serve
and open a document.

To open `.nomen` files from the Linux file manager, install the desktop entry and
MIME type from the archive for the current user:

```
mkdir -p ~/.local/share/applications ~/.local/share/mime/packages
cp nomencode.desktop ~/.local/share/applications/
cp nomencode-mime.xml ~/.local/share/mime/packages/nomencode.xml
update-mime-database ~/.local/share/mime
update-desktop-database ~/.local/share/applications
```

The desktop entry runs `nomencode open %f`; keep the binary on `PATH` or edit the
`Exec` line to its full path.

## Check the build

```
nomencode version
nomencode check examples/site
nomencode serve examples/site
```

The example site uses `node` and `python` for its modules. The parser and the
other commands work without them.

## Next

Configuration is optional. Without a config file, templates are read from a
`templates` directory next to the page. See [Configuration](configuration.md)
for project, user, and system config locations.
