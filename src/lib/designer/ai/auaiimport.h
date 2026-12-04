// AI assistance: reads a JSON file describing new parts.
#ifndef AUAIIMPORT_H
#define AUAIIMPORT_H

#include <QStringList>
#include <QByteArray>
#include <QHash>
#include <QString>

class AuDesignTex;
class AuScDesign;
class AuScParts;

namespace AuAiImport
{
	// Builds the parts described by 'json' into 'parts', which should be empty.
	// Returns false and describes the first problem in 'error' if anything is wrong; no part should be used then.
	// If 'systems' is given it receives the file's "systems" volumes, and the file may then have no parts.
	bool FromJson(const QByteArray& json, AuScParts& parts, QString& error, QHash<QString, quint32>* systems = 0,
			QHash<int, AuDesignTex>* palette = 0, const AuScParts* existing = 0,
			const QHash<QString, quint16>* refs = 0, AuScParts* altered = 0);
	// "palette" receives the texture palette entries the file sets, by face "texture" number.
	// A file with "changes" or "refs" needs "existing", the design's parts as they will be after any changes. New parts
	// are then checked against them, new walk paths must join the paths already there, and the file may add no parts.
	// "refs" names existing parts for the new ones to use; "altered" receives the new versions of existing walls that
	// openings were cut into.

	// Sets the system volumes read by FromJson on 'design', which should already contain the imported parts.
	// Volumes not named are kept, and unallocated hull volume goes to skeleton, as in the design properties dialog.
	// Returns false and describes the problem in 'error', leaving the volumes alone, if they do not fit in the hull.
	bool ApplySystems(const QHash<QString, quint32>& systems, AuScDesign& design, QString& error);

	// Surface effect names, in SURFACE_EFFECT order from EFF_FTLDrive1.
	QStringList EffectNames();
}

#endif
