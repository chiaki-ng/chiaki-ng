// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_STREAMPLAYERS_H
#define CHIAKI_STREAMPLAYERS_H

#include "chiakitypes.h"
#include "controllerpreferences.h"
#include "couchseats.h"
#include "playerbuttons.h"
#include "stickinput.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariant>

#include <libchiaking/detail/controllers/controller_feedback.hpp>
#include <libchiaking/detail/play/seats.hpp>

#include <atomic>
#include <functional>
#include <memory>

class Controller;
class RumblePlayer;

namespace libchiaking::play
{
	class Session;
}

// Someone who can join on a PS5, which wants to know the account
struct PlayerAccount
{
	// The account id as a number
	QString id;
	QString name;

	bool operator==(const PlayerAccount &) const = default;
};

// The players who join player one in a stream: their controllers' input goes to their own seat on the console, and what
// the console sends for that seat goes to that controller only. Player one's controllers stay with StreamSession.
class StreamPlayers : public QObject
{
	friend class StreamSessionTest;

	Q_OBJECT
	// Players can join now
	Q_PROPERTY(bool available READ IsAvailable NOTIFY Changed)
	Q_PROPERTY(bool ps5 READ IsPs5 CONSTANT)
	// Four of {seat, state, controller, controllers, vidpid, keyboard, account, color, canPick}; player one is the first,
	// and vidpid is empty when the controllers aren't all of one kind
	Q_PROPERTY(QVariantList seats READ GetSeats NOTIFY Changed)
	Q_PROPERTY(int taken READ GetTaken NOTIFY Changed)
	// The seat that waits for an account, or 0
	Q_PROPERTY(int choosingSeat READ GetChoosingSeat NOTIFY Changed)
	// The seat that waits for a passcode, or 0
	Q_PROPERTY(int passcodeSeat READ GetPasscodeSeat NOTIFY Changed)
	Q_PROPERTY(bool passcodeRetry READ GetPasscodeRetry NOTIFY Changed)
	// The new controller nobody is known to use, or -1, with the seat it would get, or 0
	Q_PROPERTY(int newController READ GetNewController NOTIFY Changed)
	// It may be another player's that is connected a second way
	Q_PROPERTY(bool newControllerUnsure READ IsNewControllerUnsure NOTIFY Changed)
	Q_PROPERTY(QString newControllerName READ GetNewControllerName NOTIFY Changed)
	Q_PROPERTY(int nextSeat READ GetNextSeat NOTIFY Changed)
	// Of {id, text, hiddenText, color}; hiddenText names nobody
	Q_PROPERTY(QVariantList notices READ GetNotices NOTIFY NoticesChanged)
	// The seat whose controller is being chosen, or -1
	Q_PROPERTY(int picking READ GetPicking WRITE SetPicking NOTIFY Changed)
	// The seat whose controller's settings are open, or -1
	Q_PROPERTY(int settingsSeat READ GetSettingsSeat WRITE SetSettingsSeat NOTIFY Changed)
	// The question about the new controller is on the screen
	Q_PROPERTY(bool questionOpen MEMBER question_open WRITE SetQuestionOpen NOTIFY NavigatorsChanged)
	// Something else over the stream lies on top of what the players are asked
	Q_PROPERTY(bool covered MEMBER covered WRITE SetCovered NOTIFY NavigatorsChanged)

	public:
		struct Setup
		{
			bool ps5 = true;
			// vid:pid of the controllers the players chose in the settings
			QString player_one;
			QMap<int, QString> reserved;
			QList<PlayerAccount> accounts;
			// How strongly haptics play as rumble, 0 for not at all
			float haptics_gain = 0;
			// Null while there is no session to send to
			std::function<std::shared_ptr<libchiaking::play::Session>()> session;
			// Adds what a controller's input doesn't have itself
			std::function<void(Controller *, ChiakiControllerState &)> complete;
			// The gyro and the touchpad that its right stick stands in for
			std::function<StickInput::Config(Controller *)> stick;
			// Whether the controllers' touches reach the console only while the touchpad is clicked
			std::function<bool()> drops_touches;
			// What the keyboard and the mouse press, when they stand in for a controller; null when they don't
			std::function<ChiakiControllerState()> keyboard;
		};

		static constexpr int notice_ms = 6000;
		static constexpr int ask_ms = 1000;
		// For a PS4 to answer a join, as long as the core gives a PS5
		static constexpr int join_ms = 10000;
		static constexpr int stick_ms = 4;

		explicit StreamPlayers(const Setup &setup, QObject *parent = nullptr);

		// What the user calls them, by vid:pid
		void SetNicknames(const QHash<QString, QString> &names) { nicknames = names; }
		// The players' own buttons by seat, as PlayerButtons has them; a seat that isn't there plays with its controller's
		void SetPlayerButtons(const QMap<int, ControllerInputs> &buttons) { player_buttons = buttons; }
		// The controller a seat plays with, or -1
		int SeatDevice(int seat) const { return seat > 0 && seat < seats ? routes[seat].device : -1; }
		void SetControllers(const QHash<int, Controller *> &controllers, const QMap<int, ControllerTuning> &tunings);
		// Before the controller is deleted
		void Forget(int id);
		// The controllers that play as player one
		QSet<int> PlayerOne() const;
		// Also when it is a seated one a second time, as what one of them is told changes both
		bool IsSeated(int id) const { return couch.Holder(id) > 0 || couch.IsCopy(id); }
		bool InUse() const { return couch.InUse(); }
		// The seat the keyboard, the mouse and the touchscreen play for, 0 for player one
		int KeyboardSeat() const { return couch.KeyboardSeat(); }
		// Something changed on a controller, whoever's it is, or on the keyboard
		void ControllerChanged(int id);
		void KeyboardChanged();
		void BlockInput(bool block);
		// Those that may use the menus now, with every one when nobody has to share
		bool MayNavigate(int id) const;

