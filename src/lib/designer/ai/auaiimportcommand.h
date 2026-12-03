// AI assistance: the "Import AI Changes" designer command.
#ifndef AUAIIMPORTCOMMAND_H
#define AUAIIMPORTCOMMAND_H

class AuDesignerView;

namespace AuAiExport
{
	// Asks for a file and adds the parts it describes to the design open in 'view'.
	void RunImportCommand(AuDesignerView* view);
}

#endif
