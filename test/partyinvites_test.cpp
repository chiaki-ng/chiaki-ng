// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "partyinvites.h"

#include <QTest>

#include <atomic>
#include <thread>

class PartyInvitesTest : public QObject
{
	Q_OBJECT

	private slots:
		void ListsOnlineFriendsFirst()
		{
			PartyInvites invites([] { return PartyInvites::Account{[](const auto &) { return std::optional(QVariantList{
				QVariantMap{{"id", "1"}, {"online", false}}, QVariantMap{{"id", "2"}, {"online", true}}, QVariantMap{{"id", "3"}, {"online", true}}}); }, {}}; });
			invites.load();
			QCOMPARE(invites.State(), "loading");
			QTRY_COMPARE(invites.State(), "ready");
			QStringList ids;
			for(const auto &one : invites.Friends())
				ids << one.toMap().value("id").toString();
			QCOMPARE(ids, (QStringList{"2", "3", "1"}));
			invites.Stop();
			QVERIFY(invites.Friends().isEmpty());
			QCOMPARE(invites.State(), "");
		}

		void SaysWhatWentWrong()
		{
			bool answers = false;
			PartyInvites invites([&] { return PartyInvites::Account{[&](const auto &) -> std::optional<QVariantList> {
				if(!answers)
					return std::nullopt;
				return QVariantList{};
			}, [](const auto &, const auto &, const auto &) { return false; }}; });
			invites.load();
			QTRY_COMPARE(invites.State(), "failed");
			answers = true;
			invites.load();
			QTRY_COMPARE(invites.State(), "ready");
			invites.toggle("1");
			invites.send("party");
			QCOMPARE(invites.Sending(), "sending");
			QTRY_COMPARE(invites.Sending(), "failed");
			// To try again with
			QCOMPARE(invites.Picked(), QStringList{"1"});

			PartyInvites signed_out([] { return PartyInvites::Account{}; });
			signed_out.load();
			QCOMPARE(signed_out.State(), "failed");
			signed_out.toggle("1");
			signed_out.send("party");
			QCOMPARE(signed_out.Sending(), "failed");
		}

		void SendsOnceToTheParty()
		{
			std::atomic_int sent = 0;
			std::atomic_bool go = false;
			std::string party;
			QStringList to;
			PartyInvites invites([&] { return PartyInvites::Account{{}, [&](const std::string &id, const QStringList &ids, const auto &) {
				while(!go)
					std::this_thread::yield();
				party = id;
				to = ids;
				sent++;
				return true;
			}}; });
			invites.send("party");
			for(const char *id : {"1", "2", "3", "3"})
				invites.toggle(id);
			invites.send("");
			QCOMPARE(invites.Sending(), "");
			invites.send("party");
			invites.send("party");
			go = true;
			QTRY_COMPARE(invites.Sending(), "sent");
			QCOMPARE(invites.SentCount(), 2);
			QCOMPARE(sent, 1);
			QVERIFY(invites.Picked().isEmpty());
			QCOMPARE(party, "party");
			QCOMPARE(to, (QStringList{"1", "2"}));
		}

		void StopsWaiting()
		{
			PartyInvites invites([] { return PartyInvites::Account{[](const libchiaking::platform::StopToken &stop) -> std::optional<QVariantList> {
				while(!stop.stop_requested())
					std::this_thread::yield();
				return QVariantList{QVariantMap{{"id", "1"}}};
			}, {}}; });
			invites.load();
			invites.Stop();
			QCoreApplication::processEvents();
			// The friends of an account that is gone don't show up later
			QVERIFY(invites.Friends().isEmpty());
			QCOMPARE(invites.State(), "");
		}
};

QTEST_GUILESS_MAIN(PartyInvitesTest)
#include "partyinvites_test.moc"