		// From any thread
		void Feedback(const libchiaking::controllers::ControllerFeedback &feedback);
		void SetRumbleIntensity(float intensity);
		void SetTriggersOn(bool on) { triggers_on.store(on); }

		// What the session says, on the main thread
		void SessionPlaying(const QString &host_account);
		void SessionLost();
		void SessionOver();
		void PasscodeNeeded(int seat, bool retry);
		void Joined(int seat, int color);
		void Confirmed(int seat, int color);
		void Left(int seat);
		void Refused(const libchiaking::play::SeatRefusal &refusal);

		bool IsAvailable() const { return available; }
		bool IsPs5() const { return setup.ps5; }
		QVariantList GetSeats() const;
		int GetTaken() const { return couch.Taken() + 1; }
		int GetChoosingSeat() const { return Waiting(CouchSeat::State::ChoosingAccount); }
		int GetPasscodeSeat() const { return Waiting(CouchSeat::State::Passcode); }
		bool GetPasscodeRetry() const;
		int GetNewController() const;
		bool IsNewControllerUnsure() const;
		QString GetNewControllerName() const { return couch.Name(GetNewController()); }
		int GetNextSeat() const { return qMax(0, couch.LowestOpen()); }
		QVariantList GetNotices() const;
		int GetPicking() const { return picking; }
		void SetPicking(int seat);
		void SetQuestionOpen(bool open);
		void SetCovered(bool covered);
		int GetSettingsSeat() const { return settings_seat; }
		void SetSettingsSeat(int seat);

		// Of {id, name, holder, available}; holder is a seat, or -1
		Q_INVOKABLE QVariantList controllerOptions(int seat) const;
		Q_INVOKABLE void chooseController(int seat, int id);
		// Of {id, name, state, seat}; state is available, host, seated or unrecognised
		Q_INVOKABLE QVariantList accountOptions(int seat) const;
		Q_INVOKABLE void chooseAccount(int seat, const QString &id);
		Q_INVOKABLE void enterPasscode(int seat, const QString &passcode);
		Q_INVOKABLE void leave(int seat);
		Q_INVOKABLE void newControllerIsPlayerOne();
		Q_INVOKABLE void newControllerIsNewPlayer();
		Q_INVOKABLE void newControllerNotNow();
		Q_INVOKABLE void dismissNotice(int id);

	signals:
		void Changed();
		void NoticesChanged();
		void NavigatorsChanged();
		// Who plays with what changed, so player one's controllers may have too
		void RoutingChanged();
		// No longer in a seat, so its lights are player one's again
		void Released(int id);
		// Player one's again after being taken for a copy, with the buttons that showed it isn't one
		void PressedLate(int id, uint32_t buttons);

	private:
		static constexpr int seats = CouchSeats::count;

		struct Route
		{
			int device = -1;
			// Waits until what is held from before is let go of
			bool held = false;
			uint8_t leds = 0;
			// What the console wants for this seat
			bool tilt_correction = true;
			StickInput stick;
			RumblePlayer *rumble = nullptr;
			QTimer *patience = nullptr;
		};

		struct Notice
		{
			int id;
			CouchNotice notice;
			int color;
		};

		int Waiting(CouchSeat::State state) const;
		QString VidPid(int seat) const;
		QString AccountName(const QString &id) const;
		QString NoticeText(const CouchNotice &notice, bool names) const;
		void Apply(const CouchOutcome &outcome);
		// Brings input, rumble and lights to where the seats say
		void Sync(const QSet<int> &inputs);
		void Send(int seat);
		void SendIdle(int seat);
		void Light(int seat);
		void LetGo(Controller *controller);
		// Finds the controllers that are a player's a second time
		void CheckCopies();
		// Options on it chooses it from the list that is open
		bool MayPick(int id) const;
		void CheckClaims(int id, const ChiakiControllerState &state);
		void TakeFeedback(const libchiaking::controllers::ControllerFeedback &feedback);

		const Setup setup;
		CouchSeats couch;
		QHash<QString, QString> nicknames;
		QMap<int, ControllerInputs> player_buttons;
		QHash<int, Controller *> controllers;
		QMap<int, ControllerTuning> tunings;
		Route routes[seats];
		QSet<int> seated;
		QList<Notice> notices;
		int next_notice = 0;
		bool available = false;
		bool blocked = false;
		int picking = -1;
		int settings_seat = -1;
		bool question_open = false;
		bool covered = false;
		int asked = -1;
		QTimer ask_timer;
		QTimer claim_timer;
		QTimer twins_timer;
		QTimer stick_timer;
		MirroredClaims claims;
		ControllerTwins twins;
		QHash<int, uint32_t> last_buttons;
		// Those that held a button when the list to choose from opened, so it was one of them
		QSet<int> openers;
		std::atomic<bool> triggers_on = true;
};

#endif // CHIAKI_STREAMPLAYERS_H
