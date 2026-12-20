// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "psnservice.h"

#include <libchiaking/platform/stock_providers.hpp>

#include <QElapsedTimer>
#include <QTcpServer>
#include <QTest>

namespace platform = libchiaking::platform;

class PsnServiceTest : public QObject
{
	Q_OBJECT

	private slots:
		// Changing the profile and quitting wait for this on the GUI thread, so a server that never answers
		// must not hold them up. The server is on this computer; nothing goes out.
		void AStoppedRequestEndsSoon()
		{
			QTcpServer silent;
			QVERIFY(silent.listen(QHostAddress::LocalHost));
			platform::DefaultPlatform stock{platform::HttpTransportSettings{}};
			QThreadPool pool;
			QObject owner;
			PsnCall call(&owner, &pool);
			const std::string url = "http://127.0.0.1:" + std::to_string(silent.serverPort()) + "/";
			call.Start([&stock, url](const auto &stop) {
				platform::HttpRequest request;
				request.url = libchiaking::SecretString{url};
				return stock.http().perform(request, stop).has_value();
			}, [](bool) { QFAIL("a stopped call answered"); });
			QVERIFY(silent.waitForNewConnection(5000));
			QTest::qWait(300);
			QElapsedTimer waited;
			waited.start();
			call.Cancel();
			QVERIFY(pool.waitForDone(10000));
			qInfo() << "stopped after" << waited.elapsed() << "ms";
			QVERIFY(waited.elapsed() < 1500);
			QCoreApplication::processEvents();
		}
};

QTEST_GUILESS_MAIN(PsnServiceTest)

#include "psnservice_test.moc"
