# Station placement

Where stations sensibly go. These are conventions seen on the Rio Grande and the 11 bundled spacecraft and pirate
ships, **not rules the designer enforces**. A user's own layout always comes first.

## The bridge

A bridge can be practically anywhere in the hull: front, top, bottom, or buried in the middle like a CIC. **It
always faces forward** (+y in designer coordinates). Do not choose its position by "nearest the bow", and do not
turn it to suit the room's shape. The reference ships mostly happen to put it toward the front.

If the user has not said where the bridge goes, propose a spot or ask. For a helm, use `"look": [0, 1, 0]`.

## Two kinds of station

* **Swivel console** (with its own chair): can simply stand on the floor.
* **Desk station** (a screen and operator position): needs a desk mesh designed for it, with the screen aligned to
  the desk. Design the desk to the user's wishes (shape, size, colors); what matters is the layout: seat on the floor,
  screen ahead of it and lying on the furniture. Ready-made desks and the user's own samples are not templates to copy. Placed alone it is only a small panel floating in the air.

## Guidance for an agent

| Room | What usually goes there |
|---|---|
| Bridge, CIC or cockpit, anywhere in the hull | Helm, navigator, sensor and command stations or consoles; fire control; shield station on the largest ship |
| Engine room, toward the rear | Service panels: power plant, capacitor, maneuver drive, FTL drive, life support, sensor, shield, weapon; engineer station; power relay console |
| Captain's cabin | Captain berth; designer station on some ships |
| Crew, officer and troop quarters or cabins | Matching berths |
| Staterooms | Passenger berths |
| Sick bay | Medic station |
| Transporter room | Transporter console or station |

* **Helm:** in the bridge or cockpit, wherever that is, always facing forward, with clear space for its screen.
* **Engineer:** an engineer *console* often sits on the bridge; an engineer *station* is often in the engine room.
  A large ship can have both.
* **Service panels:** keep them together, with room to stand in front of each and a clear way to reach them.

## Small ships

Not every ship has separate rooms. The basic designs put nearly everything in one "Bridge" room: helm and consoles
toward the front, berths and service panels toward the back. Scout and Turbo also keep berths on the bridge.

## Exceptions on large ships

The Atlantis spreads panels around: life support and shield in a service corridor, weapon in a weapon service
corridor, and the sensor panel in a forward "Gravity Well". It also has transporter rooms at both ends.

## Before placing a station

1. Identify the room by its group name or the user's description.
2. If no suitable room exists, say so and propose one (or a corner of an existing room). Do not silently put an
   engine room panel on the bridge of a ship that has an engine room.
3. Check that the operator stands inside a room void, clear of doors, doorways and other stations.

## What the importer can do today

Swivel consoles, desk stations on furniture of any design (`station`) a ready-made desk (`deskStation`) and four service panels (`panel`) for `helm`, `navigator` and
`command`. It checks that the console stands on a room floor, inside the
room, without overlapping another console, and that a helm faces forward. It does **not** check that the room is
sensible, or for clearance from doors or furniture.
