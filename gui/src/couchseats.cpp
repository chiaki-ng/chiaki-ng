// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "couchseats.h"

#include <algorithm>
#include <utility>

using State = CouchSeat::State;

const CouchPad *CouchSeats::Pad(int device) const
{
	return device == keyboard && keyboard_plays ? &keys : Find(device);
}

void CouchSeats::SetKeyboard(bool plays, const QString &name)
{
	if(started)
		return;
	keyboard_plays = plays;
	keys.name = name;
}

int CouchSeats::KeyboardSeat() const
{
	for(int seat = 1; seat < count; seat++)
		if(seats[seat].state != State::Open && seats[seat].device == keyboard)
			return seat;
	return 0;
}

QList<QList<int>> CouchSeats::Inputs() const
{
	QList<int> first = PlayerOne();
	if(KeyboardSeat() == 0)
		first.append(keyboard);
	QList<QList<int>> inputs = {first};
	for(int seat = 1; seat < count; seat++)
		inputs.append(QList<int>{Routed(seat)});
	return inputs;
}

const CouchPad *CouchSeats::Find(int device) const
{
	const auto pad = std::ranges::find(pads, device, &CouchPad::id);
	return pad == pads.end() ? nullptr : &*pad;
}

QString CouchSeats::Name(int device) const
{
	const CouchPad *pad = Pad(device);
	if(!pad)
		return {};
	if(device == keyboard)
		return pad->name;
	int same = 0;
	int place = 0;
	for(const CouchPad &other : pads)
	{
		if(other.name != pad->name)
			continue;
		same++;
		if(other.id == device)
			place = same;
	}
	return same > 1 ? QStringLiteral("%1 (%2)").arg(pad->name).arg(place) : pad->name;
}

int CouchSeats::Taken() const
{
	int taken = 0;
	for(int seat = 1; seat < count; seat++)
		taken += seats[seat].state != State::Open;
	return taken;
}

int CouchSeats::LowestOpen() const
{
	for(int seat = 1; seat < count; seat++)
		if(seats[seat].state == State::Open)
			return seat;
	return nobody;
}

int CouchSeats::Holder(int device) const
{
	for(int seat = 1; seat < count; seat++)
		if(seats[seat].state != State::Open && seats[seat].device == device)
			return seat;
	return device == keyboard || PlayerOne().contains(device) ? 0 : nobody;
}

QList<int> CouchSeats::PlayerOne() const
{
	QList<int> left;
	QList<int> chosen;
	for(const CouchPad &pad : pads)
	{
		const bool seated = std::ranges::any_of(seats, [&pad](const CouchSeat &seat) { return seat.state != State::Open && seat.device == pad.id; });
		if(seated || copies.contains(pad.id) || aside.contains(pad.id))
			continue;
		left.append(pad.id);
		if(player_one.contains(pad.id) || (!player_one_key.isEmpty() && pad.key == player_one_key))
			chosen.append(pad.id);
	}
	// The setting only counts while its controller is there
	const bool key_there = !player_one_key.isEmpty() && std::ranges::any_of(left, [this](int id) { return Find(id)->key == player_one_key; });
	return key_there ? chosen : left;
}

int CouchSeats::Routed(int seat) const
{
	if(!Added(seat))
		return -1;
	switch(seats[seat].state)
	{
		case State::Ready:
			return seats[seat].device;
		case State::Joining:
		case State::PickingOnConsole:
			// The player picks their user on the PS4 with it
			return ps5 ? -1 : seats[seat].device;
		default:
			return -1;
	}
}

bool CouchSeats::InUse() const
{
	return used || Taken() > 0 || std::ranges::any_of(pads, [this](const CouchPad &pad) { return Reserved(pad.id); });
}

QSet<int> CouchSeats::Navigators(bool question_open, int settings_seat, bool covered) const
{
	if(covered)
		return Shared(PlayerOne());
	if(const int device = Asking(); device >= 0 && question_open)
		return {device};
	const QList<int> first = PlayerOne();
	for(const State waiting : {State::ChoosingAccount, State::Passcode})
	{
		const auto seat = std::ranges::find(seats, waiting, &CouchSeat::state);
		if(seat == std::end(seats))
			continue;
		// The keyboard answers for itself, and player one's controllers can help
		if(seat->device != keyboard)
			return {seat->device};
		return Shared(first);
	}
	if(const int device = Added(settings_seat) ? seats[settings_seat].device : nobody; Find(device))
		return {device};
	return Shared(first);
}

