// AI assistance: the one place that reaches into the designer's private state. See docs/ai/core-edits.md.
#ifndef AUAIDESIGNER_H
#define AUAIDESIGNER_H

#include <QList>

class AuScParts;

class AuAiDesigner
{
public:
	// In the offline designer, swaps in new versions of the parts in "changed" (by id), deletes "deleted" and adds
	// "added", all as one undo step.
	static void Apply(const AuScParts& changed, const QList<quint16>& deleted, const AuScParts& added);

	// The same, on a given designer.
	static void Apply(class DaDesigner& designer, const class AuId& architectId, const AuScParts& changed,
			const QList<quint16>& deleted, const AuScParts& added);
};

#endif
