// AI assistance: its entries in the designer's File menu.
#ifndef AUAIMENU_H
#define AUAIMENU_H

class AuDesignerView;
class QMenu;

namespace AuAiMenu
{
	void Add(QMenu* fileMenu, AuDesignerView* view);
}

#endif