QSet<int> CouchSeats::Shared(const QList<int> &first) const
{
	if(Taken() > 0 && !first.isEmpty())
		return {first.begin(), first.end()};
	QSet<int> every;
	for(const CouchPad &pad : pads)
		every.insert(pad.id);
	return every;
}

bool CouchSeats::Reserved(int device) const
{
	const CouchPad *pad = Pad(device);
	return pad && std::ranges::any_of(reserved, [pad](const QString &key) { return key == pad->key; });
}

CouchOutcome CouchSeats::SetPlayerOneKey(const QString &key)
{
	return Tracked([&] {
		player_one_key = key;
		return CouchOutcome();
	});
}

CouchOutcome CouchSeats::SetReserved(const QMap<int, QString> &chosen)
{
	QMap<int, QString> next;
	for(auto key = chosen.begin(); key != chosen.end(); key++)
		if(Added(key.key()) && !key.value().isEmpty())
			next[key.key()] = key.value();
	if(next == reserved)
		return {};
	return Tracked([&] {
		reserved = next;
		if(!started)
			return CouchOutcome();
		// Those nobody waits for anymore are player one's again, while nobody shares
		if(!Sharing())
			aside = QSet<int>(asking.begin(), asking.end());
		SetReservedAside();
		return CouchOutcome();
	});
}

// Player one's setting keeps some from playing only while its controller is there, and it may change hands now
void CouchSeats::SetIdleAside()
{
	QList<int> idle;
	for(const CouchPad &pad : std::as_const(pads))
		if(Holder(pad.id) == nobody && !copies.contains(pad.id))
			idle.append(pad.id);
	for(const int id : std::as_const(idle))
		aside.insert(id);
}

// What holds after every change, whatever it was
void CouchSeats::Settle()
{
	if(Sharing())
		SetIdleAside();
	// One that is set aside couldn't ask for a seat
	else if(!InUse())
		aside = QSet<int>(asking.begin(), asking.end());
	if(PlayerOne().isEmpty() && !(keyboard_plays && KeyboardSeat() == 0))
		FindPlayerOneAController();
}

// The next one nobody uses: better one that isn't kept for someone, then one that nobody is asked about, then one of the
// kind they chose
void CouchSeats::FindPlayerOneAController()
{
	const auto rank = [this](const CouchPad &pad) {
		if(!aside.contains(pad.id) || copies.contains(pad.id))
			return 8;
		return (Reserved(pad.id) ? 4 : 0) + (asking.contains(pad.id) ? 2 : 0) + (pad.key == player_one_key ? 0 : 1);
	};
	const auto best = std::ranges::min_element(pads, {}, rank);
	if(best == pads.end() || rank(*best) == 8)
		return;
	aside.remove(best->id);
	asking.removeAll(best->id);
}

// A controller another player chose isn't player one's, as long as player one has one
void CouchSeats::SetReservedAside()
{
	QSet<int> given;
	for(const QString &key : std::as_const(reserved))
	{
		for(auto pad = pads.crbegin(); pad != pads.crend(); pad++)
		{
			if(pad->key != key || given.contains(pad->id) || copies.contains(pad->id) || player_one.contains(pad->id))
				continue;
			const int holder = Holder(pad->id);
			if(holder > 0)
				continue;
			const QList<int> first = PlayerOne();
			if(holder == 0 && first.size() < 2)
				break;
			aside.insert(pad->id);
			given.insert(pad->id);
			break;
		}
	}
}

CouchOutcome CouchSeats::SetCopies(const QMap<int, int> &devices)
{
	if(devices == copies)
		return {};
	return Tracked([&] {
		copies = devices;
		for(auto copy = devices.keyBegin(); copy != devices.keyEnd(); ++copy)
			asking.removeAll(*copy);
		return CouchOutcome();
	});
}

CouchOutcome CouchSeats::SetPads(const QList<CouchPad> &next)
{
	return Tracked([&] { return Update(next); });
}

