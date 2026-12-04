# Build notes: barriers and other extras

Things a particular ship may need beyond what the importer creates. The importer does **not** create barriers; add them
by hand in the designer for now.

## Barriers

Barriers are invisible in the finished ship. In `main` they do two jobs: they block movement through their faces, and
their faces can act as the floor under a character.

| Situation | What to consider |
|---|---|
| A character snags on a door sill (imported doors have a 0.2 ft sill) | A low ramp barrier on each side of the sill |
| A hull door with a gap between the room floor and the outside | A barrier floor or ramp through the doorway |
| Raised platforms, steps, or floors of different heights | A barrier ramp or platform surface |
| Characters can walk into consoles, furniture, pillars or railings inside a room void | A full-height barrier around the object |
| A visible floor or wall that does not line up with the bottom or sides of the room void | Move the void first; use a barrier if the shape cannot be a void |

The two-room and hull door examples have been reported passable without barriers (Windows, `main`). That does not cover
other floor heights, wall gaps or door shapes.

### Reference: the Rio Grande

* Each hull door has two low barriers at the sill: one just inside, rising from just below the floor to sill height,
  and one under the doorway itself.
* Taller barriers (floor to about 6.5 ft above it) stand on their own in the cockpit and aft rooms.
* A low barrier sits on the floor in the transporter room.

### Reference: bundled spacecraft

The blueprints in `resources/runtime/client/Blueprints` (`Spacecraft` and `Pirates`) are useful references. Of the 11
checked, only the Atlantis has barriers (three, none linked to a part). Most ships manage without them.

### Caution: barriers linked to a door state

From reading `main`, a barrier's linked state does not survive saving and loading: `AuScBarrier` writes a flag bit into
the same byte as the state and does not remove it when reading, so "Open" (10) comes back as 74. The Rio Grande export
shows 74 on its hull door barriers.

* Expect a linked barrier's **blocking** not to follow the door after a reload.
* The **floor** behaviour does not check the link, so sill ramps still work as floors.
* Do not rely on a linked barrier to block a doorway. This has not been tested in game, and we have not changed it,
  to keep behaviour the same as `main`.

## Other things to check per build

* **Door animation:** an imported door's open state is empty, so the door disappears when open.
* **Windows:** an imported window is a flat pane filling a box-shaped cut. Domes and other shaped canopies, like the
  Atlantis domes, are not covered.
* **Cutting by hand:** in `main`, a jig cut leaves linings unmapped and can smear the pieces around the opening.
  Unwrap those faces again in the designer. The importer does this for its own cuts.
* **Existing walls:** doors and windows can only be cut into rooms and hulls that are in the same import file.
* **Taller or wider doors:** the box in the file sets the size. Keep it below the ceiling and within both walls.
* **NPC walk paths:** needed for NPCs only; path ends must meet to connect.
* **Helm:** imported as a swivel `console`. Without one, preview starts at the design origin.
* **Other stations and systems:** not imported yet. Add them and allocate hull volume in the designer.

## Finishing details to revisit

* **Desk station screens float slightly** off their furniture: about 0.08 ft on `deskStation` (as on the sample it was
  measured from) and 0.05 ft in `examples/custom-desk.json`. Both work. On a `station`, put the screen closer to the
  surface to reduce the gap, leaving enough to avoid flicker.

* **Ship systems:** volumes and maneuver drive, power plant, capacitor and life support panels import. A level 1
  warp FTL drive imports with its engineer console and panel. Sensors and shields need their stations first.
