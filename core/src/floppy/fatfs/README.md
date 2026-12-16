# FatFs R0.15 (vendored)

This directory contains a vendored copy of ChaN's FatFs generic FAT
filesystem module, used by `core/src/floppy/floppy.c` to read and write
FAT12/FAT16 floppy images directly through a small `diskio` shim.

- Upstream: <https://github.com/abbrev/fatfs> (mirror of ChaN's FatFs)
- Reference tree: `third_party/fatfs/source` (R0.15, `FFCONF_DEF 80386`)
- Copyright: (C) 2024 ChaN
- License: FatFs is distributed under a BSD-style permissive license; see the
  copyright header in `ff.c` and `ff.h`.

Local changes are limited to `ffconf.h` (512-byte sectors, `FF_USE_MKFS`,
`FF_USE_LABEL`, `FF_USE_LFN`, `FF_FS_NORTC`, no reentrancy) plus the include
site in `floppy.c`, which renames FatFs's `DIR` to `FF_DIR` so it does not
collide with POSIX `<dirent.h>`.
