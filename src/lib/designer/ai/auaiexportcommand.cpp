// AI assistance: the "Export for AI" designer command.
#include "auaiexportcommand.h"
//
#include "auaiexport.h"
#include "audesignerview.h"
#include "auscdesign.h"
#include "dadesigner.h"
#include "daperson.h"
#include <QFile>
#include <QFileDialog>
#include <QMessageBox>

void AuAiExport::RunCommand(AuDesignerView* view)
{
	if(!view)
		return;
	const QString title = QObject::tr("Export for AI");
	const QString fileName = QFileDialog::getSaveFileName(view, title, "design.json",
			QObject::tr("JSON Files (*.json);;All Files (*.*)"));
	if(fileName.isEmpty())
		return;

	QByteArray json;
	DaPerson* person;
	view->LockSceneAtom(&person);
	if(person)
	{
		DaDesigner* designer = person->FindParentDesignerInEnv();
		if(designer)
		{
			const AuScDesign* design = dynamic_cast<const AuScDesign*>(designer->LockDesignForRead());
			if(design)
				json = ToJson(*design, person->Id());
			designer->UnlockDesign();
		}
	}
	view->UnlockSceneAtom();

	if(json.isEmpty())
	{
		QMessageBox::warning(view, title, QObject::tr("Open a spacecraft design first."));
		return;
	}

	QFile file(fileName);
	if(!file.open(QIODevice::WriteOnly) || file.write(json) != json.size())
		QMessageBox::warning(view, title, QObject::tr("The file could not be written."));
}
