// AI assistance: writes a readable (JSON) description of a spacecraft design.
#ifndef AUAIEXPORT_H
#define AUAIEXPORT_H

#include "auid.h"
#include <QByteArray>

class AuScDesign;

namespace AuAiExport
{
	// Returns the design as JSON. Parts sealed by an architect other than 'viewerId' are listed
	// as sealed, without their name or geometry.
	QByteArray ToJson(const AuScDesign& design, const AuId& viewerId);
}

#endif
