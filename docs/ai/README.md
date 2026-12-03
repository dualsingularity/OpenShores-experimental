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
* Faces are flat, convex triangles or quads.
* `hull` and `roomVoid`: one closed solid with consistently wound faces (a room void has at most 64).
* `mesh`: visible geometry such as floors and walls. Wind each face counter-clockwise as seen from its visible side.
* Room voids are never textured. They get artificial gravity with real +Z up unless the part sets
  `"gravity"` (`artificial`, `natural` or `zero`) or `"up": [x,y,z]`.
* `walkPath`: `{"type": "walkPath", "from": [x,y,z], "to": [x,y,z]}`. Put both ends inside a room void.
* Keep room voids about 1.64 ft (0.5 m) inside walls. The bottom of the void is what characters stand on, so make
  it level with the visible floor.
* Put walk paths and the helm 1.64 ft (0.5 m) above the floor.
* `helm`: `{"type": "helm", "at": [x,y,z], "look": [0,1,0]}`. Preview starts the player at the helm; without one
  the player starts at the ship's origin, which may be under a floor.
* `texture` is a palette slot, 0 to 14.

See `examples/simple-hull.json`, and `examples/cockpit.json` for a hull with a room inside.
