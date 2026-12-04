// AI assistance: its entries in the designer's File menu.
#include "auaimenu.h"
//
#include "auaiexportcommand.h"
#include "auaiimportcommand.h"
#include "audesignerview.h"
#include <QAction>
#include <QMenu>

void AuAiMenu::Add(QMenu* fileMenu, AuDesignerView* view)
{
	QAction* exportAi = fileMenu->addAction(QIcon(":data/ScMesh.png"),
			QObject::tr("Export for A&I..."));
	QObject::connect(exportAi, &QAction::triggered, view, [view]() { AuAiExport::RunCommand(view); });
	QAction* importAi = fileMenu->addAction(QIcon(":data/ScMesh.png"),
			QObject::tr("I&mport AI Changes..."));
	QObject::connect(importAi, &QAction::triggered, view, [view]() { AuAiExport::RunImportCommand(view); });
}
