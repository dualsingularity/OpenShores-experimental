// AI assistance: the "Import AI Changes" designer command.
#include "auaiimportcommand.h"
//
#include "auaidesigner.h"
#include "auaiedit.h"
#include "auaiimport.h"
#include "auapp.h"
#include "audesignerview.h"
#include "auscreport.h"
#include "auscdesign.h"
#include "auscparts.h"
#include "dadesigner.h"
#include "daperson.h"
#include <QFile>
#include <QFileDialog>
#include <QMessageBox>
#include <QPointer>
#include <QRegularExpression>
#include <QTimer>
#include <algorithm>

namespace
{
	// A private copy of the design as the view currently has it, or 0 if no spacecraft design is open.
	AuScDesign* CopyDesign(AuDesignerView* view, AuId* viewerId = 0)
	{
		AuScDesign* copy = 0;
		DaPerson* person;
		view->LockSceneAtom(&person);
		if(person)
		{
			if(viewerId)
				*viewerId = person->Id();
			DaDesigner* designer = person->FindParentDesignerInEnv();
			if(designer)
			{
				const AuScDesign* design = dynamic_cast<const AuScDesign*>(designer->LockDesignForRead());
				if(design)
					copy = new AuScDesign(*design);
				designer->UnlockDesign();
			}
		}
		view->UnlockSceneAtom();
		return copy;
	}

	// Each part's id, kind and extents, to tell whether the view's copy has caught up.
	QString Outline(const AuScDesign& design)
	{
		QList<quint16> ids = design.Parts().keys();
		std::sort(ids.begin(), ids.end());
		QString text;
		foreach(quint16 id, ids)
		{
			const AuScPart* part = design.Parts().value(id);
			AuPoint min, max;
			if(!part->ModelExtents(min, max))
				min = max = AuPoint(0, 0, 0);
			text += QString("%1:%2:%3,%4,%5,%6,%7,%8;").arg(id).arg(int(part->Type())).arg(min.x, 0, 'f', 2)
					.arg(min.y, 0, 'f', 2).arg(min.z, 0, 'f', 2).arg(max.x, 0, 'f', 2).arg(max.y, 0, 'f', 2)
					.arg(max.z, 0, 'f', 2);
		}
		return text;
	}

	// The designer's errors and warnings about a design.
	QStringList Problems(AuScDesign& design)
	{
		design.RefreshObstructionsCache();
		AuScReport report;
		design.ReportDesign(report);
		QStringList messages;
		report.OkToManufacture(messages, &design);
		// Only errors and warnings; the report also carries notes, such as the blueprint size, that always change.
		QStringList problems;
		const QRegularExpression markup("<[^>]*>");
		foreach(QString message, messages)
		{
			message.remove(markup);
			if(message.startsWith("Error") || message.startsWith("Warning"))
				problems.append(message);
		}
		return problems;
	}

	// Adds 'parts' to a private copy, as the designer will.
	void AddToCopy(const AuScParts& parts, AuScDesign& copy)
	{
		AuScParts added;
		QHash<quint16, quint16> newIds;
		for(AuScParts::const_iterator pi = parts.cbegin(); pi != parts.cend(); ++pi)
		{
			const quint16 unique = (*pi)->IsOnePerDesign() ? copy.FindPart((*pi)->Type()) : 0;
			if(unique)
				copy.PartUpdate(unique, **pi, added);
			else
				newIds.insert(pi.key(), copy.PartAdd(**pi, added));
		}
		copy.FixPartAssociations(newIds);
	}

	// Asks before existing parts are altered.
	bool Confirm(QWidget* parent, const QString& title, const AuAiEdit::AuAiChangeSet& edit, int added, const QStringList& problems)
	{
		QStringList lines = edit.m_Summary.mid(0, 12);
		if(edit.m_Summary.size() > lines.size())
			lines << QObject::tr("... and %1 more changes (see Show Details)").arg(edit.m_Summary.size() - lines.size());
		if(added)
			lines << QObject::tr("Add %1 new parts").arg(added);
		QMessageBox box(QMessageBox::Question, title, lines.join("\n"), QMessageBox::Yes | QMessageBox::No, parent);
		box.setTextFormat(Qt::PlainText);
		QStringList notes = edit.m_Warnings;
		if(!problems.isEmpty())
			notes << QObject::tr("The designer would newly report: ") + problems.join(" ");
		notes << QObject::tr("One Undo reverses the part changes, but not system volumes or textures.");
		box.setInformativeText(notes.join("\n\n") + "\n\n" + QObject::tr("Apply these changes?"));
		box.setDetailedText(edit.m_Summary.join("\n"));
		box.setDefaultButton(QMessageBox::No);
		return box.exec() == QMessageBox::Yes;
	}

