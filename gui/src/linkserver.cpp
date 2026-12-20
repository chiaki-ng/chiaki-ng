// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "linkserver.h"
#include "launchrequest.h"

#include <QCryptographicHash>
#include <QDir>
#include <QLocalSocket>
#include <QStandardPaths>
#include <QTimer>

static constexpr int wait_ms = 1000;
static constexpr qsizetype max_line = 2048;
static const QByteArray taken = "ok\n";

LinkServer::LinkServer(QObject *parent)
	: QObject(parent)
{
	server.setSocketOptions(QLocalServer::UserAccessOption);
	connect(&server, &QLocalServer::newConnection, this, [this] {
		while(auto *socket = server.nextPendingConnection())
			Serve(socket);
	});
}

QString LinkServer::DefaultName()
{
#ifdef Q_OS_WIN
	const QByteArray user = QCryptographicHash::hash(QDir::homePath().toUtf8(), QCryptographicHash::Sha256).toHex().left(16);
	return QStringLiteral("chiaki-ng-link-") + QString::fromLatin1(user);
#else
	// Only this user can reach this folder; a Flatpak has one of its own in it that all its copies see
	const QString folder = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
	if(folder.isEmpty())
		return {};
	const QString flatpak = qEnvironmentVariable("FLATPAK_ID");
	return folder + (flatpak.isEmpty() ? QString() : QStringLiteral("/app/") + flatpak) + QStringLiteral("/chiaki-ng-link");
#endif
}

bool LinkServer::Listen(const QString &name)
{
	if(name.isEmpty())
		return false;
	QLocalSocket other;
	other.connectToServer(name);
	if(other.waitForConnected(wait_ms))
		return false;
	// What a copy that crashed left behind
	QLocalServer::removeServer(name);
	return server.listen(name);
}

void LinkServer::Serve(QLocalSocket *socket)
{
	connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
	QTimer::singleShot(wait_ms, socket, [socket] { socket->abort(); socket->deleteLater(); });
	const auto read = [this, socket] {
		if(!socket->canReadLine())
		{
			if(socket->bytesAvailable() > max_line)
				socket->abort();
			return;
		}
		const QString link = QString::fromUtf8(socket->readLine(max_line)).trimmed();
		socket->disconnect(this);
		if(!ParseStreamLink(link))
		{
			socket->abort();
			return;
		}
		socket->write(taken);
		socket->flush();
		socket->disconnectFromServer();
		emit received(link);
	};
	connect(socket, &QLocalSocket::readyRead, this, read);
	read();
}

bool LinkServer::HandOver(const QString &link, const QString &name)
{
	if(name.isEmpty() || !ParseStreamLink(link))
		return false;
	QLocalSocket socket;
	socket.connectToServer(name);
	if(!socket.waitForConnected(wait_ms))
		return false;
	socket.write(link.toUtf8() + '\n');
	while(!socket.canReadLine())
		if(!socket.waitForReadyRead(wait_ms))
			return false;
	return socket.readLine() == taken;
}
