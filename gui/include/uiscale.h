// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_UISCALE_H
#define CHIAKI_UISCALE_H

#include <QQuickItem>
#include <QQuickWindow>
#include <QSize>

#include <algorithm>

// How much larger the app's screens are drawn in a window of this size. They are made for up to 1080 lines;
// in the units of the system, so what it already scales isn't scaled again. A narrow window keeps room
// for what is beside each other.
inline qreal UiScale(QSize window)
{
	return std::max(1.0, std::min(window.height() / 1080.0, window.width() / 1280.0));
}

// Lays the screens out in a window that much smaller and draws them larger. The video isn't part of them.
inline QSize ScaleUi(QQuickWindow *window, QSize size)
{
	const qreal scale = UiScale(size);
	const QSize inner(qRound(size.width() / scale), qRound(size.height() / scale));
	window->contentItem()->setTransformOrigin(QQuickItem::TopLeft);
	window->contentItem()->setScale(scale);
	window->resize(inner);
	// A window that isn't shown, as the app's offscreen one, gets no resize to pass on to it, and popups are
	// laid out in it
	window->contentItem()->setSize(inner);
	return inner;
}

#endif // CHIAKI_UISCALE_H
