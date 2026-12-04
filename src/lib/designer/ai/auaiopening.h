// AI assistance: filling the holes a removed door or window leaves in the walls.
#ifndef AUAIOPENING_H
#define AUAIOPENING_H

#include "auscparts.h"
#include <QList>
#include <QSet>
#include <QString>

namespace AuAiOpening
{
	// Takes the opening that the door or window 'id' stands in out of the walls of 'parts': its linings are removed and
	// the holes covered with new faces mapped and colored like the wall beside them. Only upright or level rectangular
	// openings in flat walls are handled. 'removed' names every part going away. Altered walls are listed in 'walls' and
	// replaced in 'changed' (new versions by part id, which may already hold some). 'holes' is how many walls must be
	// closed: 1 for a lift's landing door, as the car keeps its opening. Returns false and says why in 'error'.
	bool Fill(quint16 id, const AuScParts& parts, const QSet<quint16>& removed, AuScParts& changed, QList<quint16>& walls,
			QString& error, int holes = 2);

	// True if the fitting 'fitting' lies on a face of 'wall'.
	bool LiesOn(const AuScPart& fitting, const AuScPart& wall);

	// True if every surface of 'before' that the fitting lies flat against is still there in 'after'.
	bool KeepsSupport(const AuScPart& fitting, const AuScPart& before, const AuScPart& after);
}

#endif
