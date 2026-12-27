// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "uiscale.h"

#include <QTest>

class UiScaleTest : public QObject
{
	Q_OBJECT

	private slots:
		void Scales_data()
		{
			QTest::addColumn<QSize>("window");
			QTest::addColumn<double>("scale");
			QTest::newRow("small") << QSize(800, 600) << 1.0;
			QTest::newRow("deck") << QSize(1280, 800) << 1.0;
			QTest::newRow("full hd") << QSize(1920, 1080) << 1.0;
			QTest::newRow("4k, unscaled") << QSize(3840, 2160) << 2.0;
			// What the system gives for the same screen at 200%
			QTest::newRow("4k, scaled by the system") << QSize(1920, 1080) << 1.0;
			QTest::newRow("ultrawide") << QSize(3440, 1440) << 1440 / 1080.0;
			QTest::newRow("tall and narrow") << QSize(1000, 2160) << 1.0;
			QTest::newRow("portrait") << QSize(1600, 2560) << 1.25;
			QTest::newRow("empty") << QSize(0, 0) << 1.0;
		}
		void Scales()
		{
			QFETCH(QSize, window);
			QFETCH(double, scale);
			QCOMPARE(UiScale(window), scale);
		}

		void FillsTheWindowAndGoesBack()
		{
			QQuickWindow window;
			QCOMPARE(ScaleUi(&window, {3840, 2160}), QSize(1920, 1080));
			QCOMPARE(window.size(), QSize(1920, 1080));
			QCOMPARE(window.contentItem()->mapToScene(QPointF(1920, 1080)), QPointF(3840, 2160));
			QCOMPARE(ScaleUi(&window, {1280, 800}), QSize(1280, 800));
			QCOMPARE(window.contentItem()->mapToScene(QPointF(1280, 800)), QPointF(1280, 800));
		}

		// The app's window is drawn offscreen and never shown, so no resize reaches it; dialogs are laid out in
		// its content item and were squeezed into its corner
		void GivesDialogsTheWholeWindow()
		{
			QQuickWindow window;
			ScaleUi(&window, {1512, 863});
			QCOMPARE(window.contentItem()->size(), QSizeF(1512, 863));
			ScaleUi(&window, {3840, 2160});
			QCOMPARE(window.contentItem()->size(), QSizeF(1920, 1080));
		}
};

QTEST_MAIN(UiScaleTest)
#include "uiscale_test.moc"
