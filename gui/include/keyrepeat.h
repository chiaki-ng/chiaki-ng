// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#pragma once

#include <Qt>

// Whether a controller's button sends its key again while it is held. Only what moves does: the others
// would answer the next question as well.
constexpr bool KeyRepeats(Qt::Key key)
{
	switch(key)
	{
		case Qt::Key_Up:
		case Qt::Key_Down:
		case Qt::Key_Left:
		case Qt::Key_Right:
		case Qt::Key_PageUp:
		case Qt::Key_PageDown:
			return true;
		default:
			return false;
	}
}