CouchOutcome CouchSeats::Update(const QList<CouchPad> &next)
{
	CouchOutcome outcome;
	const bool in_use = InUse();
	const bool had_player_one = !PlayerOne().isEmpty();
	QList<int> added;
	for(const CouchPad &pad : next)
		if(!Find(pad.id))
			added.append(pad.id);

	const QList<CouchPad> before = std::exchange(pads, next);
	for(const CouchPad &pad : before)
	{
		if(Find(pad.id))
			continue;
		aside.remove(pad.id);
		copies.remove(pad.id);
		player_one.remove(pad.id);
		asking.removeAll(pad.id);
		for(int seat = 1; seat < count; seat++)
		{
			if(seats[seat].state == State::Open || seats[seat].device != pad.id)
				continue;
			const auto copy = std::ranges::find_if(next, [&](const CouchPad &other) { return copies.value(other.id, nobody) == pad.id; });
			if(copy != next.end())
			{
				seats[seat].device = copy->id;
				copies.remove(copy->id);
				aside.remove(copy->id);
				player_one.remove(copy->id);
				continue;
			}
			outcome.Add(Leave(seat));
			// Says why, not only that they left
			outcome.notices.removeIf([seat](const CouchNotice &notice) { return notice.seat == seat && notice.kind == CouchNotice::Kind::Left; });
			outcome.notices.append({CouchNotice::Kind::Disconnected, seat});
		}
	}

	if(!started)
	{
		started = true;
		SetReservedAside();
		return outcome;
	}
	for(const int id : std::as_const(added))
	{
		if(!in_use && !Reserved(id))
			continue;
		// Set aside first, so that it doesn't count as player one's
		aside.insert(id);
		if(PlayerOne().isEmpty() && !player_one_without)
			aside.remove(id);
		else
			asking.append(id);
	}
	if(had_player_one && PlayerOne().isEmpty())
		FindPlayerOneAController();
	return outcome;
}

CouchNotice CouchSeats::Switched(int seat, int device) const
{
	return {.kind = CouchNotice::Kind::Switched, .seat = seat, .controller = Name(device)};
}

CouchOutcome CouchSeats::AnswerPlayerOne()
{
	const int device = Asking();
	if(device < 0)
		return {};
	asking.removeFirst();
	return Choose(0, device);
}

CouchOutcome CouchSeats::AnswerNewPlayer()
{
	const int device = Asking();
	return device < 0 ? CouchOutcome() : Claim(device);
}

CouchOutcome CouchSeats::AnswerNotNow()
{
	if(asking.isEmpty())
		return {};
	return Tracked([&] {
		asking.removeFirst();
		return CouchOutcome();
	});
}

CouchOutcome CouchSeats::DontAsk(int device)
{
	if(!asking.contains(device))
		return {};
	return Tracked([&] {
		asking.removeAll(device);
		return CouchOutcome();
	});
}

bool CouchSeats::CanPick(int seat) const
{
	if(seat == 0)
		return true;
	return Added(seat) && (seats[seat].state == State::Ready || seat == LowestOpen());
}

QList<CouchSeats::Option> CouchSeats::Options(int seat) const
{
	QList<Option> options;
	if(seat < 0 || seat >= count)
		return options;
	const bool open = seat != 0 && seats[seat].state == State::Open;
	const QList<int> first = PlayerOne();
	const bool keys_free = keyboard_plays && KeyboardSeat() == 0;
	QList<CouchPad> every = pads;
	if(keyboard_plays)
		every.prepend(keys);
	for(const CouchPad &pad : std::as_const(every))
	{
		if(copies.contains(pad.id))
			continue;
		const int holder = Holder(pad.id);
		// Player one may go without the controllers, to the keyboard alone
		const bool alone = seat == 0 && pad.id == keyboard && holder == 0 && !first.isEmpty();
		if(holder == seat && !alone)
			continue;
		bool available = CanPick(seat);
		// Player one keeps something to play with, or to trade with a seat that is ready
		if(holder == 0 && open)
			available = available && (pad.id == keyboard ? !first.isEmpty() : first.size() > 1 || keys_free);
		else if(holder > 0)
			available = available && !open && seats[holder].state == State::Ready && (seat != 0 || !first.isEmpty() || keys_free);
		options.append({pad, holder, available});
		options.last().pad.name = Name(pad.id);
	}
	return options;
}

