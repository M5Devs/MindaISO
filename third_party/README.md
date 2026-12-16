# Third-party reference sources

These trees are **reference material only** and are not committed to the
MindaISO repository (see `.gitignore`). They are cloned on demand to study,
adapt and re-license-compatibly port battle-tested algorithms into
`core/src/converters/` and `core/src/iso/`.

Every ported module records the exact upstream URL and commit SHA it was
derived from in [`ATTRIBUTION.md`](ATTRIBUTION.md).

## How to (re)populate

```bash
cd third_party
git clone --depth 1 https://github.com/defiant-labs/imagination.git imagination
git clone --depth 1 https://github.com/rsenn/daa2iso.git          daa2iso
git clone --depth 1 https://github.com/baillow/uif2iso.git        uif2iso
git clone --depth 1 https://github.com/extramaster/bchunk.git     bchunk
git clone --depth 1 https://github.com/libarchive/libarchive.git  libarchive
git clone --depth 1 https://dev.lovelyhq.com/libburnia/libisofs.git libisofs
git clone --depth 1 https://github.com/abbrev/fatfs.git           fatfs
```

## What each tree gives us

| Tree          | Used for                                             | License            |
|---------------|------------------------------------------------------|--------------------|
| `imagination` | nrg2iso, mdf2iso, cdi2iso, b5i2iso, pdi2iso, bin2iso, iso2dir (reference algorithms for each container) | GPL-2.0+ |
| `daa2iso`     | PowerISO DAA decoding (LZMA + custom "lame" transforms) | GPL-2.0+        |
| `uif2iso`     | MagicISO UIF decoding (zlib/LZMA, blhr/bbis layout)     | GPL-2.0+        |
| `bchunk`      | BIN/CUE -> ISO track splitting (2352/2048/2336 modes)   | GPL-2.0+        |
| `libarchive`  | ISO9660 read + extraction (we link this, not port it)   | BSD-2-Clause    |
| `libisofs`    | ISO9660 mastering + in-place editing, El Torito boot    | GPL-2.0+ / LGPL |
| `fatfs`       | Phase 2 FAT12/16 floppy support (future)                | BSD-1-Clause    |

`libarchive` is consumed as a library dependency (BSD-2-Clause, GPLv3-compatible).
`libisofs` is consumed as a library dependency; its GPL-2.0-or-later terms are
compatible with MindaISO's GPL-3.0-or-later.
