# AI assistance in the spacecraft designer

* **File → Export for AI** writes the open design as JSON. Refresh obstructions first for a current hull volume.
* **File → Import AI Changes** (offline designer only) adds new parts. One Undo removes the whole import.

## Import format, version 1

```json
{"format": "openshores-ai-import", "version": 1,
 "parts": [{"type": "hull", "group": "optional",
            "vertices": [[0,0,0], [10,0,0], [0,10,0], [0,0,10]],
            "faces": [{"v": [0,2,1], "texture": 0}, {"v": [0,1,3], "texture": 0},
                      {"v": [1,2,3], "texture": 0}, {"v": [2,0,3], "texture": 0}]}]}
```

* Coordinates are design coordinates in feet: +x left, +y front, +z up.
* Only `hull` parts. Faces are flat, convex triangles or quads.
* Each part is one closed solid with consistently wound faces.
* `texture` is a palette slot, 0 to 14.

See `examples/simple-hull.json`.