CouchOutcome CouchSeats::Choose(int seat, int device)
{
	const QList<Option> options = Options(seat);
	const auto option = std::ranges::find_if(options, [device](const Option &option) { return option.pad.id == device; });
	if(option == options.end() || !option->available)
		return {};
	asking.removeAll(device);
	if(seat != 0 && seats[seat].state == State::Open)
		return Tracked([&] { return Take(seat, device); });
	return Tracked([&] { return Trade(seat, device); });
}

CouchOutcome CouchSeats::Trade(int seat, int device)
{
	const int holder = Holder(device);
	const QList<int> first = PlayerOne();
	CouchOutcome outcome;
	outcome.notices.append(Switched(seat, device));
	if(seat == 0 && holder == 0)
	{
		// The keyboard alone, without the others starting to play instead
		SetIdleAside();
		for(const int id : first)
		{
			aside.insert(id);
			player_one.remove(id);
		}
		player_one_without = true;
		keyboard_alone = true;
		used = true;
		return outcome;
	}

	// What the other side gets for it
	const int given = seat == 0 ? first.value(0, keyboard) : seats[seat].device;
	aside.remove(device);
	player_one.remove(device);
	if(seat == 0)
	{
		if(device != keyboard)
		{
			player_one.insert(device);
			player_one_without = false;
			keyboard_alone = false;
		}
	}
	else
		seats[seat].device = device;
	if(holder > 0)
	{
		player_one.remove(given);
		seats[holder].device = given;
		outcome.notices.append(Switched(holder, given));
	}
	// Player one has the controllers beside the keyboard, so nothing is owed for it then
	else if(holder == 0 && (device != keyboard || first.isEmpty()))
	{
		if(given != keyboard)
		{
			player_one.insert(given);
			player_one_without = false;
			keyboard_alone = false;
		}
		outcome.notices.append(Switched(0, given));
	}
	else if(seat != 0 && given != keyboard)
		aside.insert(given);
	if(PlayerOne().isEmpty())
		player_one_without = true;
	return outcome;
}

bool CouchSeats::MayClaim(int device) const
{
	return InUse() && Find(device) && !IsCopy(device) && Holder(device) == nobody && LowestOpen() != nobody;
}

CouchOutcome CouchSeats::Claim(int device)
{
	const CouchPad *pad = Find(device);
	if(!pad || IsCopy(device) || Holder(device) != nobody)
		return {};
	asking.removeAll(device);
	int free = nobody;
	for(int seat = 1; seat < count; seat++)
	{
		if(seats[seat].state != State::Open)
			continue;
		const QString key = reserved.value(seat);
		if(!key.isEmpty() && key == pad->key)
			return Tracked([&] { return Take(seat, device); });
		// Kept for the player who chose another one that is there and plays for nobody
		const bool kept = !key.isEmpty() && std::ranges::any_of(pads, [&](const CouchPad &other) { return other.key == key && Holder(other.id) == nobody; });
		if(free == nobody && !kept)
			free = seat;
	}
	// Better another player's than none
	if(free == nobody)
		free = LowestOpen();
	return free == nobody ? CouchOutcome() : Tracked([&] { return Take(free, device); });
}

CouchOutcome CouchSeats::Take(int seat, int device)
{
	SetIdleAside();
	const QList<int> first = PlayerOne();
	if(first == QList<int>{device})
		player_one_without = true;
	aside.remove(device);
	player_one.remove(device);
	seats[seat] = {.state = ps5 ? State::ChoosingAccount : State::Joining, .device = device};
	CouchOutcome outcome;
	if(!ps5)
		outcome.commands.append(Join(seat));
	return outcome;
}

CouchCommand CouchSeats::Join(int seat) const
{
	const CouchPad *pad = Pad(seats[seat].device);
	return {CouchCommand::Kind::Join, seat, seats[seat].account, pad ? pad->kind : CouchPad::Kind::Other};
}

int CouchSeats::SeatOf(const QString &account) const
{
	for(int seat = 1; seat < count; seat++)
		if(seats[seat].state != State::Open && !account.isEmpty() && seats[seat].account == account)
			return seat;
	return nobody;
}

