# AI assistance in the spacecraft designer

* **File → Export for AI** writes the open design as JSON. Refresh obstructions first for a current hull volume.
  `performance` holds the designer's own figures and its errors and warnings (see Sizing system volumes).
  The format is described in `export-format.md`.
* **File → Import AI Changes** (offline designer only) adds new parts, and repaints, moves or deletes existing ones.
  One Undo reverses all the part changes of an import. Read `editing.md` before writing changes.

Changes to original OpenShores files are listed in `core-edits.md`.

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
* Raised deck: a void's floor may ramp up to a higher level part (and the room floor with it). Stations may stand on
  any level part. Doors still need the bottom of both rooms level, so start the ramp inside the room, past the door,
  and keep windows in wall segments the ramp's breaks do not split. See `examples/fitted-bridge-ship.json`.
* Walk paths are used by NPCs only. Put them 1.64 ft (0.5 m) above the floor.
* `room`: interior walls that a door can cut. (A `hull` takes a `"ref"` too, for hull doors.) Wound like a `mesh`. Give it a `"ref"` name.
* `door`: `{"type": "door", "walls": ["Aft", "Fore"], "min": [-3,-0.5,0.5], "max": [3,0.5,8.5], "automatic": true}`.
  `walls` names two rooms listed earlier. The box covers the doorway through both walls, with its bottom level with
  both floors. It is at least 5 ft wide, 6 ft high, and 4 ft thick at most. A box 8 ft high gives comfortable headroom. The importer leaves a 0.2 ft sill, cuts the
  rooms with the designer's jig cut, and links a room void and walk path to the door's open state. Rooms are new
  parts in the same file, or existing parts named in `"refs"` (see [editing.md](editing.md)).
* The door's open state is empty, as the jig cut leaves it, so an open door disappears. Animate it in the designer.
* `hullDoor`: like `door`, but `walls` names a room and then a hull that has a `"ref"`:
  `{"type": "hullDoor", "walls": ["Aft", "Hull"], "min": [7.5,-11,0.5], "max": [10.5,-5,8.5]}`. The box starts inside
  the room wall and ends outside the hull. The importer adds a room void, hull void and walk path linked to the open
  state, and marks the door as a hull door. The room's NPC path should end 3 ft inside the middle of the door (less
  half its depth). See `examples/hull-door.json`.
* `window`: `{"type": "window", "walls": ["Fore", "Hull"], "through": "x", "min": [-10.5,4,3.5], "max": [-7.5,10,7]}`.
  `walls` names a room, then a hull or another room. The box is a window jig passing along `through` (`x`, `y` or `z`),
  cut with the designer's jig cut. Keep it inside the room's wall, clear of floor, ceiling and corners. A room and hull
  get one pane at the hull; two rooms get a pane each. See `examples/windows.json`.
  Optional `"outline": [[a,b],[a,b],[a,b],[a,b]]` makes a four-cornered opening instead of a rectangle, for tapered
  faces such as the angled strips beside a canopy. The pairs go round the opening along the two axes other than
  `through` (for `z`: x,y); `min` and `max` then only matter along `through`. See `examples/fitted-bridge-ship.json`.
* NPC walk paths in the two rooms should end 3 ft beyond the middle of the wall (plus half its thickness), where the
  door's own path ends. See `examples/two-rooms-door.json`.
