# Edits to original OpenShores files

AI assistance lives in `src/lib/designer/ai` and `docs/ai`. An original file is edited only where a feature cannot work
without it. Keep this list current; it is what must be carried over to a new copy of the source.

| File | Edit | Needed for |
|---|---|---|
| `src/lib/designer/core/audesignerframe.cpp` | Include and one call, `AuAiMenu::Add` | The File menu entries |
| `src/lib/client/core/auapp.h` | `friend class AuAiDesigner;` | Reaching the offline designer to apply changes |
| `src/lib/atom/entities/design/dadesigner.h` | `friend class AuAiDesigner;` | Applying repaint, move, delete and add as one Undo |
| `src/lib/data/designs/auscreport.h` | Read-only `IdlePowerNoShields()` | That figure in Export for AI |

`resources/runtime/client/GD` also differs from `main` by one byte (version 8 to 9, commit 54264f9). It is not part of
AI assistance; it was changed to resolve a launch error. Revisit it when moving to the newer OpenShores source, which
may make it unnecessary. Until then, leave it out of anything merged into or shared with the public branches.

The `friend` lines depend on these private names: `AuApp::m_I`; `DaDesigner::m_Design`, `m_EnvLock` and
`SetPartChangeTimesNoLock`. `AuAiDesigner` mirrors `DaDesigner::AddParts`, so compare the two after updating the source.
