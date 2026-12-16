# GUI (placeholder)

The cross-platform GUI frontend (`mindaiso-gui`) is intentionally left as a
placeholder for a later phase. It will link against `libmindaiso` exactly like
the CLI does, and will be built only when configured with:

```bash
cmake -DMINDAISO_BUILD_GUI=ON ...
```

Planned stack (to be decided): Qt 6 (Widgets/Quick) or a native Win32/Cocoa
shell behind a thin abstraction. No GUI code is added in Phase 1.
