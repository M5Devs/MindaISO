<p align="center">
  <img src="assets/mindaiso-logo-256.png" width="128" height="128" alt="MindaISO turquoise optical-disc logo">
</p>

<h1 align="center">MindaISO</h1>

<p align="center">
  <a href="https://github.com/M5Devs/MindaISO/actions/workflows/ci.yml"><img src="https://github.com/M5Devs/MindaISO/actions/workflows/ci.yml/badge.svg" alt="CI"></a>
  <a href="https://github.com/M5Devs/MindaISO/actions/workflows/release.yml"><img src="https://github.com/M5Devs/MindaISO/actions/workflows/release.yml/badge.svg" alt="Release"></a>
</p>

MindaISO is a cross-platform, open-source disc-image Swiss Army knife: the
everyday ISO/BIN-CUE/DAA/UIF/NRG/MDF/CDI and FAT-floppy workflows of
UltraISO, PowerISO and WinImage in one small, scriptable tool.

It is built as a reusable C engine (`libmindaiso`), a fast CLI (`mindaiso`)
with human-readable and `--json` output, and an optional Qt Widgets desktop
frontend (`MindaISO-GUI`). Qt 6 is preferred; Qt 5.15 LTS is supported for
older distributions.

## What it does

- Inspect, list and extract ISO 9660 images (Rock Ridge/Joliet through
  libarchive).
- Convert BIN/CUE, DAA, UIF, NRG, MDF and CDI images to canonical ISO 9660.
- Add, replace and remove files in an ISO while preserving El Torito boot
  records and boot images.
- Create, inspect, list, extract, edit and boot-sector-edit FAT12/FAT16
  floppy images (360K, 720K, 1.2M, 1.44M, 2.88M).
- Use one command surface from Linux, macOS and Windows, with structured
  errors and an optional progress callback in the library.
- Automate it: every CLI command has a `--json` envelope for scripts and CI.

The GUI is deliberately small: an UltraISO-style dual-pane explorer with an
image tree and a local filesystem browser, drag-and-drop in both directions,
extract/convert, floppy creation, boot-sector tools and cancellable
worker-thread operations.

Why MindaISO instead of the classic proprietary tools?

- **Open and inspectable.** GPL-3.0-or-later, with an LGPL core that can be
  embedded in other applications.
- **One engine, two frontends.** The same tested `libmindaiso` powers the CLI
  and the GUI; automation and interactive work cannot drift apart.
- **Scriptable by default.** Every command has a JSON envelope, so build
  pipelines and CI can use the same operations as a person at the desktop.
- **Small and native.** A Qt Widgets application with no Electron runtime,
  no browser engine and no background service.

## At a glance

| Capability | MindaISO | UltraISO | PowerISO | WinImage |
|---|---|---|---|---|
| Open-source, GPL/LGPL | Yes | No | No | No |
| Linux / macOS / Windows | Yes | Windows | Windows | Windows |
| ISO 9660 read/list/extract | Yes | Yes | Yes | Partial |
| BIN/CUE, DAA, UIF, NRG, MDF, CDI → ISO | Yes | Yes | Yes | No |
| Add/remove files in ISO | Yes (extract → remaster) | Yes | Yes | No |
| El Torito boot preservation | Yes | Yes | Yes | Partial |
| FAT12/FAT16 floppy create/edit | Yes | Partial | Partial | Yes |
| Boot-sector read/inject | Yes | Yes | Yes | Yes |
| Scriptable CLI + JSON | Yes | Limited | Limited | No |
| Native dual-pane GUI | Yes (Qt) | Yes | Yes | Yes |

