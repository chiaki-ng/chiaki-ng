// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_LINKSERVER_H
#define CHIAKI_LINKSERVER_H

#include <QLocalServer>
#include <QObject>

// Where the system starts the app again for each link (Linux and Windows), the copy that is already open takes
// the link over. Only this user's copies reach it, and it only listens to links, which are still asked about.
class LinkServer : public QObject
{
	Q_OBJECT

	public:
		explicit LinkServer(QObject *parent = nullptr);
		// False when another copy listens already, which is fine, or when nothing can
		bool Listen(const QString &name = DefaultName());
		// Gives the link to the copy that listens; false when there is none, or it doesn't take it
		static bool HandOver(const QString &link, const QString &name = DefaultName());
		// Empty where this user has no place of their own for it
		static QString DefaultName();

	signals:
		void received(const QString &link);

	private:
		QLocalServer server;
		void Serve(QLocalSocket *socket);
};

#endif // CHIAKI_LINKSERVER_H
