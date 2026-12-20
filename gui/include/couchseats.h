// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_COUCHSEATS_H
#define CHIAKI_COUCHSEATS_H

#include <QHash>
#include <QList>
#include <QMap>
#include <QSet>
#include <QString>

#include <algorithm>
#include <cstdint>
#include <utility>

// A connected controller, as far as the seats care
struct CouchPad
{
	enum class Kind { Other, DualShock4, DualSense };

	int id = -1;
	// vid:pid, as for mappings
	QString key;
	QString name;
	Kind kind = Kind::Other;
};

struct CouchSeat
{
	enum class State
	{
		Open,
		ChoosingAccount, // Only a PS5 wants to know who it is
		Joining,
		PickingOnConsole, // A PS4 asks on the TV
		Passcode,
		Ready,
		Rejoining // Was ready when the stream was lost, and joins again once it's back
	};

	State state = State::Open;
	int device = -1;
	QString account;
	// After a wrong passcode
	bool retry = false;
	// 0xRRGGBB from the console, or -1
	int color = -1;
	// The stream was lost after they were ready, and they aren't back yet. Stays through another loss
	bool rejoin = false;
};

struct CouchCommand
{
	enum class Kind { Join, Remove };

	Kind kind = Kind::Join;
	int seat = 0;
	QString account;
	CouchPad::Kind controller = CouchPad::Kind::Other;

	bool operator==(const CouchCommand &) const = default;
};

struct CouchNotice
{
	enum class Kind { Joined, JoinFailed, Left, Disconnected, Switched };
	enum class Failure { None, NotSent, Refused, TimedOut, Passcodes, UnknownAccount, NoFreeSeat };

	Kind kind = Kind::Joined;
	int seat = 0;
	Failure failure = Failure::None;
	// What the console answered, with Refused
	uint32_t status = 0;
	QString account;
	QString controller;

	bool operator==(const CouchNotice &) const = default;
};

// What follows from a change, in order
struct CouchOutcome
{
	QList<CouchCommand> commands;
	QList<CouchNotice> notices;
	// The seats whose input comes from somewhere else now, 0 among them, or from nowhere. The console keeps the last
	// state of a seat, so each of them needs a new one, an idle one for nobody
	QSet<int> inputs;

	void Add(const CouchOutcome &other)
	{
		commands += other.commands;
		notices += other.notices;
		inputs += other.inputs;
	}
};

// Who plays with which controller on one console. Player one is seat 0 and plays with every controller that
// isn't in another seat or set aside, and with the keyboard unless another seat has it; seats 1 to 3 have one
// controller each, or the keyboard.
//
// One object for each stream, used on one thread. What the core says has to arrive in the core's order:
// ConnectionLost when the session starts to connect again, before the seats that left with the connection, and
// PasscodeSent only once the core took the passcode, as it goes on waiting for one otherwise.
class CouchSeats
{
	public:
		static constexpr int count = 4;
		// Holder() of a controller that plays for nobody
		static constexpr int nobody = -1;
		// The keyboard's id among the controllers, which SDL gives none
		static constexpr int keyboard = 0;

		enum class Account { Available, Host, Seated, Unrecognised };

		struct Option
		{
			CouchPad pad;
			int holder = nobody;
			bool available = false;
		};

		explicit CouchSeats(bool ps5, const QString &host_account = {}) : ps5(ps5), host_account(host_account) {}

		void SetHostAccount(const QString &account) { host_account = account; }
		// The settings: player one's controller, which keeps the others from playing as player one, and
		// those the other players chose, by seat
		CouchOutcome SetPlayerOneKey(const QString &key);
		CouchOutcome SetReserved(const QMap<int, QString> &keys);
		CouchOutcome SetPads(const QList<CouchPad> &pads);
		// Those that are another player's controller a second time, which play for nobody as long as they are,
		// each with that controller. Its player goes on with the copy when it disconnects
		CouchOutcome SetCopies(const QMap<int, int> &devices);
		const QMap<int, int> &Copies() const { return copies; }
		bool IsCopy(int device) const { return copies.contains(device); }
		// Whether the keyboard plays at all, and what it's called. Settled before the first SetPads(): it doesn't change
		// during a stream, and nothing happens then
		void SetKeyboard(bool plays, const QString &name);

