# MindaISO-GUI

Qt Widgets frontend for `libmindaiso`. Qt6 is preferred; Qt 5.15 LTS is
supported as a fallback for older systems. There is no QML, Qt Quick, or
OpenGL dependency: the UI is plain 2D widgets, so it starts quickly and stays
light on low-end machines.

## Architecture

```
gui/
├── main.cpp              QApplication, Fusion style, window icon, JobResult metatype
├── MainWindow.{h,cpp}    dual-pane layout, menus, actions, jobs, local browser
├── InfoPanel.{h,cpp}     compact image bar (format/label/size/boot/media)
├── ImageTreeView.{h,cpp} image explorer; accepts host-file drops; drags paths out
├── LocalStorageView.{h,cpp} QFileSystemModel browser; accepts image-path drops
├── MimeTypes.h           private drag-and-drop MIME type
├── Worker.{h,cpp}        QObject moved to QThread; wraps libmindaiso calls
├── FloppyDialog.{h,cpp}  360K-2.88M, FAT auto/12/16, label, OEM, overwrite
├── BootSectorDialog.{h,cpp} hex view, export .bin, inject .bin, preserve BPB
├── UiUtils.h             human-readable size/date formatting
├── resources.qrc         Qt resource bundle for the turquoise app icon
├── mindaiso.rc.in        Windows executable icon template (configured to .rc)
└── CMakeLists.txt        MindaISO-GUI target (AUTOMOC, Qt5/Qt6 Widgets)
```

The window/taskbar/About icon is the turquoise MindaISO mark in
`assets/mindaiso-logo.svg`. Raster sizes are embedded from
`assets/mindaiso-logo-*.png` through `resources.qrc`; Windows embeds
`assets/mindaiso.ico` in `MindaISO-GUI.exe`, and macOS copies
`assets/mindaiso.icns` into the bundle's `Resources` directory.

## Dual-pane layout

The central widget is a horizontal `QSplitter`:

1. **Image pane** — compact `InfoPanel` bar plus the `ImageTreeView` listing
   directories and files from `minda_image_list`. Columns are name, size,
   modified date, and type. Double-click a directory to expand/collapse it.
2. **Local Storage pane** — a `QFileSystemModel` browser with an editable path
   bar, Up/Home buttons, and a `LocalStorageView` tree.

`View -> Dual-Pane (UltraISO Style)` (F9) toggles the Local Storage pane.
Single-pane mode hides it and lets the image pane use the full window.

## Drag and drop

| Direction | Mechanism | Core call |
|---|---|---|
| Local Storage → Image pane | `QFileSystemModel` URL drag; `ImageTreeView` accepts URLs | `minda_add_file` |
| Image pane → Local Storage | custom `application/x-mindaiso-image-paths` drag; `LocalStorageView` extracts to the drop directory | `minda_extract_image` per selected path |

Dropping onto a local directory row targets that directory; dropping on a file
row targets its parent; dropping on empty space targets the current root.
Dropping local files onto the image pane targets the selected image directory,
or the image root when nothing is selected.

## Threading model

`MainWindow::startJob()` creates a short-lived `QThread` and moves a `Worker`
onto it. Every potentially slow call (`minda_image_open`, `minda_image_list`,
`minda_add_file`, `minda_remove_file`, `minda_extract_image`,
`minda_convert_to_iso`, `minda_create_floppy`) runs there.

- The worker passes `Worker::progressCallback` through the public
  `minda_progress_fn` slot, emitting `progress(percent, message)` to the UI.
- `QProgressDialog` displays it and its Cancel button calls `Worker::cancel()`;
  the callback returns non-zero, so the core returns `MINDA_E_CANCELLED`.
- `minda_image_list` uses the entry callback to check cancellation between
  entries.
- `JobResult` is registered with `qRegisterMetaType` and carries the image
  info, flat entry list, boot-sector bytes, or an error string back to the GUI
  thread.

## Features wired to the C API

| UI action | libmindaiso call |
|---|---|
| Open Image | `minda_image_open` + `minda_image_get_info` + `minda_image_list` |
| Create Floppy | `minda_create_floppy` |
| Convert to ISO | `minda_convert_to_iso` |
| Extract All | `minda_extract_image` |
| Add Files / Add Folder / drop | `minda_add_file` |
| Remove Selected | `minda_remove_file` |
| Drag image entries to Local Storage | `minda_extract_image` with `path_filter` |
| Boot Sector Tools | `minda_read_boot_sector` / `minda_write_boot_sector` |
| About | `minda_version_string`, `qVersion` |

Add/Remove are enabled only when the core reports `MINDA_CAP_EDIT` and the GPL
module is available (floppy editing is always available). Convert and Extract
similarly require the GPL module for non-ISO formats.

## Build

Qt6:

```bash
cmake -S . -B build-gui -G Ninja \
      -DMINDAISO_BUILD_GUI=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build-gui
./build-gui/gui/MindaISO-GUI
```

Qt5.15 fallback (when both are installed, disable Qt6 discovery to force Qt5):

```bash
cmake -S . -B build-gui-qt5 -G Ninja \
      -DMINDAISO_BUILD_GUI=ON -DCMAKE_DISABLE_FIND_PACKAGE_Qt6=ON
cmake --build build-gui-qt5
```

If neither Qt6 nor Qt5 Widgets is installed, configuration prints a warning
and leaves the GUI disabled; CLI-only builds are unaffected. On Debian/Ubuntu
the packages are `qt6-base-dev` or `qtbase5-dev`.

Headless smoke test:

```bash
QT_QPA_PLATFORM=offscreen MINDAISO_GUI_SMOKE=1 \
  ./build-gui/gui/MindaISO-GUI /path/to/image.iso
```
