// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_CONSOLEWAIT_H
#define CHIAKI_CONSOLEWAIT_H

#include "host.h"

#include <QObject>
#include <QSet>
#include <QTimer>

#include <optional>

enum class WindowType;

// What a command line asks of one stream, over what is set
struct LaunchOptions
{
	std::optional<WindowType> window_type;
	QString passcode;
};

// Waits for a console to be found before streaming from it. Whoever searches the network says when it is
// nearby, and tryInternet asks for the other way every few seconds. However it is asked for, the wait ends.
class ConsoleWait : public QObject
{
	Q_OBJECT

	public:
		struct Request
		{
			HostMAC mac;
			QString route; // local, remote or empty for either
			LaunchOptions options;
		};
		static constexpr int RETRY_MS = 5000;
		static constexpr int LIMIT_MS = 60000;

		explicit ConsoleWait(QObject *parent = nullptr, int retry_ms = RETRY_MS, int limit_ms = LIMIT_MS);
		void Start(const Request &request);
		// For the console set to connect at launch, if any. One that was asked for goes before it
		void StartSet(const HostMAC &mac);
		// Found, or no longer wanted
		void Stop();
		// The way over the internet is being prepared, which must not be started twice
		void Hold() { retry.stop(); }
		bool IsWaiting() const { return request.has_value(); }
		// Whether finding it on this network is enough
		bool WantsNearby() const { return request && request->route != QStringLiteral("remote"); }
		Request GetRequest() const { return request.value_or(Request{}); }

	public slots:
		void GiveUp();

	signals:
		void tryInternet();
		// The limit passed, or the last way was lost; the wait is over
		void gaveUp();

	private:
		std::optional<Request> request;
		QTimer retry;
		QTimer limit;
};

// The consoles just told to wake or sleep, by hardware id: for a moment they are expected back on this network
class WakingConsoles : public QObject
{
	Q_OBJECT

	public:
		static constexpr int EXPECTED_MS = 10000;

		explicit WakingConsoles(QObject *parent = nullptr, int expected_ms = EXPECTED_MS) : QObject(parent), expected_ms(expected_ms) {}
		void Add(const HostMAC &mac);
		QSet<QString> Ids() const { return QSet<QString>(ids.cbegin(), ids.cend()); }

	signals:
		void changed();

	private:
		int expected_ms;
		QList<QString> ids;
};

#endif // CHIAKI_CONSOLEWAIT_H
