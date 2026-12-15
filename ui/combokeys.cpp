#include "combokeys.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QCoreApplication>
#include <QKeyEvent>
#include <QWheelEvent>

bool ComboKeys::eventFilter(QObject *watched, QEvent *event) {
	if (event->type() != QEvent::KeyPress && event->type() != QEvent::Wheel) {
		return false;
	}
	auto *combo = qobject_cast<QComboBox *>(watched);
	if (!combo || combo->isEditable() || (combo->view() && combo->view()->isVisible())) {
		return false;
	}
	if (event->type() == QEvent::Wheel) {
		/* To the list it sits in (a list's viewport scrolls), not to
		 * the setting. */
		auto *wheel = static_cast<QWheelEvent *>(event);
		if (QWidget *parent = combo->parentWidget()) {
			QWheelEvent passed(combo->mapTo(parent, wheel->position()), wheel->globalPosition(),
				wheel->pixelDelta(), wheel->angleDelta(), wheel->buttons(), wheel->modifiers(),
				wheel->phase(), wheel->inverted(), wheel->source());
			QCoreApplication::sendEvent(parent, &passed);
		}
		return true;
	}
	auto *key = static_cast<QKeyEvent *>(event);
	switch (key->key()) {
	case Qt::Key_Up:
	case Qt::Key_Down:
	case Qt::Key_PageUp:
	case Qt::Key_PageDown:
	case Qt::Key_Home:
	case Qt::Key_End:
		combo->showPopup();
		return true;
	default:
		break;
	}
	/* Typing a letter would pick the item starting with it. */
	if (!(key->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) &&
			!key->text().isEmpty() && key->text().at(0).isPrint() && key->key() != Qt::Key_Space) {
		return true;
	}
	return false;
}
