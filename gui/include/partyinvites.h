// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_PARTYINVITES_H
#define CHIAKI_PARTYINVITES_H

#include <libchiaking/platform/runtime/stop_token.hpp>

#include <QFuture>
#include <QObject>
#include <QStringList>
#include <QVariantList>

#include <functional>
#include <optional>
#include <string>

// Friends to invite to the party of the running voice chat. Runs on the main thread, and asks PlayStation on others.
class PartyInvites : public QObject
{
	Q_OBJECT
	// "", "loading", "ready" or "failed"
	Q_PROPERTY(QString state READ State NOTIFY Changed)
	// Each with "id", "name", "avatar", "online" and "playing", friends online first
	Q_PROPERTY(QVariantList friends READ Friends NOTIFY FriendsChanged)
	// The ids of the friends to invite
	Q_PROPERTY(QStringList picked READ Picked NOTIFY Changed)
	// "", "sending", "sent" or "failed"
	Q_PROPERTY(QString sending READ Sending NOTIFY Changed)
	// How many were invited when they were sent
	Q_PROPERTY(int sentCount READ SentCount NOTIFY Changed)

	public:
		// Both are called on another thread. None without a sign-in that can do this
		struct Account
		{
			std::function<std::optional<QVariantList>(const libchiaking::platform::StopToken &stop)> friends;
			std::function<bool(const std::string &party, const QStringList &ids, const libchiaking::platform::StopToken &stop)> invite;
		};

		explicit PartyInvites(std::function<Account()> account, QObject *parent = nullptr) : QObject(parent), account(std::move(account)) {}
		~PartyInvites() { Stop(); }

		QString State() const { return state; }
		QVariantList Friends() const { return friends; }
		QString Sending() const { return sending; }
		int SentCount() const { return sent_count; }
		QStringList Picked() const { return picked; }

		Q_INVOKABLE void load();
		Q_INVOKABLE void toggle(const QString &id);
		// Invites the picked ones
		Q_INVOKABLE void send(const QString &party);
		// Nothing uses the core any more afterwards, and the friends are forgotten
		void Stop();

	signals:
		void Changed();
		void FriendsChanged();

	private:
		void SetFriends(const QVariantList &listed);

		std::function<Account()> account;
		libchiaking::platform::StopSource stop;
		QFuture<void> loading;
		QFuture<void> inviting;
		quint64 run = 0;
		QString state;
		QVariantList friends;
		QStringList picked;
		QString sending;
		int sent_count = 0;
};

#endif // CHIAKI_PARTYINVITES_H
