# Changing existing parts

An AI import file may carry a `"changes"` list that repaints, moves, deletes or reshapes parts already in the design and takes out doors and windows, and `"refs"` that let new
parts cut into or attach to existing ones. Read this
before writing one, especially before touching doors or windows.

## Workflow

1. **File → Export for AI.** Always start from a fresh export.
2. Write the change file, taking part ids, types and extents from that export.
3. **File → Import AI Changes** (offline designer only). A summary lists every change, anything likely to need repair
   and any new designer errors or warnings. Nothing happens unless the user answers Yes.

One Undo reverses all the part changes in a file. It does not reverse system volumes or the texture palette. If any
change is invalid, nothing at all is applied.

## Format

```json
{"format": "openshores-ai-import", "version": 1,
 "changes": [
   {"op": "repaint", "id": 4, "expect": {"type": "Room", "min": [-16,-12,0.5], "max": [16,12,11]},
    "faces": [0, 1], "paint": "#804020", "texture": 3},
   {"op": "move", "id": 33, "expect": {"type": "Mesh", "min": [-12.8,-32.4,0.5], "max": [-9.2,-25.6,1.55]},
    "by": [0, 2, 0]},
   {"op": "delete", "id": 45, "expect": {"type": "Decal", "min": [-18.05,-6,8], "max": [-18.05,6,20]}}
 ],
 "parts": []}
```

`parts`, `systems` and `palette` work as in an ordinary import and may be left out. Changes are made first, then the
new parts are added.

* `id` and `expect` are required. `expect` is the part's `type`, `min` and `max` exactly as exported (leave `min` and
  `max` out only if the export has none). Several changes to one part all quote the part as exported. If the design has
  changed since, the file is refused.
* `repaint` takes any of `texture` (palette slot 0 to 14), `paint` (`"#rrggbb"`, `"#aarrggbb"` or `"none"`),
  `selfIllumination` (0 to 1) and `effect` (a surface effect name or `"none"`). `faces` lists face numbers in the order
  the export gives them; without it every face changes. Doors and other parts with states change in every state.
  Texture coordinates are kept. Voids and paths cannot be repainted.
* `move` takes `by` `[x,y,z]` in feet and/or `rotate` `{"about": [x,y,z], "degrees": d}`. A turn is about a vertical
  axis, positive clockwise seen from above (front goes to starboard), and happens before the shift.
* `removeOpening` takes out a door, hull door or window and closes the walls. See "Doors and windows" below.
* `replace` gives a room, mesh or hull a new shape. See "Replacing a shape" below.
* `delete` removes the part. Every part whose `associatedPart` is a deleted part must be deleted in the same file.

Locked parts, hidden parts and parts sealed by another architect cannot be changed.

## Cutting and attaching to existing parts

Name existing parts in a top-level `"refs"`, then use those names in `parts` wherever an ordinary import takes a name
given earlier with `"ref"`:

```json
{"format": "openshores-ai-import", "version": 1,
 "refs": {
   "lounge":   {"id": 4, "expect": {"type": "Room", "min": [-16,-12,0.5], "max": [16,12,11]}},
   "quarters": {"id": 6, "expect": {"type": "Room", "min": [-16,-34,0.5], "max": [16,-12,11]}}
 },
 "parts": [
   {"type": "door", "walls": ["lounge", "quarters"], "min": [6,-15,0.5], "max": [12,-11,9.5], "automatic": true}
 ]}
```

* `id` and `expect` follow the same rules as in `changes`. A file may use `refs`, `changes` or both; changes are made
  first, so a ref quotes the part as exported but the new parts see it as changed.
* Rooms and meshes serve as walls for doors, hull doors, windows and wall panels; hulls for hull doors and windows;
  room voids, berths, weapon parts and doors wherever a part asks for one by name. Other types cannot be referred to.
* Mind the order in `walls`: they are the two walls the box actually passes through, as in an ordinary import. A door
  between the wrong pair of rooms is refused as "could not be cut".
