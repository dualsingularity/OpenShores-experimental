// AI assistance: changes to existing parts, listed under "changes" in an AI import file.
#ifndef AUAIEDIT_H
#define AUAIEDIT_H

#include "auid.h"
#include "auscparts.h"
#include <QByteArray>
#include <QList>
#include <QStringList>

class AuScDesign;

namespace AuAiEdit
{
	struct Edit
	{
		AuScParts changed;			// New versions of repainted and moved parts, by part id.
		QList<quint16> deleted;
		QStringList summary;		// One line per operation.
		QStringList warnings;		// Things the changes may leave needing repair.
	};

	// True if 'json' has a "changes" list with anything in it.
	bool HasChanges(const QByteArray& json);

	// Reads "changes" against 'design', which is not altered. Parts sealed by an architect other than 'viewerId'
	// are refused. Returns false and describes the first problem in 'error'; 'edit' should then not be used.
	bool Read(const QByteArray& json, const AuScDesign& design, const AuId& viewerId, Edit& edit, QString& error);

	// Makes the changes on a private copy of a design, to see the result. The designer itself uses
	// DaDesigner::ApplyAiChanges, which can be undone.
	void Apply(const Edit& edit, AuScDesign& design);
}

#endif
