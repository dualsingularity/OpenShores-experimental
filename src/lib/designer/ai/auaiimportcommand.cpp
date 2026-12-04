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
	if(!AuAiImport::FromJson(file.read(5 * 1024 * 1024), parts, error, &systems))
	{
		QMessageBox::warning(view, title, error);
		return;
	}

	// A private copy of the open design. The view's copy only catches up with changes later, so system volumes are
	// worked out on this one, with the new parts added to it here, before anything is sent to the designer.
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
	if(!copy)
	{
		QMessageBox::warning(view, title, QObject::tr("Open a spacecraft design first."));
		return;
	}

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

	// One call, so that one Undo removes all the imported parts.
	auApp->DesignerAddParts(parts);

	// System volumes are design properties, set the way the properties dialog sets them. Undo does not cover them.
	if(!systems.isEmpty())
		auApp->DesignerSetProperties(*copy);
	delete copy;
}
