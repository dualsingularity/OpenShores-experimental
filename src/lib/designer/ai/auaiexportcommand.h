// AI assistance: the "Export for AI" designer command.
#ifndef AUAIEXPORTCOMMAND_H
#define AUAIEXPORTCOMMAND_H

class AuDesignerView;

namespace AuAiExport
{
	// Asks for a file name and writes the design open in 'view' to it.
	void RunCommand(AuDesignerView* view);
}

#endif
