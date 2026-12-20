// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_MENUHANDLE_H
#define CHIAKI_MENUHANDLE_H

#include <QPointF>
#include <QRectF>

// The button for a mouse that opens the stream menu. It shows while the pointer is at the top edge, and a
// press that starts on it is kept from the game until it ends.
class MenuHandle
{
	public:
		static constexpr qreal edge = 4;

		// Empty while it isn't shown
		void SetArea(const QRectF &shown) { area = shown; }
		const QRectF &Area() const { return area; }

		// True while the handle should be shown. A button held down belongs to a drag of the game's.
		bool Wanted(QPointF at, bool held) const { return !held && (at.y() <= edge || area.contains(at)); }
		// These say whether the event is the handle's and not the game's
		bool Press(QPointF at) { return pressed = area.contains(at); }
		bool Move() const { return pressed; }
		// Opens the menu when it lets go where it was pressed
		bool Release(QPointF at, bool &opens)
		{
			const bool mine = pressed;
			opens = mine && area.contains(at);
			pressed = false;
			return mine;
		}
		void Forget() { pressed = false; }

	private:
		QRectF area;
		bool pressed = false;
};

#endif // CHIAKI_MENUHANDLE_H
