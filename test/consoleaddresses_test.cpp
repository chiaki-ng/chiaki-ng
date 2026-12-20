// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
#include "consoleaddresses.h"

#include <QElapsedTimer>
#include <QTest>
#include <QThread>
#include <QUdpSocket>

#include <atomic>

// On this computer alone: nothing is sent to the network
class ConsoleAddressesTest : public QObject
{
	Q_OBJECT

private slots:
	void an_answer_names_its_console()
	{
		QCOMPARE(ConsoleInAnswer("HTTP/1.1 200 Ok\nhost-id:0A1b2C3d4E5f\nhost-type:PS5\n"), "0a1b2c3d4e5f");
		QCOMPARE(ConsoleInAnswer("HTTP/1.1 620 Server Standby\r\nhost-type:PS4\r\nhost-id: 0a1b2c3d4e5f\r\n"), "0a1b2c3d4e5f");
		QCOMPARE(ConsoleInAnswer("SRCH * HTTP/1.1\nhost-id:0a1b2c3d4e5f\n"), QString());
		QCOMPARE(ConsoleInAnswer("HTTP/1.1 200 Ok\nhost-id:0a1b\n"), QString());
		QCOMPARE(ConsoleInAnswer("HTTP/1.1 200 Ok\nhost-id:0a1b2c3d4ezz\n"), QString());
		QCOMPARE(ConsoleInAnswer("HTTP/1.1 200 Ok\n"), QString());
		QCOMPARE(ConsoleInAnswer(""), QString());
	}

	void a_console_is_found_at_the_address_it_answers_from()
	{
		QUdpSocket other;
		QVERIFY(other.bind(QHostAddress::LocalHost));
		std::atomic<quint16> port = 0;
		std::atomic<bool> done = false;
		QByteArray question;
		QThread *console = QThread::create([&] {
			QUdpSocket socket;
			if(!socket.bind(QHostAddress::LocalHost))
				return;
			port = socket.localPort();
			// The first question gets lost
			for(int asked = 0; !done;)
			{
				if(!socket.waitForReadyRead(20))
					continue;
				QHostAddress from;
				quint16 from_port = 0;
				QByteArray data(1024, '\0');
				data.truncate(socket.readDatagram(data.data(), data.size(), &from, &from_port));
				if(asked++ == 0)
					continue;
				question = data;
				socket.writeDatagram("HTTP/1.1 620 Server Standby\nhost-id:0A1B2C3D4E5F\nhost-type:PS5\n", from, from_port);
			}
		});
		console->start();
		QTRY_VERIFY(port != 0);
		const auto found = FindConsoleAddresses({}, {{QHostAddress(QHostAddress::LocalHost)}, other.localPort(), port, 800});
		done = true;
		console->wait();
		delete console;
		QCOMPARE(found, (QHash<QString, QString>{{"0a1b2c3d4e5f", "127.0.0.1"}}));
		QCOMPARE(question, QByteArray("SRCH * HTTP/1.1\ndevice-discovery-protocol-version:00030010\n") + '\0');
	}

	void the_search_stops_when_told()
	{
		QUdpSocket silent;
		QVERIFY(silent.bind(QHostAddress::LocalHost));
		libchiaking::platform::StopSource stop;
		stop.request_stop();
		QElapsedTimer timer;
		timer.start();
		QVERIFY(FindConsoleAddresses(stop.token(), {{QHostAddress(QHostAddress::LocalHost)}, silent.localPort(), silent.localPort(), 5000}).isEmpty());
		QVERIFY(timer.elapsed() < 2000);
	}
};

QTEST_GUILESS_MAIN(ConsoleAddressesTest)
#include "consoleaddresses_test.moc"