		const CouchSeat &Seat(int seat) const { return seats[seat > 0 && seat < count ? seat : 0]; }
		int Taken() const;
		int LowestOpen() const;
		// The seat whose input comes from this controller, 0 for player one
		int Holder(int device) const;
		// Without the keyboard
		QList<int> PlayerOne() const;
		// 0 while it's player one's, or plays for nobody as it's turned off
		int KeyboardSeat() const;
		// The controller whose input goes to the console for a seat now, or -1
		int Routed(int seat) const;
		// Someone plays together, did in this stream, or has set it up
		bool InUse() const;
		// The controllers that may use the menus, all of them when nobody has to share. While the question about a new
		// one is shown, only that one, and then whoever has to answer something or looks at their settings
		// While something that isn't the players' own lies over that, player one answers it
		QSet<int> Navigators(bool question_open, int settings_seat = nobody, bool covered = false) const;
		const CouchPad *Pad(int device) const;
		// A name that tells two of the same kind apart
		QString Name(int device) const;

		// The controller that connected and whose player isn't known, or -1
		int Asking() const { return asking.isEmpty() ? -1 : asking.first(); }
		// It is the one that was just answered about a second time
		CouchOutcome DontAsk(int device);
		CouchOutcome AnswerPlayerOne();
		CouchOutcome AnswerNewPlayer();
		CouchOutcome AnswerNotNow();

		bool CanPick(int seat) const;
		QList<Option> Options(int seat) const;
		CouchOutcome Choose(int seat, int device);
		// For a controller that asks for a seat itself
		CouchOutcome Claim(int device);
		bool MayClaim(int device) const;

		Account Availability(const QString &account, int seat) const;
		// The seat that plays with the account, after Account::Seated
		int SeatOf(const QString &account) const;
		CouchOutcome ChooseAccount(int seat, const QString &account);
		CouchOutcome Cancel(int seat);

		// What the console says
		CouchOutcome Announced(int seat);
		CouchOutcome Confirmed(int seat, int color);
		void PasscodeNeeded(int seat, bool retry);
		void PasscodeSent(int seat);
		CouchOutcome Failed(int seat, CouchNotice::Failure failure, uint32_t status = 0);
		CouchOutcome Dropped(int seat);
		// A PS4 never answered a join. A PS5 has the core watch that
		CouchOutcome JoinTimedOut(int seat);
		bool AwaitsPs4(int seat) const { return !ps5 && Seat(seat).state == CouchSeat::State::Joining && seat > 0; }
		void ColorChanged(int seat, int color);

		// The stream was lost, and is back
		CouchOutcome ConnectionLost();
		CouchOutcome ConnectionBack();

	private:
		// Runs a change, and adds which seats' input it moved
		template<class Change> CouchOutcome Tracked(Change change)
		{
			const QList<QList<int>> before = Inputs();
			CouchOutcome outcome = change();
			Settle();
			const QList<QList<int>> after = Inputs();
			for(int seat = 0; seat < count; seat++)
				if(before[seat] != after[seat])
					outcome.inputs.insert(seat);
			return outcome;
		}
		QList<QList<int>> Inputs() const;
		const CouchPad *Find(int device) const;
		// Nobody starts to play as player one by themselves now
		bool Sharing() const { return Taken() > 0 || player_one_without; }
		// Player one's, or every one while nobody shares or player one has none
		QSet<int> Shared(const QList<int> &first) const;
		void SetIdleAside();
		void Settle();
		void FindPlayerOneAController();
		CouchOutcome Update(const QList<CouchPad> &next);
		CouchOutcome Trade(int seat, int device);
		CouchOutcome Leave(int seat);
		static bool Added(int seat) { return seat > 0 && seat < count; }
		bool Reserved(int device) const;
		void SetReservedAside();
		CouchOutcome Take(int seat, int device);
		CouchCommand Join(int seat) const;
		void Open(int seat);
		CouchNotice Switched(int seat, int device) const;