This table describes the project's target and current scope, not feature
parity with every proprietary edition. MindaISO does not yet implement UDF,
Blu-ray or audio-CD extraction; see [Limitations](#limitations).

## Lightweight by design

The GUI is a plain Qt Widgets application with no embedded browser, no
Electron runtime and no background service. In the CI smoke configuration it
uses roughly **35–38 MB RSS** while idling headless (Qt 5.15 and Qt 6.8
measurements). Real desktop memory depends on the platform theme, fonts and
the size of the image being browsed, but the application is intentionally
small enough to sit alongside a disc-authoring workflow.

## Layout

```text
mindaiso/
├── CMakeLists.txt                 # root build (Linux / Windows / macOS)
├── LICENSE                        # GPL-3.0
├── README.md
├── .github/workflows/
│   ├── ci.yml                     # Linux / Windows / macOS CI
│   └── release.yml                # tag-triggered release artifacts
├── cmake/                         # warning + sanitizer helper modules
├── assets/                        # turquoise logo: SVG, PNG sizes, ICO/ICNS
├── core/                          # libmindaiso — the engine
│   ├── include/mindaiso.h         # public C11 API (the contract)
│   └── src/
│       ├── minda_internal.h
│       ├── minda_util.c
│       ├── minda_io.c             # cross-platform temp/output I/O
│       ├── mindaiso_status.c
│       ├── mindaiso_detect.c      # magic-byte auto-detection
│       ├── mindaiso_api.c
│       ├── minda_registry.c
│       ├── iso/                   # libarchive list/extract
│       ├── floppy/                # FAT12/FAT16 (vendored FatFs)
│       └── gpl/                   # optional GPL module
│           ├── converters/        # daa/uif/nrg/mdf/cdi/bin+cue
│           └── iso/               # libisofs editor + El Torito
├── cli/                           # mindaiso-cli
├── docs/                          # real-world validation report + demo media
├── gui/                           # MindaISO-GUI (Qt 5/6 Widgets, optional)
│   ├── resources.qrc              # embedded window/taskbar/About icon
│   └── mindaiso.rc.in             # Windows executable icon resource template
├── tests/                         # Catch2 v3 + C ABI smoke test
└── third_party/                   # reference clones (not committed)
    ├── README.md
    └── ATTRIBUTION.md             # upstream URL + commit SHA per module
```

## Build

Requirements: CMake 3.20+, a C11/C++20 compiler, Ninja or another generator,
libarchive, zlib, and (for the full build) libisofs + libburn + liblzma.
Catch2 v3 is used for tests and is fetched automatically when it is not
installed.

### Linux

```bash
sudo apt install build-essential cmake ninja-build pkg-config \
    libarchive-dev libisofs-dev libburn-dev liblzma-dev zlib1g-dev \
    qt6-base-dev qtbase5-dev

cmake -S . -B build -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DMINDAISO_BUILD_GUI=ON \
    -DMINDA_ENABLE_GPL=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### macOS

```bash
brew install cmake ninja libarchive xz qt@6 libisofs libburn

cmake -S . -B build -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="$(brew --prefix qt@6)" \
    -DMINDAISO_BUILD_GUI=ON \
    -DMINDA_ENABLE_GPL=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The GUI is a macOS application bundle:

```bash
open build/gui/MindaISO-GUI.app
```

### Windows (MSYS2 UCRT64, MinGW-w64)

Open an **MSYS2 UCRT64** shell and install the toolchain and libraries:

```bash
pacman -S --needed \
  mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja \
  mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-pkgconf \
  mingw-w64-ucrt-x86_64-libarchive mingw-w64-ucrt-x86_64-zlib \
  mingw-w64-ucrt-x86_64-xz mingw-w64-ucrt-x86_64-qt6-base \
  mingw-w64-ucrt-x86_64-libisofs mingw-w64-ucrt-x86_64-libburn

cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$MINGW_PREFIX" \
  -DMINDAISO_BUILD_GUI=ON \
  -DMINDA_ENABLE_GPL=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The Windows CI uses the same UCRT64 environment and builds both the static
default and a shared `libmindaiso.dll` to verify `__declspec(dllexport)`
exports. MSVC is supported by the source (CMake handles `_CRT_SECURE_NO_WARNINGS`,
SRWLock threading and Windows path shims); CI exercises MinGW-w64 UCRT64.

### Options

| Option | Default | Meaning |
|---|---|---|
| `MINDAISO_BUILD_GUI` | `OFF` | Build the Qt Widgets GUI (Qt6 preferred, Qt5 fallback) |
| `MINDAISO_BUILD_TESTS` | `ON` | Build Catch2 tests and the C ABI smoke test |
| `MINDAISO_BUILD_SHARED` | `OFF` | Build `libmindaiso` as a shared library/DLL |
| `MINDA_ENABLE_GPL` | `ON` | Include the GPL converters and libisofs editor |
| `MINDAISO_ENABLE_SANITIZERS` | `OFF` | ASan + UBSan for Debug/test builds |
| `MINDAISO_WERROR` | `OFF` | Treat first-party warnings as errors |

Force Qt5 when both Qt6 and Qt5 are installed:

```bash
cmake -S . -B build-qt5 -G Ninja \
  -DMINDAISO_BUILD_GUI=ON -DCMAKE_DISABLE_FIND_PACKAGE_Qt6=ON
```

### Sanitizer build

```bash
cmake -S . -B build-asan -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DMINDAISO_BUILD_GUI=ON \
  -DMINDAISO_ENABLE_SANITIZERS=ON \
  -DMINDA_ENABLE_GPL=ON
cmake --build build-asan --parallel
ASAN_OPTIONS=detect_leaks=0 ctest --test-dir build-asan --output-on-failure
```

## CLI

The CLI is a thin frontend over `libmindaiso`; image work never happens in
the frontend. `--json` prints one JSON object with `"ok":true` or
`"ok":false` plus a status, context and message.

```bash
# Inspect and list
mindaiso info disc.iso
mindaiso --json info disc.daa
mindaiso list disc.iso

# Extract an ISO, BIN/CUE, DAA, UIF, NRG, MDF, CDI or floppy image
mindaiso extract disc.nrg ./out
mindaiso extract floppy.img ./floppy-out

# Convert to canonical ISO 9660
mindaiso convert disc.bin out.iso
mindaiso convert disc.cue out.iso
mindaiso convert disc.daa out.iso
mindaiso convert disc.uif out.iso
mindaiso convert disc.nrg out.iso
mindaiso convert disc.mdf out.iso
mindaiso convert disc.cdi out.iso

# ISO editing (extract → mutate → remaster, preserving El Torito)
mindaiso add disc.iso ./README.md /docs/README.md
mindaiso remove disc.iso /docs/README.md

# FAT floppy images
mindaiso create-floppy floppy.img --size 1440k --label DATA
mindaiso add floppy.img ./notes.txt /docs/notes.txt
mindaiso remove floppy.img /docs/notes.txt

# Boot sectors
mindaiso boot-sector floppy.img --output boot.bin
mindaiso --write boot.bin boot-sector floppy.img
```

Run `mindaiso help` for the complete command and option list.

## GUI

```bash
./build/gui/MindaISO-GUI [image]
```

- F9 opens the dual-pane view: image tree on one side, local filesystem on
  the other.
- Drag local files or folders onto the image tree to add them.
- Drag image entries to the local view to extract them.
- The toolbar/menu exposes open, create floppy, convert, extract all, add,
  remove, boot-sector tools and image information.
- Long operations run on a worker thread and can be cancelled.

The GUI is optional and is skipped with a warning when Qt Widgets is not
available; CLI-only builds are unaffected.

## CI/CD

`ci.yml` runs on pushes to `main`, pull requests and manual dispatch:

- **Linux** — three matrix jobs: GPL + Qt6 + ASan/UBSan (Debug), GPL + Qt5.15
  (Release), and LGPL-only + Qt6 (Release). Every job builds, runs CTest,
  exercises the CLI smoke test and starts the GUI headless.
- **Windows (MinGW-w64)** — MSYS2 UCRT64 with Qt6. GPL is enabled when
  libisofs + libburn are available; otherwise the job falls back to an
  LGPL-only build. It runs CTest, CLI/GUI smoke tests, and compiles a shared
  `libmindaiso.dll` to verify public symbol exports.
- **Windows (MSVC)** — a separate job builds the LGPL core and CLI with
  vcpkg-provided libarchive, runs CTest and the CLI smoke test, and verifies
  `__declspec(dllexport)` exports from an MSVC-built `mindaiso.dll`.
- **macOS** — two native jobs: **arm64** on `macos-latest` and **x86_64** on
  `macos-15-intel`. Both use Homebrew Qt6, the same GPL/LGPL fallback, and
  `CMAKE_OSX_ARCHITECTURES` so the produced binary matches the runner.

`release.yml` runs on `v*` tags and publishes:

- `MindaISO-<version>-linux-x86_64.tar.gz` — CLI, GUI, static
  `libmindaiso.a` and `mindaiso.h`.
- `MindaISO-<version>-windows-x86_64.zip` — GUI, CLI, Qt runtime/plugins,
  MinGW runtime and the linked image libraries, ready to unzip and run.
- `MindaISO-<version>-macos-arm64.tar.gz` — native Apple Silicon CLI, GUI
  application bundle, static library and header; Qt6 frameworks are deployed
  into the bundle with `macdeployqt`.
- `MindaISO-<version>-macos-x86_64.tar.gz` — the same package for Intel Macs.

The Linux release binary links the system Qt; install the matching Qt 6
runtime (or use the distribution packages) when running the Linux archive.
The Windows zip is self-contained for the Qt and MinGW runtime libraries.
The macOS archives bundle Qt6 frameworks; Homebrew-provided image libraries
are linked dynamically, so install them with Homebrew if the target machine
does not already have them.

## Architecture and licensing

MindaISO uses a dual-license layout, similar in spirit to FFmpeg:

- `core/` — `libmindaiso`, **LGPL-3.0-or-later**. The public C API, format
  detection, ISO listing/extraction, floppy engine and the shared I/O layer.
- `cli/` and `gui/` — **GPL-3.0-or-later**.
- `core/src/gpl/` — optional **GPL-3.0-or-later** module containing the
  refactored format converters and the libisofs editor.

Configure with `-DMINDA_ENABLE_GPL=OFF` to build an LGPL-only library without
DAA/UIF/NRG/MDF/CDI conversion or ISO editing. The full application is
distributed under GPL-3.0-or-later.

The engine has no `exit()`, no writes to stdout/stderr and no global mutable
state. Fallible entry points return `minda_status_t`, accept an optional
`minda_error_t*`, and support progress callbacks. The CLI owns all human and
JSON formatting.

Format converters are adapted from battle-tested upstream projects and are
documented with upstream URL and commit SHA in
[`third_party/ATTRIBUTION.md`](third_party/ATTRIBUTION.md). Reference clones
live in `third_party/` for study but are intentionally not committed.

## Real-world validation

The current build was exercised against real archive.org images: Tiny Core
Linux (ISO 9660/El Torito), FreeDOS 1.44M/1.2M/720K floppies, KolibriOS
(FAT12) and an Intel SSD BIN/CUE disc. Results, exact checksums, CLI output
and the El Torito before/after check are in
[`docs/real-world-testing.md`](docs/real-world-testing.md). A 62-second live
screen recording of the CLI and GUI is in
[`docs/media/mindaiso-real-world-demo.mp4`](docs/media/mindaiso-real-world-demo.mp4).

## Limitations

- ISO editing is an **extract → mutate → remaster** cycle, not in-place
  sector editing. Large images therefore need temporary disk space.
- ISO remastering preserves El Torito boot records and boot images, but not
  the isohybrid system area (the first 512 bytes of sector 0). Hybrid USB
  boot therefore needs an `isohybrid` pass after editing; CD/DVD El Torito
  boot is unaffected.
- UDF, Blu-ray, audio-CD extraction and some exotic subchannel formats are
  not implemented yet.
- El Torito boot records are preserved for the supported ISO editing path;
  arbitrary boot-catalog layouts may need further work.
- Linux/macOS release archives do not bundle Qt; install Qt 6 (or Qt 5.15)
  from your distribution or Homebrew.
- The GUI is a focused dual-pane tool, not a full disc-authoring suite.

## Contributing

Issues and pull requests are welcome. Please keep the engine free of
stdout/stderr output and global mutable state, add tests for new format
paths, and run the sanitizer build before submitting changes.

## License

MindaISO is free software: you can redistribute it and/or modify it under the
terms of the **GNU General Public License, version 3 or later**. The
`libmindaiso` core is additionally available under
**LGPL-3.0-or-later** when built with `MINDA_ENABLE_GPL=OFF`. See
[`LICENSE`](LICENSE) for the full GPL text.
