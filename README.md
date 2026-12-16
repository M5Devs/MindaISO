# MindaISO

A cross-platform, open-source (GPLv3) disc image Swiss Army knife — the
capabilities of UltraISO / PowerISO (and later WinImage) in one clean,
scriptable tool.

Phase 1 built the reusable C engine (`libmindaiso`), the fast CLI
(`mindaiso`) with human and `--json` output, and the unit-tested foundation.
Phase 2 added El Torito preservation and FAT12/FAT16 floppy support. Phase 3
adds the optional Qt Widgets desktop frontend (`MindaISO-GUI`), with Qt6
preferred and Qt 5.15 LTS supported for older systems.

## Layout

```
mindaiso/
├── CMakeLists.txt            # root build (Linux / Windows / macOS)
├── LICENSE                   # GPL-3.0
├── README.md
├── cmake/                    # warning + sanitizer helper modules
│   ├── CompilerWarnings.cmake
│   └── Sanitizers.cmake
├── core/                     # libmindaiso — the engine
│   ├── CMakeLists.txt
│   ├── include/
│   │   └── mindaiso.h        # public C11 API (the contract)
│   └── src/
│       ├── minda_internal.h  # private helpers
│       ├── minda_util.c
│       ├── mindaiso_status.c # version/status/format helpers
│       ├── mindaiso_detect.c # magic-byte auto-detection
│       ├── mindaiso_stub.c   # placeholders for later steps (clearly marked)
│       ├── gpl/              # GPL converters + libisofs ISO editor
│       │   ├── converters/   # daa/uif/nrg/mdf/cdi/bin+cue
│       │   └── iso/          # libisofs edit + El Torito preservation
│       ├── floppy/           # FAT12/FAT16 backend (vendored FatFs)
│       └── iso/              # libarchive list/extract
├── cli/
│   ├── CMakeLists.txt
│   └── main.cpp              # info/list/extract/convert, --json
├── gui/                      # MindaISO-GUI (Qt5/Qt6 Widgets, optional)
│   ├── CMakeLists.txt
│   ├── main.cpp
│   ├── MainWindow.{h,cpp}    # UltraISO-style dual-pane layout
│   ├── InfoPanel.{h,cpp}     # compact image info bar
│   ├── ImageTreeView.{h,cpp} # image tree, drag source/drop target
│   ├── LocalStorageView.{h,cpp} # QFileSystemModel browser
│   ├── MimeTypes.h
│   ├── Worker.{h,cpp}        # QThread worker + progress/cancel
│   ├── FloppyDialog.{h,cpp}
│   └── BootSectorDialog.{h,cpp}
├── tests/                    # Catch2 unit tests + C ABI smoke test
│   ├── CMakeLists.txt
│   ├── test_detect.cpp
│   ├── test_status.cpp
│   ├── test_floppy.cpp
│   ├── test_iso_fs.cpp
│   └── test_c_api.c
└── third_party/              # reference clones (not committed)
    ├── README.md
    └── ATTRIBUTION.md        # upstream URL + commit SHA per ported module
```

## Design rules

1. **Strict separation.** `core/` is a pure engine: no `exit()`, no printing to
   stdout/stderr, no global mutable state. Every fallible function returns a
   `minda_status_t` and takes an optional `minda_error_t*` and progress callback.
2. **CLI is a thin shell.** `mindaiso` only parses arguments and formats
   output; all image work is delegated to `libmindaiso`. `--json` gives
   machine-readable output.
3. **No reinventing wheels.** Formats are ported from battle-tested upstreams
   in `third_party/` (see `third_party/ATTRIBUTION.md`), cleaned of `main()`,
   globals and `exit()`.

## Build

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

Debug build with AddressSanitizer + UndefinedBehaviorSanitizer:

```bash
cmake -S . -B build-asan -G Ninja \
      -DCMAKE_BUILD_TYPE=Debug -DMINDAISO_ENABLE_SANITIZERS=ON
cmake --build build-asan
ctest --test-dir build-asan --output-on-failure
```

Optional Qt GUI (Qt6 preferred, Qt 5.15 fallback; auto-disabled with a warning
when neither Qt Widgets package is available):

```bash
cmake -S . -B build-gui -G Ninja \
      -DMINDAISO_BUILD_GUI=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build-gui
./build-gui/gui/MindaISO-GUI
```

To force Qt5 when both Qt6 and Qt5 are installed:

```bash
cmake -S . -B build-gui-qt5 -G Ninja \
      -DMINDAISO_BUILD_GUI=ON -DCMAKE_DISABLE_FIND_PACKAGE_Qt6=ON
cmake --build build-gui-qt5
```

## CLI usage

```bash
mindaiso info disc.iso
mindaiso --json info disc.daa
mindaiso list disc.iso
mindaiso extract disc.iso ./out
mindaiso convert disc.nrg out.iso
mindaiso create-floppy floppy.img --size 1440k --label DATA
mindaiso list floppy.img
mindaiso extract floppy.img ./out
mindaiso add floppy.img ./notes.txt /docs/notes.txt
mindaiso boot-sector floppy.img --output boot.bin
mindaiso --write boot.bin boot-sector floppy.img
```

## Status

Phase 3 in progress. The core supports El Torito-preserving ISO editing and
FAT12/FAT16 floppy images end to end (create/format, `info`, `list`, `extract`,
`add`, `remove`, raw 512-byte boot-sector read/inject). The optional
`MindaISO-GUI` Qt Widgets frontend provides an UltraISO-style dual-pane
explorer (image pane plus local `QFileSystemModel` browser), a compact image
info/bootable bar, bidirectional drag-and-drop (local → image add, image →
local extract), extract/convert, floppy creation, boot-sector tools, and
cancellable worker-thread operations. See
`third_party/ATTRIBUTION.md` for provenance.
