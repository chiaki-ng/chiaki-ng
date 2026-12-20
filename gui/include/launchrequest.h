// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_LAUNCHREQUEST_H
#define CHIAKI_LAUNCHREQUEST_H

#include "consolewait.h"

#include <QObject>
#include <QString>
#include <QStringList>

#include <optional>

// A chiaki-ng://stream/<console>?route=local|remote link. Anything can open one, so it is only ever a
// question to the user: what it names has to be registered here already.
struct StreamLink
{
	enum class Route { any, local, remote };

	QString console;
	Route route = Route::any;
};

// Whether an argument of the app is one of its links
bool IsAppLink(const QString &text);

std::optional<StreamLink> ParseStreamLink(const QString &text);

// What --fullscreen, --zoom, --stretch and --passcode ask for, or nothing with the reason in problem
std::optional<LaunchOptions> ParseLaunchOptions(bool fullscreen, bool zoom, bool stretch, const QString &passcode, QString *problem);

// The one console a command line names. Nothing with the reason in problem when there is none, or when several
// share the name, which are then listed with what tells them apart.
// at_address are those known at the address the command line also names, which then decides between them.
std::optional<RegisteredHost> ConsoleToLaunch(const QList<RegisteredHost> &registered, const QString &wanted, QString *problem,
	const QList<HostMAC> &at_address = {});

// Collects the links macOS opens the app with, which can arrive before there is a window to ask in
class LinkOpener : public QObject
{
	Q_OBJECT

	private:
		QStringList waiting;
		bool ready = false;

	protected:
		bool eventFilter(QObject *object, QEvent *event) override;

	public:
		using QObject::QObject;
		void Open(const QString &link);
		bool HasWaiting() const { return !waiting.isEmpty(); }
		// Passes on what came so far, and what comes from here on as it comes
		void Start();

	signals:
		void opened(const QString &link);
};

#endif // CHIAKI_LAUNCHREQUEST_H
