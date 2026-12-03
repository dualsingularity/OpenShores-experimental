// AI assistance: where to put someone aboard a ship that has no helm yet.
#ifndef AUAISTART_H
#define AUAISTART_H

#include "aupoint.h"

class AuScParts;

namespace AuAiStart
{
	// Returns the helm's operator location. With no helm, returns a point just above the floor in the middle of the
	// largest room void; with no room void either, the origin.
	AuPoint StartLocation(const AuScParts& parts);
}

#endif
