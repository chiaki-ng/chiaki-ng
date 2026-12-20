// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_TEST_MOCKPLAYERS_H
#define CHIAKI_TEST_MOCKPLAYERS_H

#include "couchseats.h"

#include <QObject>
#include <QStringList>
#include <QVariant>

#include <memory>

// The players of a made-up stream: the app's own seats with controllers and a console that aren't there. Has to list
// what StreamPlayers does.
class MockPlayers : public QObject
{
	Q_OBJECT
	Q_PROPERTY(bool available MEMBER available NOTIFY Changed)
	Q_PROPERTY(bool ps5 MEMBER ps5 NOTIFY Changed)
	Q_PROPERTY(QVariantList seats READ Seats NOTIFY Changed)
	Q_PROPERTY(int taken READ Taken NOTIFY Changed)
	Q_PROPERTY(int choosingSeat READ ChoosingSeat NOTIFY Changed)
	Q_PROPERTY(int passcodeSeat READ PasscodeSeat NOTIFY Changed)
	Q_PROPERTY(bool passcodeRetry READ PasscodeRetry NOTIFY Changed)
	Q_PROPERTY(int newController READ NewController NOTIFY Changed)
	Q_PROPERTY(bool newControllerUnsure READ NewControllerUnsure NOTIFY Changed)
	Q_PROPERTY(QString newControllerName READ NewControllerName NOTIFY Changed)
	Q_PROPERTY(int nextSeat READ NextSeat NOTIFY Changed)
	Q_PROPERTY(QVariantList notices MEMBER notices NOTIFY NoticesChanged)
	Q_PROPERTY(int picking MEMBER picking WRITE SetPicking NOTIFY Changed)
	Q_PROPERTY(int settingsSeat MEMBER settings_seat NOTIFY Changed)
	Q_PROPERTY(bool questionOpen MEMBER question_open NOTIFY NavigatorsChanged)
	Q_PROPERTY(bool covered MEMBER covered NOTIFY NavigatorsChanged)

	public:
		explicit MockPlayers(QStringList *calls, bool ps5, QObject *parent = nullptr);

		Q_INVOKABLE QVariantList controllerOptions(int seat) const;
		Q_INVOKABLE void chooseController(int seat, int id);
		Q_INVOKABLE QVariantList accountOptions(int seat) const;
		Q_INVOKABLE void chooseAccount(int seat, const QString &id);
		Q_INVOKABLE void enterPasscode(int seat, const QString &passcode);
		Q_INVOKABLE void leave(int seat);
		Q_INVOKABLE void newControllerIsPlayerOne() { Apply(couch->AnswerPlayerOne()); }
		Q_INVOKABLE void newControllerIsNewPlayer() { Apply(couch->AnswerNewPlayer()); }
		Q_INVOKABLE void newControllerNotNow() { Apply(couch->AnswerNotNow()); }
		Q_INVOKABLE void dismissNotice(int id);

		// Which of them may use the menus, with commas between
		Q_INVOKABLE QString navigators() const;
		// What happens outside: controllers, as names with commas between, and the console
		Q_INVOKABLE void usePs4();
		Q_INVOKABLE void connectPads(const QString &names);
		Q_INVOKABLE void setAccounts(const QString &names);
		Q_INVOKABLE void confirm(int seat, int color);
		Q_INVOKABLE void askPasscode(int seat, bool retry);
		Q_INVOKABLE void drop(int seat) { Apply(couch->Dropped(seat)); }

	signals:
		void Changed();
		void NoticesChanged();
		void NavigatorsChanged();

	private:
		QVariantList Seats() const;
		int Waiting(CouchSeat::State state) const;
		int Taken() const { return couch->Taken() + 1; }
		int ChoosingSeat() const { return Waiting(CouchSeat::State::ChoosingAccount); }
		int PasscodeSeat() const { return Waiting(CouchSeat::State::Passcode); }
		bool PasscodeRetry() const { return couch->Seat(PasscodeSeat()).retry; }
		int NewController() const { return picking < 0 ? couch->Asking() : -1; }
		bool NewControllerUnsure() const;
		QString NewControllerName() const { return couch->Name(NewController()); }
		int NextSeat() const { return qMax(0, couch->LowestOpen()); }
		void SetPicking(int seat);
		void Apply(const CouchOutcome &outcome);
		void Start(bool on_ps5);

		std::unique_ptr<CouchSeats> couch;
		QStringList *calls;
		QStringList accounts;
		QVariantList notices;
		int next_notice = 0;
		bool available = true;
		bool ps5 = true;
		bool question_open = false;
		bool covered = false;
		int picking = -1;
		int settings_seat = -1;
};

#endif // CHIAKI_TEST_MOCKPLAYERS_H
