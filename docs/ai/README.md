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
* Raised deck: a void's floor may ramp up to a higher level part (and the room floor with it). Stations may stand on
  any level part. Doors still need the bottom of both rooms level, so start the ramp inside the room, past the door,
  and keep windows in wall segments the ramp's breaks do not split. See `examples/fitted-bridge-ship.json`.
* Walk paths are used by NPCs only. Put them 1.64 ft (0.5 m) above the floor.
* `room`: interior walls that a door can cut. (A `hull` takes a `"ref"` too, for hull doors.) Wound like a `mesh`. Give it a `"ref"` name.
* `door`: `{"type": "door", "walls": ["Aft", "Fore"], "min": [-3,-0.5,0.5], "max": [3,0.5,8.5], "automatic": true}`.
  `walls` names two rooms listed earlier. The box covers the doorway through both walls, with its bottom level with
  both floors. It is at least 5 ft wide, 6 ft high, and 4 ft thick at most. A box 8 ft high gives comfortable headroom. The importer leaves a 0.2 ft sill, cuts the
  rooms with the designer's jig cut, and links a room void and walk path to the door's open state. Rooms must be new
  parts in the same file; existing walls are not cut.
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
  chair. `station` is `helm`, `navigator`, `command` or `engineer`. An engineer console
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
| `stage2-lift-only-ship`, `stage2-stairs-only-ship`, `stage2-ladder-only-ship`, `stage2-decks-ship` | Moving between decks, hatches, barriers, hull voids |

## Not imported yet

Fittings (alert, life support, mission and world map panels, remote camera, game table, berth name plate, custom
decals). The importer only adds parts; it cannot yet replace, delete or repaint existing ones. Building parts,
environment voids, editing aids and the designer station are left out.

See `station-placement.md` before placing stations: it records which rooms they usually belong in.

When writing import files, round coordinates to 4 decimals (0.0001 ft). The importer and exporter do not round, so
existing geometry is not shifted.

Sensors and shields: `console` also takes `"station": "sensor"` or `"shield"` (energy shields), `panel` takes
`"system": "sensor"` or `"shield"`, and `"systems"` takes `sensor`, `shield` and `cryoBerth`. A system with volume
needs its console, or the design fails finalization.

* `berth`: `{"type": "berth", "berth": "crew", "at": [x,y,z], "look": [0,1,0]}`; captain, officer, crew, passenger or
  troop. `at` is the middle of a flat marker about 3.3 x 6.6 ft that someone lies on, long side along `look`. It is not
  a bed: draw the bunk as `mesh` parts under it (collision is not needed). Stack bunks at least 2 ft apart. Allow
  about 1 cubic meter of life support per berth. See `examples/crew-ship.json` (also has crates and a floor hatch for a cargo access room).

