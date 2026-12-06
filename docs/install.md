---
title: Installation
summary: Use a release binary or build NomenCode on Windows, Linux, and macOS.
sort: 20
---

## Release binaries

Each release contains prebuilt archives:

| System | Asset |
|---|---|
| Windows x86_64 | `nomencode-<version>-windows-x86_64.zip` |
| Linux x86_64 | `nomencode-<version>-linux-x86_64.tar.gz` |
| macOS universal | `nomencode-<version>-macos-universal.tar.gz` |

Download from <https://github.com/NomenID/NomenCode/releases>.

The archives contain the binary, README, license texts, examples, and these
documentation sources.

## Windows

Unzip the archive and run `nomencode.exe` from the extracted directory. To put
it on `PATH`, move the executable to a directory that is already on `PATH`, or
add the extracted directory.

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

The macOS release is a universal binary for Intel and Apple Silicon.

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
