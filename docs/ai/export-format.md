# Export for AI: file format (version 2)

**File → Export for AI** writes the open design as JSON for an AI to read. It changes nothing in the design, and it
is **not** an import file. Units are feet; +x is left, +y front, +z up. Refresh obstructions first for a current hull
volume.

Custom palette pictures are embedded, so anyone given the file gets them too. A part sealed by another architect
appears only as `{"id", "sealed": true}`; ship totals in `volumes` and `performance` still count it.

## Ship

| Field | Meaning |
|---|---|
| `name`, `state` | Design name and state number |
| `structure` | hull, starship, spaceship (a spacecraft without FTL) or station |
| `landingOrientation`, `streamline` | As the designer words them |
| `extents` | `min` and `max` of the design |
| `volumes` | Cubic meters for each system; `skeleton` is unallocated framework |
| `performance` | The designer's figures: mass, acceleration, power, capacitor, fuel days, framework, FTL needs, shield strength, errors and warnings |
| `textures` | By palette slot (a face's `texture`): `library` name, or `width`, `height`, base64 `png`. Slots not listed show the hull material's standard texture |

## Parts

Every part has `id`, `type` (name), `typeId`, `name`, `group`, `omitted`, and `min`/`max` where it has extents. Fields
below appear only where they apply.

| Field | Meaning |
|---|---|
| `vertices`, `faces` | Shared points; each face has `v` (point numbers), `uv` (texture position of each), `texture`, and optionally `paint`, `opacity`, `selfIllumination`, `effect` (names as in import) |
| `gravity`, `up` | Room voids |
| `associatedPart`, `associatedState`, `associatedStateName` | A link to another part, such as a hull void to a door's Open state |
| `at`, `forward`, `up` | Where a floor or wall marker (console, berth, spot, camera and so on) stands and faces |
| `operator` | Stations and consoles: `at`, `facing`, and for desk stations `position` |
| `module` | Installed module |
| `servesSystem` | Service panels |
| `ftlDriveVolume` | The engineer position that owns an FTL drive |
| `bayVolume` | Weapon and similar bays. Energy bays add `beams`, `bundleDamage` [low, high] and `consecutiveFullShots` from this ship's capacitor |
| `emitPoint`, `pads` | Fire control emit point, transporter pads |
| `turret` | Pivots, axes, limits, muzzle and sight |
| `vehiclePark`, `vehicleExit` | Launchers |
| `terminatingEnd`, `direction` | Recovery systems: all that the game uses of the strip |
| `vehicle`, `item`, `switch` | Vehicle and item spots |
| `light` | `color`; bulbs add `at`, falloffs, `spot`, and for spots `direction` and cone cosines |
| `segments`, `joins` | Walk and ladder paths: each segment's `from` and `to` (`ladder`, `lift` and stops where used), and the ids of paths sharing an end point |
| `door` | `automatic`, `hullDoor`, `turboLiftDoor`, `initiallyLocked`, remote door kinds |
| `currentState`, `states` | Doors, lifts, landing gear, turrets: `faces` show the current state; each state lists its extents, if it has faces |
* A turbo lift also lists `stops` (`name`, and the car's `offset` from where it was drawn) and `atStop`; a landing door's
  `door.stop` names its stop.
