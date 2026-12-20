// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "partyinvites.h"

#include <QMetaObject>
#include <QtConcurrentRun>

#include <algorithm>

void PartyInvites::load()
{
	if(loading.isRunning())
		return;
	sending.clear();
	picked.clear();
	const Account asked = account();
	if(!asked.friends)
	{
		state = QStringLiteral("failed");
		emit Changed();
		return;
	}
	// A list from before stays to be chosen from while a newer one comes
	if(state != QStringLiteral("ready"))
		state = QStringLiteral("loading");
	emit Changed();
	loading = QtConcurrent::run([this, asked, run = run, stop = stop.token()] {
		auto listed = asked.friends(stop);
		if(listed)
			std::ranges::stable_partition(*listed, [](const QVariant &one) { return one.toMap().value("online").toBool(); });
		QMetaObject::invokeMethod(this, [this, run, listed] {
			if(run != this->run)
				return;
			if(listed)
				SetFriends(*listed);
			if(listed || friends.isEmpty())
				state = listed ? QStringLiteral("ready") : QStringLiteral("failed");
			emit Changed();
		}, Qt::QueuedConnection);
	});
}

void PartyInvites::SetFriends(const QVariantList &listed)
{
	if(listed == friends)
		return;
	friends = listed;
	picked.removeIf([this](const QString &id) {
		return std::ranges::none_of(friends, [&id](const QVariant &one) { return one.toMap().value("id") == id; });
	});
	emit FriendsChanged();
}

void PartyInvites::toggle(const QString &id)
{
	if(!picked.removeAll(id))
		picked.append(id);
	if(sending != QStringLiteral("sending"))
		sending.clear();
	emit Changed();
}

void PartyInvites::send(const QString &party)
{
	const QStringList ids = picked;
	if(party.isEmpty() || ids.isEmpty() || inviting.isRunning())
		return;
	const Account asked = account();
	sending = asked.invite ? QStringLiteral("sending") : QStringLiteral("failed");
	emit Changed();
	if(!asked.invite)
		return;
	inviting = QtConcurrent::run([this, asked, party = party.toStdString(), ids, run = run, stop = stop.token()] {
		const bool sent = asked.invite(party, ids, stop);
		QMetaObject::invokeMethod(this, [this, run, sent, count = static_cast<int>(ids.size())] {
			if(run != this->run)
				return;
			sending = sent ? QStringLiteral("sent") : QStringLiteral("failed");
			sent_count = sent ? count : 0;
			if(sent)
				picked.clear();
			emit Changed();
		}, Qt::QueuedConnection);
	});
}

void PartyInvites::Stop()
{
	stop.request_stop();
	loading.waitForFinished();
	inviting.waitForFinished();
	stop = {};
	run++;
	state.clear();
	SetFriends({});
	picked.clear();
	sending.clear();
	sent_count = 0;
	emit Changed();
}
