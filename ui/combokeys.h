#pragma once

#include <QObject>

/* Pop-up menus (QComboBox) that change only when a choice is made in the
 * open menu, as a Mac's pop-up menus do. Qt's own change the setting at
 * once when a closed one has the focus and an arrow key or a letter is
 * pressed, or the mouse wheel turns over it -- and here each choice takes
 * effect right away (the mode, what a program may reach). So on a closed
 * pop-up menu the arrow keys open it, letters do nothing, and the wheel
 * scrolls the list it sits in. Installed on the application. */
class ComboKeys : public QObject {
public:
	using QObject::QObject;

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;
};
