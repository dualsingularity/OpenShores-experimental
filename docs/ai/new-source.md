# The AI work on the public source

Branch `ai-newsource` is https://github.com/Open-Shores/OpenShoresMain at commit 5972fc2 plus the AI work from
`ai-exporter`. `main` and `ai-exporter` are unchanged.

## Differences from `ai-exporter`

* Same four core edits (see core-edits.md), reapplied to the new files.
* `designer/ai/auaiimport.cpp`: both `SetDoorProperties` calls pass the new decor door argument as
  `Qt::PartiallyChecked`, which leaves it alone.
* The one-byte `GD` change is not carried over.
* The new source calls the "Space Vehicle Recovery System" part "Runway" in exports. Make change files from an export
  made by the same build.

## Checked on Linux (2026-12-04)

* `AuSceneClient` builds and links (native build, GCC 13; a placeholder stood in for the generated audio pack).
* All 28 examples import. Their results match the old base except the reported blueprint size (16 bytes larger) and
  the renamed part above.
* The edit, opening removal, shape replacement and lift tests give the same results as on the old base.
* The nine spacecraft shipped with the new source load in both builds; their exports differ only by that name.
* All 28 examples saved by the new build load in the old build. A design saved by the old build was edited in the new
  one.

## Not checked

* The Windows build, the menu and dialogs, and anything on screen.
* Designs using the new source's added part kinds or decor doors, in either build.
* Multiplayer or server programs.