* `turret`: a gun outside the hull worked from a screen on an interior wall. Needs sensors, and a troop berth to
  staff it. `weapon` is energy, ballistic or launcher. `base` swivels about the vertical through `pivot`; `gun`
  elevates about `gunPivot` and points at the bow (+y); both are given like `mesh` parts. `muzzle` is where shots
  leave and `sight` is the gunner's camera, above the gun. `gunner` is `{"at": seat on the floor, "screen": point on
  a wall, "facing": out of that wall, "width": 3, "height": 2}`. Elevation limits are not enforced, so a low turret's barrels can
  dip into the hull when aimed down; raising it avoids that but looks like a mast. See `examples/turret-ship.json`.

* `decal`: `{"type": "decal", "decal": "shipName", "center": [x,y,z], "facing": [1,0,0], "width": 14, "height": 2.4}`;
  shipName, empireName, empireFlag or captainName. The game fills them in. Put the whole decal on one flat face.
* `lens`: a lamp, `"lens": "nav"`, `"strobe"`, `"beacon"` or `"light"` (exterior floodlight only: it flares as brightly as the headlight, so draw indoor fixtures as pale meshes), with `"color"` and `vertices`/`faces` as a mesh.
* `light`: `{"type": "light", "at": [x,y,z], "color": "#fff1e0", "range": 33}`; add `"aim": [0,1,0]` for a spot. A design holds only one (the headlight).
* `contrail`: `{"type": "contrail", "at": [x,y,z]}`, an exhaust trail source behind a nozzle.
* Paint rooms and hulls with a face's `"paint"`. See `examples/finished-ship.json`.

## Textures

* Top-level `"palette"` replaces texture palette entries of the open design, keyed by a face's `"texture"` number (0-14;
  the palette window numbers them 1-15). An entry is `{"library": "Wall Metal"}` or
  `{"name": "deck", "png": "<base64>"}`, at most 256 x 256. Entries not named are kept. 1 follows the hull material.
* A face's `"paint"` covers its texture when opaque; use `"#aarrggbb"` with partial alpha to tint it.
* A face's `"selfIllumination"` (0 to 1, the designer's Self Illumination finish) keeps it visible without light.
  Downward faces get very little ambient light and look black indoors; about 0.3 suits ceilings and 0.75 lamp
  fixtures. It lights nothing else and has no flare.
* A face with `"fit": true` shows one copy of its texture instead of repeating every 8 ft.
* `"glassTexture"` sets the slot windows take their tint from.
* Import sets the palette separately from the parts, so Undo of the import may leave it changed. See
  `examples/textured-ship.json`.
* `"hullWrap": "long"` lays hull textures in rows that follow each face's lower fore-and-aft edge, so sloped faces
  agree with their neighbours. Without it each face lines its texture up with straight up.
  Faces between two such edges get a whole number of rows: half repeats on hulls, whole ones on room walls.
* A `door` or `hullDoor` may name a `"texture"` slot: one copy of that texture covers each side of the door.

## Walk paths

* Crew follow paths that meet end to end at exactly the same point; they do not join where paths merely come close.
* Every door adds its own path through the doorway. Run each room's paths from those ends: an end within 2 ft of one is
  moved onto it.
* A file with any `walkPath` is rejected unless all paths, door paths included, form one network.
* A straight line within one room void needs no path, so berths and stations only need a path end in sight in the same
  room. Crew beyond the number of stations wait in their quarters.

## Weapons, medical, transporters and troops

* `console`, `deskStation` and `station` also take `"station": "weapon"`, `"medic"`, `"transporter"` or
  `"powerRelay"` (`deskStation` and `station` as well as the helm, navigator and command).
* `weapon`: `"bay"` (energy, ballistic, launcher, deployment, tractorBeam, atmosphereCondenser, particleCollector,
  prospector, siphon or wildcatter), `"emit": [x,y,z]` (outside the hull, where it fires from), `"effect": 1-10`,
  `"volume"` (cubic meters of the bay, taken from the hull like `"systems"`) and an optional `"ref"`. Needs sensors.
  A weapon's service panel is `{"type": "panel", "system": "weapon", "station": "<ref>", ...}`.
* `medic`: `"unit"` (surgery, genetics or cybernetics) and `"patient": {"pose": "lie", "at": [x,y,z], "look":
  [0,1,0]}`; pose lie, sit or stand. When lying, `at` is on the bed top and `look` points toward the head.
* `transporter`: `"carries"` (personnel or vehicle), `"pads": [[x,y,z], ...]` and `"effect": 1-10`. One per room void.
* `troopPost`: `{"type": "troopPost", "at": [x,y,z], "look": [0,1,0], "stance": "stand"}` (or sit).
* `podBay`: `{"type": "podBay", "at": [x,y,z], "look": [0,1,0]}`, about 16.4 ft square, inside a room void. The game
  does not use pod bays yet.
* A face's `"effect"` marks it to animate with a system: weapon1-weapon10 (a weapon station's `"effect"` number),
  transporterPad1-transporterPad10, ftl1-ftl4, lifeSupport, maneuverDrive, powerPlant, sensor, shield, capacitor or
  hullFtl.

See `examples/stage1-stations-ship.json`, a plain box ship for testing these.

## Moving between decks, barriers and hull voids

These are `parts` entries. Rooms they refer to by `ref`, and doors referred to by `ref`, must be listed first.
Walk paths still have to reach each entrance: the whole network must connect.

### turboLift

`{"type": "turboLift", "car": {...}, "void": {...}, "door": {"min", "max"}, "stops": [...]}`

* `car` is a room shape and `void` its room void (a box as `vertices` and `faces`), drawn at one position.
* `door` is the doorway box at that position, passing through the car wall and the landing wall.
* `stops` (2 to 16): `{"name": "Deck 1", "offset": [0,0,0], "landing": "Engineering", "ref": "optional"}`. `offset`
  moves the car from where it was drawn. The landing floor must be level with the bottom of the door box there.
* Landing doors, door passages and their walk paths are made automatically. Each passage path ends inside the car,
  so run a walk path in each landing room to the outer end: 3 ft beyond the middle of the doorway, 1.64 ft up.

### stairs

`{"type": "stairs", "from": [x,y,z], "to": [x,y,z], "width": 5.4, "stepHeight": 0.75}`

Draw the stairwell as a room whose void floor slopes from `from` to `to`; people walk on that smooth slope. The
`stairs` entry adds the visible treads and risers (one thin strip, to save faces) and the walk path up the flight. A stairwell may have a door at each landing.
See `examples/stage2-stairs-only-ship.json`.

### hatch and ladder

* `{"type": "hatch", "ref": "h", "walls": [below, above], "min", "max"}`: a door lying flat through the ceiling of
  one room and the floor of the next. It is manual unless `"automatic": true`. `"switches": [above, below]` places the
  spot a player clicks on each deck (put it on a nearby wall and mark it with a small `mesh`). `"texture"` names a
  palette slot; give it a hatch picture so it is obvious in the floor (see `examples/stage2-ladder-only-ship.json`).
* `{"type": "ladder", "bottom", "top", "facing": [0,-1,0], "hatch": "h", "crew": false}`: `bottom` and `top` are points **on** the
  lower and upper floors. The ladder path is made from 3.5 ft above the first to 4.5 ft above the second, where
  crew can step off clear of the hatch; walk paths drawn to those spots (at any height up to the path end) are led
  to the ends. The ladder is made in several pieces, so that crew bumped off it take hold again. Only the pieces from
  just under the upper deck are linked to the hatch: players can start up from below, and need the hatch open to
  climb through or to start down. Stand it against a
  wall, clear of doors, about 1.7 ft out from the rungs. Rungs and rails are ordinary `mesh` parts; end them below
  the hatch so it closes cleanly. Make the hatch about 6.5 ft square, as on the stock Atlantis, and lead a walk
  path straight off the top to a spot just past the hatch edge.
* **A ladder is not a crew route unless `"crew": true`**, because crew often hang up on them. Without
  it, draw a walk path to the foot only, give every deck crew need stairs or a lift, and end an upper-deck walk path
  a few feet short of the ladder top so crew nearby head for that. A crew member right at the ladder may still go
  down it. With `"crew": true`, walk paths are led to both ends.

### barrier

`{"type": "barrier", "min", "max"}` (or `vertices` and `faces`), with optional `opacity` (0.25), `color`, and
`door` (a door `ref`) with `when` `open` or `closed`. A see-through surface that stops people.

### hullVoid

`{"type": "hullVoid", "min", "max"}` (or `vertices` and `faces`), with optional `door` and `when`. Cancels collision
with solid geometry inside it: use it for openings, and over decorative detail on the outside of the hull that
people should not snag on. Where a smooth surface is still wanted there, add a barrier.

Caution: in `main`, a barrier linked to a door does not keep its link state correctly through save and load. See
`build-notes.md` before relying on one to block a doorway.
