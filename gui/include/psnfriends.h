// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_PSNFRIENDS_H
#define CHIAKI_PSNFRIENDS_H

#include "psnservice.h"

#include <QElapsedTimer>
#include <QHash>
#include <QVariantList>
#include <QVariantMap>

// The signed-in account's friends, with who is online and what they play
class PsnFriends : public QObject
{
	Q_OBJECT
	Q_PROPERTY(bool available READ IsAvailable NOTIFY availableChanged)
	// {key, name, picture, online, playing}, online friends first. The name is empty while it isn't known.
	Q_PROPERTY(QVariantList friends READ Friends NOTIFY friendsChanged)
	// The address of each friend's picture by account id
	Q_PROPERTY(QVariantMap pictures READ Pictures NOTIFY friendsChanged)
	Q_PROPERTY(bool loading READ IsLoading NOTIFY loadingChanged)
	Q_PROPERTY(bool loaded READ IsLoaded NOTIFY loadingChanged)
	// "", signIn, refused, slowDown or unavailable
	Q_PROPERTY(QString failure READ Failure NOTIFY loadingChanged)

	public:
		// How long a list is good for while inviting, and for the pictures
		static constexpr int FRESH_MS = 60000;
		static constexpr int PICTURES_MS = 15 * 60000;

		explicit PsnFriends(QThreadPool *pool, std::shared_ptr<PsnPause> pause, QObject *parent = nullptr);

		// Another account, or none: everything of the one before is gone at once
		void SetService(std::shared_ptr<PsnService> service);
		// The same account with a renewed sign-in
		void RenewService(std::shared_ptr<PsnService> service);

		bool IsAvailable() const { return service != nullptr; }
		const std::vector<libchiaking::consoles::PsnFriend> &All() const { return friends; }
		QVariantList Friends() const { return shown; }
		QVariantMap Pictures() const { return pictures; }
		bool IsLoading() const { return call.IsRunning(); }
		bool IsLoaded() const { return loaded; }
		QString Failure() const { return failure; }

		static QString KeyOf(libchiaking::AccountId account) { return QString::fromStdString(account.decimal()); }

		// For the pictures beside conversations
		Q_INVOKABLE void loadPictures();
		// Unless the list is new enough to invite from
		Q_INVOKABLE void loadFresh();
		Q_INVOKABLE void load();

	signals:
		void availableChanged();
		void friendsChanged();
		void loadingChanged();

	private:
		struct Person
		{
			QString name;
			QString picture;
		};

		bool OlderThan(int ms) const { return !loaded || loaded_at.elapsed() > ms; }

		std::shared_ptr<PsnPause> pause;
		std::shared_ptr<PsnService> service;
		std::vector<libchiaking::consoles::PsnFriend> friends;
		// What was known last, as PlayStation Network may list friends and leave out who they are
		QHash<QString, Person> people;
		QVariantList shown;
		QVariantMap pictures;
		bool loaded = false;
		QElapsedTimer loaded_at;
		QString failure;
		PsnCall call;
};

#endif // CHIAKI_PSNFRIENDS_H
