// AI assistance: the "Import AI Changes" designer command.
#include "auaiimportcommand.h"
//
#include "auaiimport.h"
#include "auapp.h"
#include "audesignerview.h"
#include "auscdesign.h"
#include "auscparts.h"
#include "dadesigner.h"
#include "daperson.h"
#include <QFile>
#include <QFileDialog>
#include <QMessageBox>
#include <QPointer>
#include <QTimer>

namespace
{
	// A private copy of the design as the view currently has it, or 0 if no spacecraft design is open.
	AuScDesign* CopyDesign(AuDesignerView* view)
	{
		AuScDesign* copy = 0;
		DaPerson* person;
		view->LockSceneAtom(&person);
		if(person)
		{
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

	// The view's copy of the design catches up with added parts a moment later, and only then are the part ids the
	// real ones, which the FTL drive volume depends on. So wait for the parts, then set the design properties.
	void ApplyWhenAdded(AuDesignerView* view, const QHash<QString, quint32>& systems, int partCount, const QString& title,
			int triesLeft)
	{
		QPointer<AuDesignerView> guard(view);
		QTimer::singleShot(200, view, [=]()
		{
			if(!guard)
				return;
			AuScDesign* copy = CopyDesign(guard);
			if(!copy)
				return;
			if(copy->Parts().count() < partCount && triesLeft > 0)
				ApplyWhenAdded(guard, systems, partCount, title, triesLeft - 1);
			else
			{
				QString error = QObject::tr("The new parts did not appear in time.");
				if(copy->Parts().count() >= partCount && AuAiImport::ApplySystems(systems, *copy, error))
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

	AuScParts parts;
	QString error;
	QHash<QString, quint32> systems;
	QHash<int, AuDesignTex> palette;
	if(!AuAiImport::FromJson(file.read(5 * 1024 * 1024), parts, error, &systems, &palette))
	{
		QMessageBox::warning(view, title, error);
		return;
	}

	AuScDesign* copy = CopyDesign(view);
	if(!copy)
	{
		QMessageBox::warning(view, title, QObject::tr("Open a spacecraft design first."));
		return;
	}
	const int partCount = copy->Parts().count() + parts.count();

	// Try the design properties on the copy first, so that nothing is imported if they cannot be applied.
	if(!systems.isEmpty())
	{
		AuScParts added;
		QHash<quint16, quint16> newIds;
		for(AuScParts::const_iterator pi = parts.cbegin(); pi != parts.cend(); ++pi)
			newIds.insert(pi.key(), copy->PartAdd(**pi, added));
		copy->FixPartAssociations(newIds);
		if(!AuAiImport::ApplySystems(systems, *copy, error))
		{
			QMessageBox::warning(view, title, error + QObject::tr(" Nothing was imported."));
			delete copy;
			return;
		}
	}
	// The palette entries the file names replace those of the design; the others are kept.
	AuDesignTex texturePalette[SCTEXI_Count];
	copy->TexturePalette(texturePalette);
	for(QHash<int, AuDesignTex>::const_iterator ti = palette.constBegin(); ti != palette.constEnd(); ++ti)
		texturePalette[ti.key()] = ti.value();
	delete copy;

	if(!palette.isEmpty())
		auApp->DesignerSetTexturePalette(texturePalette);

	// One call, so that one Undo removes all the imported parts. Undo does not cover design properties.
	auApp->DesignerAddParts(parts);

	if(!systems.isEmpty())
		ApplyWhenAdded(view, systems, partCount, title, 50);
}