CouchSeats::Account CouchSeats::Availability(const QString &account, int seat) const
{
	if(account == host_account)
		return Account::Host;
	if(unrecognised.contains(account))
		return Account::Unrecognised;
	const int other = SeatOf(account);
	return other != nobody && other != seat ? Account::Seated : Account::Available;
}

CouchOutcome CouchSeats::ChooseAccount(int seat, const QString &account)
{
	if(!Added(seat) || seats[seat].state != State::ChoosingAccount || account.isEmpty() || Availability(account, seat) != Account::Available)
		return {};
	seats[seat].state = State::Joining;
	seats[seat].account = account;
	return {{Join(seat)}, {}, {}};
}

void CouchSeats::Open(int seat)
{
	const int device = seats[seat].device;
	seats[seat] = {};
	player_one.remove(device);
	if(Taken() > 0 || keyboard_alone)
	{
		if(device == keyboard)
			return;
		// Doesn't start to play as player one in the middle of their game
		if(Find(device))
			aside.insert(device);
		return;
	}
	// Nobody shares anymore, so they are all player one's again
	player_one_without = false;
	aside = QSet<int>(asking.begin(), asking.end());
	SetReservedAside();
}

CouchOutcome CouchSeats::Cancel(int seat)
{
	return Tracked([&] { return Leave(seat); });
}

CouchOutcome CouchSeats::Leave(int seat)
{
	if(!Added(seat) || seats[seat].state == State::Open)
		return {};
	const State state = seats[seat].state;
	Open(seat);
	CouchOutcome outcome;
	if(state != State::ChoosingAccount && state != State::Rejoining)
		outcome.commands.append({CouchCommand::Kind::Remove, seat});
	if(state == State::Ready || state == State::Rejoining)
		outcome.notices.append({CouchNotice::Kind::Left, seat});
	return outcome;
}

CouchOutcome CouchSeats::Announced(int seat)
{
	if(!ps5 && Added(seat) && seats[seat].state == State::Joining)
		seats[seat].state = State::PickingOnConsole;
	return {};
}

CouchOutcome CouchSeats::Confirmed(int seat, int color)
{
	if(!Added(seat))
		return {};
	CouchSeat &taken = seats[seat];
	switch(taken.state)
	{
		case State::Joining:
		case State::PickingOnConsole:
		case State::Passcode:
			taken.state = State::Ready;
			taken.retry = false;
			taken.color = color;
			taken.rejoin = false;
			used = true;
			return {{}, {{.kind = CouchNotice::Kind::Joined, .seat = seat, .account = taken.account}}, {seat}};
		case State::Ready:
			taken.color = color;
			break;
		default:
			break;
	}
	return {};
}

void CouchSeats::PasscodeNeeded(int seat, bool retry)
{
	if(!Added(seat) || (seats[seat].state != State::Joining && seats[seat].state != State::Passcode))
		return;
	seats[seat].state = State::Passcode;
	seats[seat].retry = retry;
}

void CouchSeats::PasscodeSent(int seat)
{
	if(Added(seat) && seats[seat].state == State::Passcode)
		seats[seat].state = State::Joining;
}

CouchOutcome CouchSeats::Failed(int seat, CouchNotice::Failure failure, uint32_t status)
{
	if(!Added(seat) || seats[seat].state == State::Open || seats[seat].state == State::ChoosingAccount || seats[seat].state == State::Rejoining)
		return {};
	if(failure == CouchNotice::Failure::UnknownAccount && !seats[seat].account.isEmpty())
		unrecognised.insert(seats[seat].account);
	return Tracked([&]() -> CouchOutcome {
		Open(seat);
		return {{}, {{.kind = CouchNotice::Kind::JoinFailed, .seat = seat, .failure = failure, .status = status}}, {}};
	});
}

CouchOutcome CouchSeats::Dropped(int seat)
{
	if(!Added(seat) || seats[seat].state == State::Open || seats[seat].state == State::ChoosingAccount || seats[seat].state == State::Rejoining)
		return {};
	return Tracked([&]() -> CouchOutcome {
		Open(seat);
		return {{}, {{CouchNotice::Kind::Left, seat}}, {}};
	});
}

