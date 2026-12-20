// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "consoleaddresses.h"
#include "host.h"

#include <QElapsedTimer>
#include <QNetworkInterface>
#include <QThread>
#include <QUdpSocket>

// A console answers to the port it was asked from. The core asks from these, so firewalls are open for them
#define FIRST_PORT 9303
#define LAST_PORT 9319
// A packet can get lost, so the question is asked again after this
#define ASK_MS 300
#define STEP_MS 50

static QList<QHostAddress> Broadcasts()
{
	QList<QHostAddress> addresses = {QHostAddress(QHostAddress::Broadcast)};
	for(const QNetworkInterface &network : QNetworkInterface::allInterfaces())
	{
		if(!(network.flags() & QNetworkInterface::IsUp) || (network.flags() & QNetworkInterface::IsLoopBack))
			continue;
		for(const QNetworkAddressEntry &entry : network.addressEntries())
		{
			if(!entry.broadcast().isNull() && !addresses.contains(entry.broadcast()))
				addresses.append(entry.broadcast());
		}
	}
	return addresses;
}

static bool Bind(QUdpSocket &socket)
{
	for(quint16 port = FIRST_PORT; port <= LAST_PORT; port++)
	{
		if(socket.bind(QHostAddress::AnyIPv4, port, QAbstractSocket::DontShareAddress))
			return true;
	}
	return socket.bind(QHostAddress::AnyIPv4);
}

QString ConsoleInAnswer(const QByteArray &answer)
{
	if(!answer.startsWith("HTTP/1.1 "))
		return QString();
	for(const QByteArray &line : answer.split('\n'))
	{
		if(!line.startsWith("host-id:"))
			continue;
		const QByteArray id = line.mid(8).trimmed();
		const QByteArray mac = QByteArray::fromHex(id);
		if(id.size() != 12 || mac.size() != 6)
			return QString();
		return HostMAC(reinterpret_cast<const uint8_t *>(mac.constData())).ToString();
	}
	return QString();
}

QHash<QString, QString> FindConsoleAddresses(const libchiaking::platform::StopToken &stop, const ConsoleSearch &search)
{
	QHash<QString, QString> found;
	QUdpSocket socket;
	if(!Bind(socket))
		return found;
	const QList<QHostAddress> targets = search.targets.isEmpty() ? Broadcasts() : search.targets;
	const auto ask = [&](const char *version, quint16 port) {
		// The console wants the zero at the end as well
		const QByteArray question = QByteArray("SRCH * HTTP/1.1\ndevice-discovery-protocol-version:") + version + '\n' + '\0';
		for(const QHostAddress &target : targets)
			socket.writeDatagram(question, target, port);
	};
	QElapsedTimer timer;
	timer.start();
	for(qint64 next = 0; timer.elapsed() < search.wait_ms && !stop.stop_requested();)
	{
		if(timer.elapsed() >= next)
		{
			ask("00020020", search.ps4_port);
			ask("00030010", search.ps5_port);
			next += ASK_MS;
		}
		if(!socket.hasPendingDatagrams() && !socket.waitForReadyRead(STEP_MS))
		{
			// An error returns at once, and Qt closes the socket. Asking would open another one, from any port.
			if(socket.error() != QAbstractSocket::SocketTimeoutError)
			{
				QThread::msleep(STEP_MS);
				if(socket.state() != QAbstractSocket::BoundState && !Bind(socket))
					return found;
				next = timer.elapsed();
			}
			continue;
		}
		while(socket.hasPendingDatagrams())
		{
			QByteArray answer(static_cast<qsizetype>(qMax<qint64>(socket.pendingDatagramSize(), 0)), '\0');
			QHostAddress from;
			const qint64 size = socket.readDatagram(answer.data(), answer.size(), &from);
			if(size < 0)
				break;
			answer.truncate(size);
			const QString mac = ConsoleInAnswer(answer);
			if(!mac.isEmpty())
				found.insert(mac, from.toString());
		}
	}
	return found;
}