	// The view's copy of the design catches up with added parts a moment later, and only then are the part ids the
	// real ones, which the FTL drive volume depends on. So wait for the parts, then set the design properties.
	void ApplyWhenAdded(AuDesignerView* view, const QHash<QString, quint32>& systems, const QString& expected,
			const QString& title, int triesLeft)
	{
		QPointer<AuDesignerView> guard(view);
		QTimer::singleShot(200, view, [=]()
		{
			if(!guard)
				return;
			AuScDesign* copy = CopyDesign(guard);
			if(!copy)
				return;
			const bool ready = Outline(*copy) == expected;
			if(!ready && triesLeft > 0)
				ApplyWhenAdded(guard, systems, expected, title, triesLeft - 1);
			else
			{
				QString error = QObject::tr("The part changes did not appear in time.");
				if(ready && AuAiImport::ApplySystems(systems, *copy, error))
					auApp->DesignerSetProperties(*copy);		// Set the way the properties dialog sets them.
				else
					QMessageBox::warning(guard, title,
							error + QObject::tr(" The parts were imported, but no design properties were set."));
			}
			delete copy;
		});
	}
}

void AuAiExport::RunImportCommand(AuDesignerView* view)
{
	if(!view)
		return;
	const QString title = QObject::tr("Import AI Changes");

	// Offline only for now.
	if(!auApp->IsSingleUserDesignerMode())
	{
		QMessageBox::warning(view, title, QObject::tr("AI import is only available in the offline designer."));
		return;
	}

	const QString fileName = QFileDialog::getOpenFileName(view, title, QString(),
			QObject::tr("JSON Files (*.json);;All Files (*.*)"));
	if(fileName.isEmpty())
		return;
	QFile file(fileName);
	if(!file.open(QIODevice::ReadOnly))
	{
		QMessageBox::warning(view, title, QObject::tr("The file could not be opened."));
		return;
	}

	const QByteArray json = file.read(5 * 1024 * 1024);
	AuId viewerId;
	AuScDesign* copy = CopyDesign(view, &viewerId);
	if(!copy)
	{
		QMessageBox::warning(view, title, QObject::tr("Open a spacecraft design first."));
		return;
	}

	// Changes to existing parts are read first, so that new parts are read against the design they leave.
	QString error;
	AuAiEdit::AuAiChangeSet edit;
	const bool changing = AuAiEdit::UsesExisting(json);
	QStringList problemsBefore;
	if(changing)
	{
		AuScDesign original(*copy);
		problemsBefore = Problems(original);
		if(!AuAiEdit::Read(json, *copy, viewerId, edit, error))
		{
			QMessageBox::warning(view, title, error + QObject::tr(" Nothing was changed."));
			delete copy;
			return;
		}
		AuAiEdit::Apply(edit, *copy);
	}

	AuScParts parts, altered;
	QHash<QString, quint32> systems;
	QHash<int, AuDesignTex> palette;
	if(!AuAiImport::FromJson(json, parts, error, &systems, &palette, changing ? &copy->Parts() : 0, &edit.m_Refs, &altered))
	{
		QMessageBox::warning(view, title, error);
		delete copy;
		return;
	}

	// Walls that openings were cut into replace their old versions, on the copy as in the designer.
	if(!altered.isEmpty())
	{
		AuAiEdit::AuAiChangeSet cuts;
		cuts.m_Changed = altered;
		AuAiEdit::Apply(cuts, *copy);
		AuAiEdit::AddCuts(altered, *copy, edit);
	}

	// Try everything on the copy first, so that nothing is imported if the design properties cannot be applied.
	AddToCopy(parts, *copy);
	const QString expected = Outline(*copy);
	if(!systems.isEmpty() && !AuAiImport::ApplySystems(systems, *copy, error))
	{
		QMessageBox::warning(view, title, error + QObject::tr(" Nothing was imported."));
		delete copy;
		return;
	}
	// The palette entries the file names replace those of the design; the others are kept.
	AuDesignTex texturePalette[SCTEXI_Count];
	copy->TexturePalette(texturePalette);
	for(QHash<int, AuDesignTex>::const_iterator ti = palette.constBegin(); ti != palette.constEnd(); ++ti)
		texturePalette[ti.key()] = ti.value();

	if(changing)
	{
		QStringList problems = Problems(*copy);
		foreach(const QString& known, problemsBefore)
			problems.removeOne(known);
		if(!Confirm(view, title, edit, parts.count(), problems))
		{
			delete copy;
			return;
		}
	}
	delete copy;

	if(!palette.isEmpty())
		auApp->DesignerSetTexturePalette(texturePalette);

	// One call, so that one Undo reverses all the part changes. Undo does not cover design properties.
	// (Even plain additions go this way: after the designer's own AddParts, Redo loses the links between new parts.)
	AuAiDesigner::Apply(edit.m_Changed, edit.m_Deleted, parts);

	if(!systems.isEmpty())
		ApplyWhenAdded(view, systems, expected, title, 50);
}
