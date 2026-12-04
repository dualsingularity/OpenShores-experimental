# Changing existing parts

An AI import file may carry a `"changes"` list that repaints, moves or deletes parts already in the design, and `"refs"` that let new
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

The importer changes only the parts named. Work out the rest from the export.

| Changing | Also deal with |
|---|---|
| Any part with linked parts (`associatedPart`) | Move or delete the linked parts too: a door's voids and walk path, a hull door's hull void, a berth's name plate |
| A door, hull door or window | The openings in the walls. See below |
| A room or hull | Its doors, windows, wall panels, decals and lights, and the room void inside it |
| Furniture | Whatever stands on or against it: station screens, berths, stools |
| A walk path, room void, ladder, stairs or lift | Crew routes. Paths join only where ends meet exactly |
| A hull's shape, or deleting it | Hull volume and system volumes |
| A station | The helm must face front; each berth, engineer position and bay has its own requirements |

New walk paths in a change file may join the paths already in the design (copy an end exactly from the export's
`segments`; ends within 2 ft are snapped). Every group of new paths must lead from an existing one. The importer does
not check routes broken by moving or deleting.

## Doors and windows

A door or window is a part set into a **hole cut in the walls**. Moving or deleting it leaves the walls as they are.

To find what belongs to a door: the door part, every part whose `associatedPart` is its id, and the walls (rooms, and
the hull for a hull door) whose faces surround its `min`/`max` box. A window has no linked voids or paths.

**Deleting a door or window**

1. Delete it and every part linked to it.
2. Close the opening in each wall: add a `room` or `mesh` part with faces covering the hole, on the plane of the wall,
   matching the texture and paint of the faces around it. The wall's exported faces show the edges of the hole.
3. Repair the walk paths that ran through the doorway, or delete those that now lead into the wall.

**Moving a door or window**

Moving the part alone is only right when the holes already match its new place. A new door can be cut into an
existing wall with `refs`, but the old hole cannot yet be filled automatically. If the old hole may be patched by hand,
delete as above and add the new door with `refs`, in one file. For a clean wall instead, in one file:

1. Delete the door or window, its linked parts, and each wall part it is set in. Delete anything linked to those walls.
2. Add replacement walls without that hole (`room` and `hull` with a `ref`), then the `door`, `hullDoor` or `window`
   at the new place, as in an ordinary import.
3. A replaced wall loses **all** its openings and the exported faces include the cuts. Rebuild every other door and
   window in it the same way, and check panels, decals and lights on it.
4. Add walk paths joining the new doorway to the rest.

Tell the user this rebuilds walls, and propose it before writing the file.

## Not yet possible

* Replacing a part's shape while keeping its id.
* Filling an old opening automatically.