* A new opening may not overlap an existing door, hull door, window, wall panel, screen or decal.
* Give new doors and windows a `"group"` (the export shows each room's). It is not taken from the existing room, and
  without it the designer warns that the new void or window has no group.
* An existing wall that gets an opening keeps its id and the textures and paint of untouched faces. The faces the cut
  creates are mapped to the grid. The summary lists each wall cut, and the same single Undo restores it.
* As with any new door, add walk paths in the rooms ending where the door's own path ends, leading from the
  existing paths. Importing the same file twice is refused, because the new door would overlap the first.

## What does not follow a change

Apart from `removeOpening`, the importer changes only the parts named. Work out the rest from the export.

| Changing | Also deal with |
|---|---|
| Any part with linked parts (`associatedPart`) | Move or delete the linked parts too: a door's voids and walk path, a hull door's hull void, a berth's name plate |
| A door, hull door or window | The openings in the walls. Use `removeOpening`; see below |
| A room or hull | Its doors, windows, wall panels, decals and lights, and the room void inside it |
| Furniture | Whatever stands on or against it: station screens, berths, stools |
| A walk path, room void, ladder, stairs or lift | Crew routes. Paths join only where ends meet exactly |
| A hull's shape, or deleting it | Hull volume and system volumes |
| A station | The helm must face front; each berth, engineer position and bay has its own requirements |

New walk paths in a change file may join the paths already in the design (copy an end exactly from the export's
`segments`; ends within 2 ft are snapped). Every group of new paths must lead from an existing one. The importer does
not check routes broken by moving or deleting.

## Doors and windows

A door or window is a part set into a **hole cut in the walls**. `delete` and `move` leave the walls as they are, so
use `removeOpening` instead.

**Removing a door or window**

```json
{"op": "removeOpening", "id": 57, "expect": {"type": "Automatic Door", "min": [0,-14,0], "max": [12,0,9.5]}}
```

* The part goes, with everything linked to it (a door's voids and walk path, a hull door's hull void). Do not list those.
* Linings are removed and each hole is covered by a new face with the paint and texture of the wall beside it, the
  texture carried straight across. Seams may show as extra edges in the designer.
* Only rectangular openings square to the axes, in flat walls, can be filled. Slanted canopy windows, four-cornered
  `outline` windows that are not rectangles and turbolift doors are refused. For those, rebuild the walls (see below).
* Where two panes share one opening between two rooms, remove both in the same file.
* **Walk paths in the rooms that led to the door stay.** `delete` them or leave them only if they still lead somewhere.

**Moving a door or window**

One file does it: `removeOpening` the old one, name the walls in `"refs"` (quoting them as exported), add the new
`door`, `hullDoor` or `window` in `parts`, `delete` the walk paths that led to the old doorway and add paths to the
new one. A moved door is a new part: set its `group`, `texture` and `automatic` again, and redo any change made to
the old one, such as paint or animation.

```json
{"format": "openshores-ai-import", "version": 1,
 "changes": [
   {"op": "removeOpening", "id": 57, "expect": {"type": "Automatic Door", "min": [0,-14,0], "max": [12,0,9.5]}},
   {"op": "delete", "id": 52, "expect": {"type": "Walk Path", "min": [0,-9,2.14], "max": [9,-9,2.14]}}
 ],
 "refs": {"lounge": {"id": 36, "expect": {...}}, "quarters": {"id": 38, "expect": {...}}},
 "parts": [
   {"type": "door", "group": "Lounge", "walls": ["lounge","quarters"], "min": [-12,-15,0.5], "max": [-6,-11,9.5]},
   {"type": "walkPath", "from": [0,-9,2.14], "to": [-9,-9,2.14]}
 ]}
```

**When a hole cannot be filled automatically**, delete the door or window, its linked parts and each wall part it is
set in, then add replacement walls and every opening they need, as in an ordinary import. Tell the user this rebuilds
walls, and propose it before writing the file.

## Replacing a shape

```json
{"op": "replace", "id": 15, "expect": {"type": "Mesh", "min": [...], "max": [...]},
 "shape": {"vertices": [...], "faces": [{"v": [0,1,2,3], "texture": 2, "paint": "#8a2a2a"}]}}
```

* `shape` is written like an imported `room`, `mesh` or `hull` (the kind of the part), with the same winding rules.
  The part keeps its id, name, group and links. All old faces, paint and openings are lost, so give them again.
* A door or window set in the old shape must be taken out with `removeOpening` in the same file. New ones may then be
  cut into the new shape by naming it in `"refs"` (quoting it as exported).
* A console, berth, screen, panel or decal must keep the surface it lies against, or be deleted in the same file.
* Voids, walk paths, lights, furniture and hull volume do not follow. Check them.

## Not yet possible

* Filling slanted or irregular openings.
* Replacing the shape of anything but rooms, meshes and hulls.