CouchOutcome CouchSeats::JoinTimedOut(int seat)
{
	if(!AwaitsPs4(seat))
		return {};
	CouchOutcome outcome = Cancel(seat);
	outcome.notices = {{.kind = CouchNotice::Kind::JoinFailed, .seat = seat, .failure = CouchNotice::Failure::TimedOut}};
	return outcome;
}

void CouchSeats::ColorChanged(int seat, int color)
{
	if(Added(seat) && seats[seat].state != State::Open)
		seats[seat].color = color;
}

CouchOutcome CouchSeats::ConnectionLost()
{
	return Tracked([&] {
		for(CouchSeat &seat : seats)
		{
			seat.rejoin = seat.rejoin || seat.state == State::Ready;
			if(seat.rejoin)
				seat.state = State::Rejoining;
			seat.retry = false;
		}
		return CouchOutcome();
	});
}

CouchOutcome CouchSeats::ConnectionBack()
{
	return Tracked([&] {
		CouchOutcome outcome;
		for(int seat = 1; seat < count; seat++)
		{
			if(seats[seat].state != State::Rejoining)
				continue;
			seats[seat].state = State::Joining;
			outcome.commands.append(Join(seat));
		}
		return outcome;
	});
}

void ControllerTwins::Changed(int device, const QString &key, uint32_t has, uint32_t buttons, uint64_t now_us)
{
	Tick(now_us);
	// What it held when it came isn't a press
	const uint32_t pressed = devices.contains(device) ? buttons & ~devices[device].buttons : 0;
	devices[device] = {key, has, buttons};
	for(auto other = devices.cbegin(); pressed && other != devices.cend(); ++other)
	{
		if(other.key() == device || other->key != key)
			continue;
		Pair &pair = pairs[Of(device, other.key())];
		bool matched = false;
		for(uint32_t left = pressed & other->has; left && !pair.distinct; left &= left - 1)
		{
			const uint32_t button = left & ~(left - 1);
			const auto same = std::ranges::find_if(pair.open, [=](const Press &press) { return press.device != device && press.button == button; });
			if(same == pair.open.end())
			{
				pair.open.append({device, button, now_us});
				continue;
			}
			matched = matched || now_us <= same->at + same_us;
			pair.open.erase(same);
		}
		pair.matched += matched;
	}
}

void ControllerTwins::Forget(int device)
{
	devices.remove(device);
	pairs.removeIf([device](const auto &pair) { return pair.key().first == device || pair.key().second == device; });
}

void ControllerTwins::Tick(uint64_t now_us)
{
	for(Pair &pair : pairs)
	{
		if(std::ranges::none_of(pair.open, [now_us](const Press &press) { return now_us > press.at + window_us; }))
			continue;
		pair.distinct = true;
		for(const Press &press : std::as_const(pair.open))
			lone[press.device] |= press.button;
		pair.open.clear();
	}
}

bool ControllerTwins::Waiting() const
{
	return std::ranges::any_of(pairs, [](const Pair &pair) { return !pair.open.isEmpty(); });
}

int ControllerTwins::Matched(int one, int other) const
{
	const Pair pair = pairs.value(Of(one, other));
	return pair.distinct ? 0 : pair.matched;
}

void MirroredClaims::SeatedPressed(uint64_t now_us)
{
	seated.append(now_us);
	if(seated.size() > 16)
		seated.removeFirst();
}

void MirroredClaims::Hold(int device, uint64_t now_us)
{
	if(std::ranges::find(held, device, &Held::device) == held.end())
		held.append({device, now_us});
}

void MirroredClaims::Forget(int device)
{
	held.removeIf([device](const Held &claim) { return claim.device == device; });
}

QList<int> MirroredClaims::Release(uint64_t now_us)
{
	QList<int> stand;
	held.removeIf([&](const Held &claim) {
		if(now_us < claim.at + window_us)
			return false;
		const bool mirrored = std::ranges::any_of(seated, [&claim](uint64_t at) {
			return (at > claim.at ? at - claim.at : claim.at - at) <= window_us;
		});
		if(!mirrored)
			stand.append(claim.device);
		return true;
	});
	return stand;
}
