// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_UPDATECHECK_H
#define CHIAKI_UPDATECHECK_H

#include <QJsonArray>
#include <QObject>
#include <QPointer>
#include <QString>

#include <optional>

class QNetworkAccessManager;
class QNetworkReply;

// Asks GitHub for the newest release, only when asked to (Settings > About)
class UpdateCheck : public QObject
{
	Q_OBJECT
	// idle, checking, latest, available or failed
	Q_PROPERTY(QString state READ state NOTIFY changed)
	// The newest release's version, once a check found one
	Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY changed)
	Q_PROPERTY(QString releaseUrl READ releaseUrl NOTIFY changed)
	// Flathub updates this app, so there is nothing to download
	Q_PROPERTY(bool updatedBySystem READ updatedBySystem CONSTANT)

	public:
		struct Release
		{
			QString version;
			QString url;
		};

		explicit UpdateCheck(QObject *parent = nullptr);

		QString state() const { return state_; }
		QString latestVersion() const { return latest_version; }
		QString releaseUrl() const { return release_url; }
		bool updatedBySystem() const;

		// With betas, pre-releases count as well as releases
		Q_INVOKABLE void check(bool betas);
		// Forgets the last answer and any check still running, as when betas are turned on or off
		Q_INVOKABLE void reset();

		// Below zero when a is older than b. A version is v2.0.0 or 2.0.0, with a tag such as -beta or -rc1 that comes
		// before the release itself
		static int CompareVersions(const QString &a, const QString &b);
		// The newest published release in GitHub's list; pre-releases count only with betas, and weekly test builds never
		static std::optional<Release> Newest(const QJsonArray &releases, bool betas);
		// What a check answered, for the version running
		void Answer(const QByteArray &json, const QString &running, bool betas);

	signals:
		void changed();

	private:
		void Set(const QString &state, const QString &version = {}, const QString &url = {});

		QNetworkAccessManager *network = nullptr;
		QPointer<QNetworkReply> reply;
		QString state_ = QStringLiteral("idle");
		QString latest_version;
		QString release_url;
};

#endif // CHIAKI_UPDATECHECK_H
