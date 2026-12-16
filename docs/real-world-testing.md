# MindaISO real-world image validation

Date: 2026-12-16
Build: `mindaiso 0.1.0 (ABI 1, GPL module on)`
Host: Linux x86_64, Xvfb 1280x720 for the GUI run

This is a hands-on validation pass using real images downloaded from
archive.org. The images were used locally for interoperability testing and
are **not committed to the repository**. `.gitignore` excludes ISO, BIN, CUE
and floppy image files.

## Demo video

[`media/mindaiso-real-world-demo.mp4`](media/mindaiso-real-world-demo.mp4) —
62 seconds, 1280x720, H.264, 30 fps. Recorded live from the Xvfb display with
`ffmpeg`; no cuts, overlays or post-production. The first half is the CLI
(`info`, JSON, `list`, BIN/CUE → ISO); the second half is the GUI opening a
real Tiny Core ISO, expanding `/boot/isolinux`, toggling dual/single pane,
opening Boot Sector Tools, extracting a file by drag-and-drop, and adding
files with the progress dialog visible.

## Source images

All five downloaded files matched the MD5 values published in their
archive.org item metadata.

| Image | archive.org item | File | Size | MD5 | Notes |
|---|---|---|---:|---|---|
| Tiny Core Pure 64 16.2 | [`tiny-core-pure-64-16.2`](https://archive.org/details/tiny-core-pure-64-16.2) | `TinyCorePure64-16.2.iso` | 41,943,040 | `439711f6339944989b690819ea299373` | ISO 9660, El Torito, isohybrid |
| FreeDOS July 2025 Test | [`freedos-test2507`](https://archive.org/details/freedos-test2507) | `FDT2507-FloppyEdition.zip` | 23,757,679 | `971b08d41750091d47f7109c2ac52f88` | Contains 1.44M, 1.2M and 720K boot floppies |
| KolibriOS 0.7.7.0 | [`kolibrios-0.7.7.0-9171-gf143ca192-en_US`](https://archive.org/details/kolibrios-0.7.7.0-9171-gf143ca192-en_US) | `kolibrios-0.7.7.0-9171-gf143ca192-en_US.img` | 1,474,560 | `f041e6e85b6146a75f19c72f2c5056f2` | FAT12 boot floppy |
| Intel SSD guide | [`IntelSolidStateDriveInstallationGuide2012`](https://archive.org/details/IntelSolidStateDriveInstallationGuide2012) | `Intel(R)SSD Info.bin` | 26,022,528 | `9b011de87a5ca8b4ed3085a4bf67dddb` | Raw MODE1/2352 track |
| Intel SSD guide | same item | `Intel(R)SSD Info.cue` | 82 | `69845fb540f31af79e4e6734763e2e3a` | One data track |

FreeDOS floppy images extracted from the ZIP and used in tests:

| File | Size | MD5 |
|---|---:|---|
| `freedos/144m/x86BOOT.img` | 1,474,560 | `0cae7459f6bdf6ac8ecdfc4145ac033b` |
| `freedos/120m/x86BOOT.img` | 1,228,800 | `cbe384f328e1d76b3435b4a186cb5142` |
| `freedos/720k/x86BOOT.img` | 737,280 | `a6cc7d87e7a5528ae55ac1e523fec078` |

Licensing note: archive.org metadata has no `licenseurl` for these items.
Tiny Core, FreeDOS and KolibriOS are open-source projects; the Intel CD-ROM is
vendor documentation. Treat all of these as test-only inputs and check the
rights before redistributing any image.

## CLI results

### ISO 9660: Tiny Core

```text
$ mindaiso info TinyCore-original.iso
format      : iso
size        : 40.00 MiB (41943040 bytes)
sector size : 2048
sectors     : 20133
tracks      : 1
bootable    : yes
label       : TinyCorePure64

$ mindaiso list TinyCore-original.iso | wc -l
117
```

Extraction produced 109 files in 9 directories. The list contains 117 entries
because directories are included.

### FAT floppies: FreeDOS and KolibriOS

| Image | Format | Size | Label | Entries | Bootable |
|---|---|---:|---|---:|---|
| FreeDOS 1.44M | floppy | 1,474,560 | T2507-BOOT | 84 | yes |
| FreeDOS 1.2M | floppy | 1,228,800 | T2507-BOOT | 84 | yes |
| FreeDOS 720K | floppy | 737,280 | T2507-BOOT | 84 | yes |
| KolibriOS | floppy | 1,474,560 | KOLIBRI | 297 | yes |

### BIN/CUE conversion

```text
$ mindaiso detect 'Intel(R)SSD Info.cue'
bincue

$ mindaiso convert 'Intel(R)SSD Info.cue' verify/ssd.iso
converted Intel(R)SSD Info.cue -> verify/ssd.iso

$ mindaiso info verify/ssd.iso
format      : iso
size        : 21.61 MiB (22659072 bytes)
sector size : 2048
sectors     : 10649
bootable    : no
label       : INTEL_R_SSD_INFO
```

The converted image lists 26 entries. It is a data-only MODE1/2352 disc, so
`bootable: no` is expected.

## Edit results

### ISO: add a file, keep El Torito metadata

Added `HELLO.TXT` to a copy of the Tiny Core ISO:

```text
$ mindaiso add verify/edit.iso verify/HELLO.TXT /HELLO.TXT
added verify/HELLO.TXT -> verify/edit.iso:/HELLO.TXT

$ mindaiso info verify/edit.iso
format      : iso
size        : 39.03 MiB (40923136 bytes)
sectors     : 19982
bootable    : yes
label       : MINDAISO

$ mindaiso list verify/edit.iso | wc -l
118
$ mindaiso list verify/edit.iso | grep HELLO
-         37  HELLO.TXT
```

The edited image still reports `bootable: yes`. A direct El Torito parse of
both images found:

| Check | Original | Edited |
|---|---|---|
| Boot Record Volume Descriptor | LBA 17, valid | LBA 17, valid |
| Boot catalog LBA | 56 | 53 |
| Validation-entry checksum | valid (sum mod 65536 = 0) | valid |
| Default entry bootable flag | 0x88 | 0x88 |
| Default entry media / sector count | 0 / 4 | 0 / 4 |
| Default entry load RBA | 777 | 54 |
| `boot/isolinux/boot.cat` SHA-256 | `eb7a9fd1…` | identical |
| `EFI/BOOT/efiboot.img` SHA-256 | `5e803407…` | identical |
| `boot/isolinux/isolinux.bin` SHA-256 | `8cc471f1…` | `77d0d4b4…` |

The `isolinux.bin` hash is expected to change: the isolinux boot-info table
stores the ISO LBA of the boot image. In the original image `bi_file = 777`;
in the remastered image `bi_file = 54`. Only two bytes differ (offsets 12 and
13, the low bytes of that 32-bit field); the other 24,574 bytes are identical.
`bi_pvd` remains 16 and `bi_length` remains 24,576.

**Known limitation found by this test:** the ISO system area (first 512 bytes
of sector 0) is zeroed by the extract/remaster path. Tiny Core's original
sector 0 begins with the isohybrid MBR (`33 ed 90 90…`); the edited image has
512 zero bytes there. The El Torito CD boot catalog and boot image are valid,
so this does not invalidate the El Torito path. It does mean the isohybrid
USB boot path is not preserved by an edit and would need system-area
preservation or a fresh `isohybrid` pass if USB boot is required. This was not
in scope for the current phase; it is recorded here so it is not mistaken for
a passing test.

### Floppy: add and remove, boot sector preserved

For both FreeDOS 1.44M and KolibriOS:

```text
$ mindaiso add verify/fd144.img verify/NOTE.TXT /NOTE.TXT
added verify/NOTE.TXT -> verify/fd144.img:/NOTE.TXT
$ mindaiso list verify/fd144.img | grep NOTE
-         22  NOTE.TXT
$ mindaiso info verify/fd144.img | grep -E 'format|size|bootable|label'
format      : floppy
size        : 1.41 MiB (1474560 bytes)
bootable    : yes
label       : T2507-BOOT

$ mindaiso remove verify/fd144.img /NOTE.TXT
removed /NOTE.TXT from verify/fd144.img
$ mindaiso list verify/fd144.img | wc -l
84
```

The first 512 bytes (the FAT boot sector) had the same SHA-256 before and after
the add/remove cycle:

| Image | Boot-sector SHA-256 |
|---|---|
| FreeDOS 1.44M | `be0282019b3ab759d32af358777bc2112920f2afc225d43682c6c5d4ad00d01e` |
| KolibriOS | `df70eb30dfee90f3755270e05415b9addf047df473adb3d1db46a09c80027066` |

After removal the entry counts returned to their original values: 84 for
FreeDOS and 297 for KolibriOS.

## GUI run shown in the video

The GUI was driven with a real X server (Xvfb + Openbox) at 1280x720 and
recorded with `ffmpeg -f x11grab`.

- Opened `demo/TinyCore-demo.iso` (fresh copy of the archive.org ISO).
- Expanded `/boot/isolinux` in the image tree.
- Toggled the UltraISO-style dual pane with `F9` (single pane, then dual again).
- Opened **Boot Sector Tools** on the original image; the isolinux boot code
  and the 512-byte sector were visible.
- Dragged `isolinux.cfg` from the image tree to the local pane; the image
  extracted it under `boot/isolinux/isolinux.cfg`.
- Dragged `GUI-DEMO.TXT` into the ISO and then a 256 MiB zero-filled test file
  (`BIG256.BIN`). The second add was intentionally large enough to leave the
  progress dialog on screen; the final image reports 295 MB and still shows
  `El Torito`.
- The final tree contains `BIG256.BIN`, `GUI-DEMO.TXT`, `EFI`, `boot` and
  `cde`; the local pane shows the two host files.

The 256 MiB file is a test fixture only and is not part of the repository.

## What was not tested

- No virtual-machine or hardware boot from the edited ISO. The El Torito
  catalog was validated structurally (validation checksum, default entry and
  boot image), not by booting it in a VM. The system-area limitation above is
  relevant to hybrid USB boot and is explicitly not claimed as passing.
- The Windows and macOS GUI builds were not exercised in this pass.
- UDF, audio CD, Blu-ray and copy-protected discs remain outside the current
  scope.

## Reproduction outline

```bash
# Downloads (images stay outside git)
mkdir -p /tmp/ia-tests && cd /tmp/ia-tests
curl -L -O https://archive.org/download/tiny-core-pure-64-16.2/TinyCorePure64-16.2.iso
curl -L -O https://archive.org/download/freedos-test2507/FDT2507-FloppyEdition.zip
curl -L -O https://archive.org/download/kolibrios-0.7.7.0-9171-gf143ca192-en_US/kolibrios-0.7.7.0-9171-gf143ca192-en_US.img

# ISO inspection and edit
mindaiso info TinyCorePure64-16.2.iso
mindaiso list TinyCorePure64-16.2.iso | wc -l
cp TinyCorePure64-16.2.iso edit.iso
mindaiso add edit.iso HELLO.TXT /HELLO.TXT
mindaiso info edit.iso

# Floppy edit
mindaiso add floppy.img NOTE.TXT /NOTE.TXT
mindaiso remove floppy.img /NOTE.TXT

# BIN/CUE conversion
mindaiso convert 'Intel(R)SSD Info.cue' ssd.iso
mindaiso list ssd.iso
```
