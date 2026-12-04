# Station placement

Where stations sensibly go. These are conventions seen on the Rio Grande and the 11 bundled spacecraft and pirate
ships, **not rules the designer enforces**. A user's own layout always comes first.

## The bridge

A bridge can be practically anywhere in the hull: front, top, bottom, or buried in the middle like a CIC. **It
always faces forward** (+y in designer coordinates). Do not choose its position by "nearest the bow", and do not
turn it to suit the room's shape. The reference ships mostly happen to put it toward the front.

If the user has not said where the bridge goes, propose a spot or ask. For a helm, use `"look": [0, 1, 0]`.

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

Only `helm`. It checks that the operator is inside a room void at the right height. It does **not** check that the room
is sensible or that the screen is clear of walls and furniture.
