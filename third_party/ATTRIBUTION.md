# Attribution and provenance

MindaISO adapts algorithms from mature open-source disc-image tools. This file
records the **exact upstream revision** each ported module is derived from, so
provenance is reproducible and licensing is auditable.

License compatibility: MindaISO is GPL-3.0-or-later. All adapted sources below
are GPL-2.0-or-later (compatible with, and redistributable under, GPLv3) or
permissive (BSD). Each ported file keeps a header noting its origin.

## Cloned reference trees (commit SHAs at time of study)

| Tree          | URL                                              | Commit SHA |
|---------------|--------------------------------------------------|------------|
| imagination   | https://github.com/defiant-labs/imagination      | `579ca1e00c74a45baf63517f1dd7e06572d587e2` |
| daa2iso       | https://github.com/rsenn/daa2iso                 | `872b59015fd414bbdd5f147b5f4fb33945f4d868` |
| uif2iso       | https://github.com/baillow/uif2iso               | `371cd6db94aeb3acb7e5e9c31c991c081fe7b802` |
| bchunk        | https://github.com/extramaster/bchunk            | `af07dc0632bbaefab668f80e060ff84aee4fcd78` |
| libarchive    | https://github.com/libarchive/libarchive         | `aeee79dcd1d305f3f2c3164fcdc0c4d8674ec0f0` |
| libisofs      | https://dev.lovelyhq.com/libburnia/libisofs      | `96acf3f8796bfc43ff418add6594783c9e024aa2` |
| fatfs         | https://github.com/abbrev/fatfs                  | `ab992fcf2926b8a1ee3f0a8f9cefb6584174100d` |

## Planned module -> upstream mapping

| MindaISO module                          | Derived from                              | Notes |
|------------------------------------------|-------------------------------------------|-------|
| `core/src/gpl/converters/daa.c`              | `daa2iso/src/{daa2iso.c,daa_crypt.h,LzmaDec.c,tinflate.c}` | Remove `main`, globals, `exit`; expose streaming decoder. |
| `core/src/gpl/converters/uif.c`              | `uif2iso/uif2iso.c` (+ `LzmaDec`, `Bra86`, zlib) | Remove `main`; return status codes. |
| `core/src/gpl/converters/nrg.c`              | `imagination/src/nrg2iso/nrg2iso.c`       | Add TAO/DAO + multi-track handling. |
| `core/src/gpl/converters/mdf.c`              | `imagination/src/mdf2iso/mdf2iso.c`       | Parse `.mds` descriptor. |
| `core/src/gpl/converters/cdi.c`              | `imagination/src/cdi2iso/cdi2iso.c`       | Raw/PQ/CD+G sector variants. |
| `core/src/gpl/converters/bincue.c`           | `bchunk/bchunk.c`                         | CUE parser + 2352/2336/2048 mode handling. |
| `core/src/iso/archive.c`                 | `libarchive` (linked)                     | list/extract ISO9660. |
| `core/src/gpl/iso/isofs_edit.c`          | `libisofs` (linked)                       | create/edit ISO via extract -> mutate -> re-master. |
| `core/src/gpl/iso/eltorito.c`            | `libisofs` El Torito API/structures       | Preserve boot catalog, load segment, sector count and boot image on edit. |
| `core/src/floppy/floppy.c`               | FatFs R0.15 (vendored) + custom diskio    | FAT12/FAT16 list/extract/add/remove, mkfs and boot-sector I/O. |
| `core/src/floppy/fatfs/ff.c`             | FatFs R0.15 (`third_party/fatfs`)         | Vendored verbatim; local `ffconf.h` only. |

When a module is ported, replace the placeholder row above with the concrete
file list and confirm the retained copyright notices.

## Vendored components (committed)

| Path | Component | Version / revision | License | Notes |
|------|-----------|--------------------|---------|-------|
| `core/src/floppy/fatfs/ff.c`, `ff.h`, `ffunicode.c`, `diskio.h` | ChaN FatFs | R0.15 (`FFCONF_DEF 80386`), upstream `ab992fcf2926b8a1ee3f0a8f9cefb6584174100d` | BSD-style permissive (see file headers) | Vendored verbatim except `ffconf.h`, configured for 512-byte sectors, LFN, mkfs, labels and no RTC. |
| `core/src/floppy/fatfs/README.md` | Vendoring notes | - | - | Records upstream URL, revision and local changes. |

`third_party/` reference clones themselves are not committed; only the
adaptations above and this attribution record are part of the source tree.
