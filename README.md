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
│       ├── converters/       # daa/uif/nrg/mdf/cdi/bin+cue  (step 4)
│       └── iso/              # libarchive + libisofs wrappers (step 5)
├── cli/
│   ├── CMakeLists.txt
│   └── main.cpp              # info/list/extract/convert, --json
├── gui/                      # placeholder (README only)
├── tests/                    # Catch2 unit tests + C ABI smoke test
│   ├── CMakeLists.txt
│   ├── test_detect.cpp
│   ├── test_status.cpp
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
```

## Status

Phase 1, step 3 complete: project skeleton, reference clones, and the public
API header. Converters, libarchive/libisofs integration and full CLI commands
are the next steps (see `core/src/mindaiso_stub.c` for the remaining seams).
