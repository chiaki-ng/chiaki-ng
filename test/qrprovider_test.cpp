// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "qmlqrprovider.h"

#include <qrcodegen.hpp>

#include <QTest>
#include <QUrl>

class QrProviderTest : public QObject
{
	Q_OBJECT

	private slots:
		void drawsEveryModuleWithAQuietZone()
		{
			const QString text = QStringLiteral("https://example.invalid/approve?code=123456&x=a b");
			QmlQrProvider provider;
			QSize size;
			const QImage image = provider.requestImage(QString::fromUtf8(QUrl::toPercentEncoding(text)), &size, QSize(600, 600));
			QVERIFY(!image.isNull());
			QCOMPARE(size, image.size());
			QCOMPARE(image.width(), image.height());

			const qrcodegen::QrCode code = qrcodegen::QrCode::encodeText(text.toUtf8().constData(), qrcodegen::QrCode::Ecc::MEDIUM);
			const int modules = code.getSize() + 8;
			// Whole pixels per module, as large as fits the size asked for
			QCOMPARE(image.width() % modules, 0);
			const int scale = image.width() / modules;
			QCOMPARE(scale, 600 / modules);
			for(int y = -4; y < code.getSize() + 4; y++)
			{
				for(int x = -4; x < code.getSize() + 4; x++)
				{
					const bool dark = x >= 0 && y >= 0 && x < code.getSize() && y < code.getSize() && code.getModule(x, y);
					const QColor pixel = image.pixelColor((x + 4) * scale + scale / 2, (y + 4) * scale + scale / 2);
					QCOMPARE(pixel == QColor(Qt::black), dark);
				}
			}
		}

		void drawsNothingForNoText()
		{
			QmlQrProvider provider;
			QVERIFY(provider.requestImage(QString(), nullptr, QSize()).isNull());
		}
};

QTEST_MAIN(QrProviderTest)
#include "qrprovider_test.moc"
