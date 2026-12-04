// AI assistance: applies the changes of an AI import file to the offline designer.
#include "auaidesigner.h"
//
#include "auapp.h"
#include "auclientinterface.h"
#include "auscdesign.h"
#include "auscparts.h"
#include "dadesigner.h"
#include "daperson.h"
#include <QObject>

void AuAiDesigner::Apply(const AuScParts& changed, const QList<quint16>& deleted, const AuScParts& added)
{
	if(!auApp->IsSingleUserMode())
		return;
	AuAtomInterface* atoms = auApp->m_I;
	DaPerson* person = atoms->LockAvatar();
	if(person)
	{
		DaDesigner* designer = person->FindParentDesignerInEnv();
		if(designer)
			Apply(*designer, person->Id(), changed, deleted, added);
	}
	atoms->UnlockAvatar();
}

void AuAiDesigner::Apply(DaDesigner& d, const AuId& archId, const AuScParts& changed, const QList<quint16>& deleted,
		const AuScParts& added)
{
	if(!d.m_Design)
		return;

	// Items are undone in reverse of the order they are made here.
	AuDesignUndoRedoItem uchg(AuDesignUndoRedoItem::Change);
	AuDesignUndoRedoItem udel(AuDesignUndoRedoItem::Delete);
	AuDesignUndoRedoItem uadd(AuDesignUndoRedoItem::Add);
	AuDesignUndoRedoItem uunique(AuDesignUndoRedoItem::Change);

	QHash<quint16, quint16> nuPartIds;
	d.m_EnvLock.lockForWrite();
	for(AuScParts::const_iterator pi = changed.cbegin(); pi != changed.cend(); pi++)
		if(d.m_Design->Parts().contains(pi.key()))
			uchg.Parts().insert(pi.key(), (*pi)->Clone());
	d.m_Design->UndoRedoSwap(uchg.Parts());			// The item now holds the old versions.
	foreach(quint16 partId, deleted)
		d.m_Design->PartDelete(partId, udel.Parts());
	for(AuScParts::const_iterator pi = added.cbegin(); pi != added.cend(); pi++)
	{
		const quint16 existing = (*pi)->IsOnePerDesign() ? d.m_Design->FindPart((*pi)->Type()) : 0;
		if(existing)
			d.m_Design->PartUpdate(existing, **pi, uunique.Parts());
		else
			nuPartIds.insert(pi.key(), d.m_Design->PartAdd(**pi, uadd.Parts()));
	}
	d.m_Design->FixPartAssociations(nuPartIds);
	uadd.Parts().FixPartAssociations(nuPartIds);	// The copies Redo restores need the links too.

	const bool modified = !uchg.Parts().empty() || !udel.Parts().empty() || !uadd.Parts().empty()
			|| !uunique.Parts().empty();
	if(modified)
	{
		AuDesignUndoRedoTransaction& undo = d.StartUndo(archId, QObject::tr("AI Changes"));
		if(!uchg.Parts().empty())
			undo.append(uchg);
		if(!udel.Parts().empty())
			undo.append(udel);
		if(!uadd.Parts().empty())
			undo.append(uadd);
		if(!uunique.Parts().empty())
			undo.append(uunique);
		d.SetPartChangeTimesNoLock(uchg.Parts());
		d.SetPartChangeTimesNoLock(uadd.Parts());
		d.SetPartChangeTimesNoLock(uunique.Parts());
	}
	d.m_EnvLock.unlock();

	if(modified)
		d.SetDesignModified();		// Outside the lock, as in Undo.
}
