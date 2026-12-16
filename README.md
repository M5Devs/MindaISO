# MindaISO

A cross-platform, open-source (GPLv3) disc image Swiss Army knife — the
capabilities of UltraISO / PowerISO (and later WinImage) in one clean,
scriptable tool.

Phase 1 focuses on a reusable C engine (`libmindaiso`), a fast CLI
(`mindaiso-cli`) with human and `--json` output, and a unit-tested foundation.
A GUI frontend will follow.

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
├── gui/                      # placeholder (README only)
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
2. **CLI is a thin shell.** `mindaiso-cli` only parses arguments and formats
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

## CLI usage

```bash
mindaiso-cli info disc.iso
mindaiso-cli --json info disc.daa
mindaiso-cli list disc.iso
mindaiso-cli extract disc.iso ./out
mindaiso-cli convert disc.nrg out.iso
mindaiso-cli create-floppy floppy.img --size 1440k --label DATA
mindaiso-cli list floppy.img
mindaiso-cli extract floppy.img ./out
mindaiso-cli add floppy.img ./notes.txt /docs/notes.txt
mindaiso-cli boot-sector floppy.img --output boot.bin
mindaiso-cli --write boot.bin boot-sector floppy.img
```

## Status

Phase 2 in progress. ISO 9660 editing now preserves El Torito boot records
across `add`/`remove`, and FAT12/FAT16 floppy images are supported end to end:
create/format, `info`, `list`, `extract`, `add`, `remove`, and raw 512-byte
boot-sector read/inject. See `third_party/ATTRIBUTION.md` for provenance.