		bool ps5;
		QString host_account;
		QString player_one_key;
		QMap<int, QString> reserved;
		QList<CouchPad> pads;
		CouchSeat seats[count];
		// Connected, and playing for nobody until someone says who uses them
		QSet<int> aside;
		QMap<int, int> copies;
		// Told to play as player one, whatever the setting says
		QSet<int> player_one;
		QList<int> asking;
		QSet<QString> unrecognised;
		bool started = false;
		bool used = false;
		// Player one gave the last controller away
		bool player_one_without = false;
		// Player one chose the keyboard alone, which stays when the seats empty
		bool keyboard_alone = false;
		bool keyboard_plays = false;
		CouchPad keys{keyboard, {}, {}, CouchPad::Kind::Other};
};

// Tells one controller that is there twice from two of the same kind: a copy presses the same at the same time, again and
// again. As soon as one of them pressed something that the other has and didn't, they are two and stay that: a controller
// that is left out is worse than a copy that plays along.
class ControllerTwins
{
	public:
		static constexpr uint64_t window_us = 150000;
		// Later than this is no sign for either
		static constexpr uint64_t same_us = 50000;
		static constexpr int needed = 3;
		// For player one's only controller, who would have none
		static constexpr int needed_for_only = 8;

		// What a controller holds now; key is its kind, and has are the buttons there are on it
		void Changed(int device, const QString &key, uint32_t has, uint32_t buttons, uint64_t now_us);
		void Forget(int device);
		// Has to be called while Waiting(), for the presses that the other one never made
		void Tick(uint64_t now_us);
		bool Waiting() const;
		bool Twins(int one, int other, int times = needed) const { return Matched(one, other) >= times; }
		// They pressed the same once, and nothing tells them apart yet
		bool Alike(int one, int other) const { return Matched(one, other) > 0; }
		// Something told them apart
		bool Distinct(int one, int other) const { return pairs.value(Of(one, other)).distinct; }
		// What showed since the last time that each is no copy
		QHash<int, uint32_t> TakeLone() { return std::exchange(lone, {}); }

	private:
		struct Device
		{
			QString key;
			uint32_t has = 0;
			uint32_t buttons = 0;
		};
		struct Press
		{
			int device;
			uint32_t button;
			uint64_t at;
		};
		struct Pair
		{
			// Those that only one of them made so far
			QList<Press> open;
			int matched = 0;
			bool distinct = false;
		};
		int Matched(int one, int other) const;
		static std::pair<int, int> Of(int one, int other) { return {std::min(one, other), std::max(one, other)}; }

		QMap<int, Device> devices;
		QMap<std::pair<int, int>, Pair> pairs;
		QHash<int, uint32_t> lone;
};

// One controller can be there twice, as one that's plugged in while it's still paired, or one Steam shows again. Its
// Options press then comes from both, so a press that asks for a seat waits a moment, and is dropped when a controller
// that plays already pressed the same.
class MirroredClaims
{
	public:
		static constexpr uint64_t window_us = 150000;

		// Player one's, or another player's
		void SeatedPressed(uint64_t now_us);
		void Hold(int device, uint64_t now_us);
		void Forget(int device);
		bool Waiting() const { return !held.isEmpty(); }
		QList<int> Release(uint64_t now_us);

	private:
		struct Held
		{
			int device;
			uint64_t at;
		};
		QList<Held> held;
		QList<uint64_t> seated;
};

#endif // CHIAKI_COUCHSEATS_H
