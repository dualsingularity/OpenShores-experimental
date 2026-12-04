# Moving to the public source (checked 2026-12-04)

Compared with https://github.com/Open-Shores/OpenShoresMain at commit 5972fc2. Nothing has been migrated.

## What the AI folder needs there

A syntax-only compile against its headers (not a build or a run) passed with these changes:

| File | Change |
|---|---|
| `client/core/auapp.h` | `friend class AuAiDesigner;` |
| `atom/entities/design/dadesigner.h` | `friend class AuAiDesigner;` |
| `data/designs/auscreport.h` | read-only accessor `IdlePowerNoShields()` |
| `designer/ai/auaiimport.cpp` | both `SetDoorProperties` calls take a new second argument, decor door (`Qt::PartiallyChecked` leaves it alone) |

The menu line in `designer/core/audesignerframe.cpp` is also needed; its File menu still exists but was not compiled.

## Not yet checked

* A full build, linking, and the regression tests.
* Ship files: the part serialization version is the same (0x11), but the new source adds part kinds and door types, so
  designs saved there may not open in our base. Test both directions with real files.
* Whether export and import handle the new parts and decor doors.
* The `GD` change: the file there is much newer, so ours is probably not needed.