* `console`: `{"type": "console", "station": "helm", "at": [0,7,0.5], "look": [0,1,0]}`: a swivel console with its
  chair. `station` is `helm`, `navigator`, `command` or `engineer` (`"ftl": "none"` for a spacecraft that is not a starship). An engineer console
  provides a level 1 warp FTL drive. `at` is the swivel point on the floor (the room void's bottom).
  `look` is level, default front; a helm must face front. The footprint, about 3.3 ft wide, 2 ft behind `at` and 3.6 ft
  ahead of it, must fit inside a room void listed earlier. See `examples/helm.json`.
* `station`: a desk station on furniture of **any design**. Make the desk, console bank, stool and so on from `mesh`
  parts in any shape and color, listed first, then say where the operator sits and where the screen goes:
  `{"type": "station", "station": "helm", "at": [0,5,0.5], "look": [0,1,0],
  "screen": {"bottom": [0,7.95,3.4], "top": [0,7.95,4.85], "width": 2.8}}`.
  `bottom` and `top` are the middles of the screen's near and far edges; it may be upright, sloped or flat.
  Requirements: a mesh face lies parallel, up to 0.3 ft behind the whole screen; the screen is square to `look`, its
  middle 1 to 5 ft ahead of the seat, at most 1 ft to a side, 0.8 to 5.5 ft up, and visible from the seat; the seat
  and screen stand on a room floor clear of other stations. The shape of the furniture is not checked, so leave room
  for the operator's legs. See `examples/custom-desk.json`.
* `deskStation`: a ready-made sample desk for when the user has no design in mind. Same fields as `console`. Makes a screen laid on a sloped desk (4 ft wide, 3 ft high) with a stool.
  `at` is the stool, on the floor; the desk's back is 3.2 ft ahead of it. See `examples/desk-station.json`.
  Mesh and hull faces may also take `"paint": "#rrggbb"`.
* `panel`: a service panel on a wall: `{"type": "panel", "system": "powerPlant", "center": [3,-14,4.9],
  "facing": [0,1,0]}`. `system` is `ftlDrive` (needs an engineer console listed earlier),
  `maneuverDrive`, `powerPlant`, `capacitor` or `lifeSupport`. `center` is on a room
  or mesh face listed earlier, usually about 4.4 ft above the floor; `facing` points out of the wall. `width` and
  `height` default to 3 ft. The panel must be wholly on the wall, with room to stand 2 ft in front and clear of doors.
* `systems` (top level, beside `parts`): hull volumes in cubic meters for `maneuverDrive`, `powerPlant`, `capacitor`,
  `fuel`, `lifeSupport`, `hold` and `ftlDrive`. Unnamed volumes are kept and the rest of the hull goes to skeleton. Propose figures
  to the user before using them. Undo removes imported parts but not these volumes; change them in design properties.
  Give the design a name in the designer. See `examples/engine-room.json`.
* `structure` (top level): `starship` or `spacecraft`. A starship needs an engineer console, FTL drive volume and a
  big enough capacitor, and so a big enough hull: FTL needs grow slowly with hull size, so small hulls cannot carry
  them. At about 1,650 cubic meters, FTL 390 and capacitor 460 work. See `examples/starship.json`.
* Hulls should look like craft, not boxes, unless the user wants otherwise: taper the nose, shape the engine section,
  add wings or fins as extra `hull` parts. Keep walls flat and upright where doors and windows pass through.
* Cockpits: put the bridge where the hull has flat, upright faces for windows, such as a stepped front above a lower
  nose, and keep anything outside below the window sill. Preview starts at the helm, so players begin on the bridge.
  See `examples/bridge-ship.json`: a bridge with front and side windows, joined to the other rooms by a hallway.
* Canopies that follow the hull: slope the room's front wall parallel to the hull's sloped nose, about 1 ft inside
  it, and cut with a window `"through": "z"` that passes through both slopes. The pane takes the hull's shape. Keep
  the rear and side walls the door or window cuts as single faces, and the nose ahead below the seated eye. See
  `examples/canopy-ship.json`, and
  `examples/full-canopy-ship.json` for a full canopy built from windscreen, roof and side panes with frames between.
  `examples/refit-ship.json` moves the engine room aft and adds a section between it and the other rooms.
  `examples/nacelle-ship.json` adds engine nacelles and painted nozzles as extra hull parts, which also adds volume.
  `examples/fitted-bridge-ship.json` fits a bridge and windows inside an unchanged hull (preferred when the user likes the hull shape).
* A ship with no helm starts preview at the design origin, as in `main`, which may leave the player below the floor.
* `texture` is a palette slot, 0 to 14. Textures repeat every 8 ft, upright on walls and aligned front to back on floors and ceilings. After doors and windows are cut, the importer maps
  every visible face again, so cut pieces and linings are not smeared; linings use slot 0. Window panes get a plain
  tint with no pattern, as on the bundled ships.

See `examples/simple-hull.json`, and `examples/cockpit.json` for a hull with a room inside.

See `build-notes.md` for cautions and finishing details a particular ship may need.

## Flight operations

Footprints are width x length along `look`. Every spot and launch pad must lie wholly inside one room void, and
parking spots, vehicle spots and launch pads must not overlap.

* `{"type": "parkingSpot", "vehicles": "space", "at": [x,y,z], "look": [0,1,0]}`: `at` is the middle, on the floor.
  space 39 x 56 ft, rocket 33 x 33 ft, ground 20 x 39 ft, water 39 x 79 ft. Rockets can also use space spots. The
  designer's spacecraft parking spot is not imported: it is about 238 ft square, and the code that uses it is for
  buildings.
* `{"type": "vehicleSpot", "vehicle": "Space Fighter F1", ...}`: about 5.4 ft square, for one kind of vehicle.
* `{"type": "itemSpot", "item": "Bread", "switch": "none", ...}`: about 2.2 ft square; `switch` none, on or off.
  Names are those in the designer's spot list.
* `{"type": "launcher", "at": [x,y,z], "look": [1,0,0], "exit": [x,y,z]}`: a 39 x 56 ft pad and the point outside
  the ship that vehicles are thrown to. A `hullDoor` that the straight line from the pad to `exit` passes through
  becomes its launch tube door, which opens for a launch. When closed it must block that line, so put `exit` high
  enough that the line clears the 0.2 ft door sill.
* `{"type": "landingSystem", "at": [x,y,z], "look": [0,-1,0], "length": 40, "width": 20}`: a recovery runway. `at` is
  its terminating end, usually inside the hangar, and it runs toward `look`. The game uses only that end and the
  direction, and its runway is always 1640 ft (500 m) long, so the part is drawn small; `length` and `width` change
  only how big it is in the designer. If you resize one by hand, keep the middle of the terminating edge where it is:
  scaling about the center moves where vehicles are caught.
* `{"type": "landingGear", "boxes": [{"min", "max", "paint"}], "pivot": [x,y,z], "axis": [1,0,0], "fold": -90,
  "steps": 4}`: one leg made of boxes, drawn extended. It swings `fold` degrees about the hinge to retract, with
  `steps` (0 to 9) shapes in between. The retracted shape is empty unless `"showRetracted": true`. Make one entry
  per leg. The extended legs set how high the ship sits.

**Hangar and launch tube doors:** size them for the vehicles. Model sizes (width x length x height, ft):
Space Fighter F1 28 x 30 x 8, F2 26 x 28 x 8, Space Transport 37 x 27 x 8, Helicopter 17 x 24 x 8, Space Rocket
20 x 40 x 20. A door box 52 ft wide reaching 25 ft above the floor leaves about 7 ft each side of a transport and
clears a rocket.

See `examples/stage3-hangar-ship.json`.

## Sizing system volumes

Starting targets for quality 1 components, drawn from the stock spacecraft. Propose volumes to the user, who can
override any target.

| System | Target |
|---|---|
| Maneuver drive | Vertical acceleration of at least 30 m/s² (the designer warns below 10; stock ships have 25 to 65) |
| Power plant | Output covers idle draw with shields up; add an engineer station if power plant plus drive exceeds 100 m³ |
| FTL drive | About 5% above the volume needed to engage |
| Capacitor | At least 5% above the energy to engage FTL, two full shots of any energy weapon, and no designer warning |
| Fuel | About 7 days at idle, as the stock small ships; more for long range if the user wants it |
| Life support | At least 1 m³ per berth, with some spare |
| Sensor | Only with its station; size for the ship's role |
| Shield | At least 145 m³ or no shield station; more is recommended, especially with volume to spare (see below) |
| Hold | The cargo the user asks for |
| Framework (`skeleton`) | Whatever is left; tell the user when it is more than about 20% |

**Shields.** Each of the six sides must absorb at least one full bundle from the smallest worthwhile energy bay, two
beams (180 to 450 hp at quality 1). A quality 1 shield absorbs about 1.24 hp per side per m³:

* 145 m³ is the absolute minimum (180 hp). If it does not fit, recommend no shield and no shield station.
* 363 m³ absorbs that bundle's best hit; recommend it or more for combat ships and wherever volume is spare. A three
  beam bundle's best hit takes 544 m³, four beams 725 m³. A better powered attacker lands more shots in a row.
* The power plant should replace an emptied side (`shieldSideRefillTerajoules`) within 60 seconds on top of idle draw
  with shields up, and the capacitor should hold that much beyond what FTL and weapons need.

Check `shieldHpPerSide` in `performance`. These figures compare energy beams only.

Results depend on the ship's mass, so fixed percentages do not work: import, then **Export for AI** and read
`performance`, adjust, and show the user the final volumes and figures. `examples/stage3-hangar-ship.json` is a worked
example. The other test ships exercise features and are not tuned.

## Fittings

* `{"type": "statusPanel", "panel": "alert", "center": [x,y,z], "facing": [1,0,0]}`: a wall screen placed like a
  service `panel`. `panel` is alert (has the siren), lifeSupport (3 x 2 ft), mission or worldMap (8 x 4).
  * alert is just an indicator light, so shape it to suit the ship: `width` and `height` of 0.1 to 60 and 30 ft, such
    as a thin strip, or instead of `center`, `width` and `height` give four `corners` on the wall of any convex
    four-cornered shape, counter-clockwise from the front starting bottom left. Use as many as you like.
  * mission is filled with text laid out for a picture four times as wide as it is tall: 8 x 2 by default, and the
    height defaults to a quarter of the `width`. Keep that shape.
  * Others take `width` and `height` of 0.5 to 16 ft.
  * lifeSupport also needs `"room"`: the `ref` of a `roomVoid` listed earlier that has a `group`, which names the room
    it reports on.
* `{"type": "berthName", "berth": "b1", "center", "facing", "width": 2, "height": 0.5}`: the name plate of the
  `berth` with that `ref`.
* `{"type": "customDecal", "center", "facing", "width", "height", "texture": 10}`: one upright copy of a palette
  texture just off a wall or hull. Supply your own picture (up to 256 x 256) in `palette`.
* `{"type": "camera", "at": [x,y,z]}`: a remote camera. The viewer looks around freely from that point, so keep it
  about 3 ft clear of surfaces. The controls are Remote Camera On/Off (Home) and Next (Page Up) at stations that offer
  them, such as the command station.
* `{"type": "gameTable", "at": [x,y,z], "look": [0,1,0]}`: the game draws the table and its four chairs itself, so add
  no furniture for it. Keep a 13 ft square clear around `at`, inside a room void.

See `examples/stage4-fittings-ship.json`.

## Examples

| File in `examples/` | Shows |
|---|---|
| `simple-hull`, `cockpit` | A bare hull; a hull with a room |
| `two-rooms-door`, `hull-door`, `windows` | Doors and windows |
| `helm`, `desk-station`, `custom-desk`, `engine-room`, `starship` | Consoles, desks, service panels, system volumes, FTL |
| `bridge-ship`, `canopy-ship`, `full-canopy-ship`, `fitted-bridge-ship` | Bridges and canopies |
| `refit-ship`, `nacelle-ship` | Reworking a layout; nacelles |
| `systems-ship`, `crew-ship`, `turret-ship` | Sensors and shields; berths; a turret |
| `finished-ship`, `textured-ship` | Paint, lamps, decals, contrails; textures |
| `stage1-stations-ship` | Weapon, medic, transporter and power relay stations, troop posts, pod bay |
| `stage3-hangar-ship` | Parking spots, vehicle and item spots, launcher and launch tube door, recovery runway, landing gear |
| `stage4-fittings-ship` | Status panels, game table, berth name plates, custom decals, remote cameras |
| `stage2-lift-only-ship`, `stage2-stairs-only-ship`, `stage2-ladder-only-ship`, `stage2-decks-ship` | Moving between decks, hatches, barriers, hull voids |

## Not imported yet

Changing existing parts, including replacing shapes and turbo lift stops, is covered in `editing.md`. Building parts, environment
voids, editing aids, the designer station and the spacecraft parking spot are left out.
