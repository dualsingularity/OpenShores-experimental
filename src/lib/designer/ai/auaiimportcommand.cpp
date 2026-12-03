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
	if(!AuAiImport::FromJson(file.read(5 * 1024 * 1024), parts, error))
	{
		QMessageBox::warning(view, title, error);
		return;
	}

	bool haveDesign = false;
	DaPerson* person;
	view->LockSceneAtom(&person);
	if(person)
	{
		DaDesigner* designer = person->FindParentDesignerInEnv();
		if(designer)
		{
			haveDesign = dynamic_cast<const AuScDesign*>(designer->LockDesignForRead()) != 0;
			designer->UnlockDesign();
		}
	}
	view->UnlockSceneAtom();
	if(!haveDesign)
	{
		QMessageBox::warning(view, title, QObject::tr("Open a spacecraft design first."));
		return;
	}

	// One call, so that one Undo removes everything imported.
	auApp->DesignerAddParts(parts);
}
