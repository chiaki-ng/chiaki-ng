// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "menuhandle.h"

#include <QTest>

// Which mouse events belong to the button for the stream menu, and which to the game
class MenuHandleTest : public QObject
{
	Q_OBJECT

	const QRectF area{500, 2, 120, 28};

	private slots:
		void ShowsAtTheTopEdge()
		{
			MenuHandle handle;
			QVERIFY(handle.Wanted({10, 0}, false));
			QVERIFY(!handle.Wanted({10, 40}, false));
			// Stays while the pointer is on it
			QVERIFY(!handle.Wanted({550, 20}, false));
			handle.SetArea(area);
			QVERIFY(handle.Wanted({550, 20}, false));
		}

		void NotDuringADrag()
		{
			MenuHandle handle;
			handle.SetArea(area);
			QVERIFY(!handle.Wanted({10, 0}, true));
			QVERIFY(!handle.Wanted({550, 20}, true));
		}

		void HiddenTakesNothing()
		{
			MenuHandle handle;
			bool opens = true;
			QVERIFY(!handle.Press({550, 20}));
			QVERIFY(!handle.Move());
			QVERIFY(!handle.Release({550, 20}, opens));
			QVERIFY(!opens);
		}

		void ClickOpens()
		{
			MenuHandle handle;
			handle.SetArea(area);
			bool opens = false;
			QVERIFY(handle.Press({550, 20}));
			QVERIFY(handle.Move());
			QVERIFY(handle.Release({551, 21}, opens));
			QVERIFY(opens);
			// The next press elsewhere is the game's
			QVERIFY(!handle.Press({550, 200}));
			QVERIFY(!handle.Release({550, 200}, opens));
		}

		void LetGoElsewhere()
		{
			MenuHandle handle;
			handle.SetArea(area);
			bool opens = true;
			QVERIFY(handle.Press({550, 20}));
			// Still not the game's, which never saw the press
			QVERIFY(handle.Release({550, 200}, opens));
			QVERIFY(!opens);
		}

		void DragThatEndsOnIt()
		{
			MenuHandle handle;
			handle.SetArea(area);
			bool opens = true;
			QVERIFY(!handle.Press({550, 200}));
			QVERIFY(!handle.Release({550, 20}, opens));
			QVERIFY(!opens);
		}
};

QTEST_GUILESS_MAIN(MenuHandleTest)

#include "menuhandle_test.moc"
