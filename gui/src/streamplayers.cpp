// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "streamplayers.h"
#include "controllermanager.h"
#include "rumbleplayer.h"

#include <libchiaking/detail/users/account_id.hpp>
#include <libchiaking/detail/play/access_code.hpp>
#include <libchiaking/detail/play/controllers.hpp>
#include <libchiaking/detail/play/session.hpp>

#include <algorithm>
#include <utility>

namespace controllers_core = libchiaking::controllers;
namespace play = libchiaking::play;
using controllers_core::SeatNumber;
using State = CouchSeat::State;
using Failure = CouchNotice::Failure;

static constexpr uint8_t trigger_released = 0x05;

static int ColorOf(const controllers_core::SeatLight &light)
{
	return light.red << 16 | light.green << 8 | light.blue;
}

static controllers_core::ControllerKind KindOf(CouchPad::Kind kind)
{
	using controllers_core::ControllerKind;
	switch(kind)
	{
		case CouchPad::Kind::DualSense:
			return ControllerKind::dualsense;
		case CouchPad::Kind::DualShock4:
			return ControllerKind::dualshock4;
		default:
			return ControllerKind::console_default;
	}
}

static CouchPad PadOf(int id, Controller *controller, const QString &nickname)
{
	CouchPad::Kind kind = CouchPad::Kind::Other;
	if(controller->IsDualSense() || controller->IsDualSenseEdge())
		kind = CouchPad::Kind::DualSense;
	else if(controller->IsPS())
		kind = CouchPad::Kind::DualShock4;
	return {id, controller->GetVIDPIDString(), nickname.isEmpty() ? controller->GetType() : nickname, kind};
}

StreamPlayers::StreamPlayers(const Setup &setup, QObject *parent)
	: QObject(parent),
	setup(setup),
	couch(setup.ps5)
{
	couch.SetPlayerOneKey(setup.player_one);
	couch.SetReserved(setup.reserved);
	couch.SetKeyboard(static_cast<bool>(setup.keyboard), tr("Keyboard"));
	for(int seat = 1; seat < seats; seat++)
	{
		routes[seat].rumble = new RumblePlayer([this, seat]() -> QList<RumblePlayer::Target> {
			const int id = routes[seat].device;
			Controller *controller = controllers.value(id);
			if(!controller)
				return {};
			const ControllerTuning own = tunings.value(id);
			// No seat's haptics have a better way: only player one's play on the controller itself
			const bool stands_in = this->setup.haptics_gain > 0 && own.haptic_rumble > 0;
			if(own.rumble <= 0 && !stands_in)
				return {};
			return {{id, controller, stands_in, own.rumble, own.haptic_rumble}};
		}, this);
		routes[seat].patience = new QTimer(this);
		routes[seat].patience->setSingleShot(true);
		routes[seat].patience->setInterval(join_ms);
		connect(routes[seat].patience, &QTimer::timeout, this, [this, seat] { Apply(couch.JoinTimedOut(seat)); });
	}
	ask_timer.setSingleShot(true);
	ask_timer.setInterval(ask_ms);
	connect(&ask_timer, &QTimer::timeout, this, [this] {
		asked = couch.Asking();
		emit Changed();
		emit NavigatorsChanged();
	});
	twins_timer.setSingleShot(true);
	twins_timer.setInterval(static_cast<int>(ControllerTwins::window_us / 1000) + 1);
	connect(&twins_timer, &QTimer::timeout, this, [this] {
		twins.Tick(chiaki_time_now_monotonic_us());
		if(twins.Waiting())
			twins_timer.start();
		CheckCopies();
	});
	stick_timer.setTimerType(Qt::PreciseTimer);
	stick_timer.setInterval(stick_ms);
	connect(&stick_timer, &QTimer::timeout, this, [this] {
		bool needed = false;
		for(int seat = 1; seat < seats; seat++)
		{
			if(!routes[seat].stick.NeedsTick())
				continue;
			Send(seat);
			needed = needed || routes[seat].stick.NeedsTick();
		}
		if(!needed)
			stick_timer.stop();
	});
	claim_timer.setSingleShot(true);
	// Early by a few milliseconds, it would release one connection of a controller without the other
	claim_timer.setTimerType(Qt::PreciseTimer);
	claim_timer.setInterval(static_cast<int>(MirroredClaims::window_us / 1000) + 1);
	connect(&claim_timer, &QTimer::timeout, this, [this] {
		// A press that only one of them made tells them apart
		twins.Tick(chiaki_time_now_monotonic_us());
		int claimed = -1;
		for(const int id : claims.Release(chiaki_time_now_monotonic_us()))
		{
			if(!available)
				continue;
			// One press of the same controller; another one can press again
			if(claimed >= 0 && twins.Alike(id, claimed))
				continue;
			if(MayPick(id))
				chooseController(picking, id);
			else if(picking < 0 && !blocked && couch.MayClaim(id))
				Apply(couch.Claim(id));
			else
				continue;
			claimed = id;
			// Nor is anyone asked about its other connection, also when that question was there already
			const QList<int> others = controllers.keys();
			for(const int other : others)
				if(other != id && twins.Alike(other, id))
					Apply(couch.DontAsk(other));
		}
		if(claims.Waiting())
			claim_timer.start();
	});
}

void StreamPlayers::SetControllers(const QHash<int, Controller *> &next, const QMap<int, ControllerTuning> &next_tunings)
{
	controllers = next;
	tunings = next_tunings;
	QList<int> ids = controllers.keys();
	std::ranges::sort(ids);
	QList<CouchPad> pads;
	for(const int id : std::as_const(ids))
		twins.Changed(id, controllers[id]->GetVIDPIDString(), controllers[id]->GetButtons(), controllers[id]->GetState().state().buttons, chiaki_time_now_monotonic_us());
	for(const int id : std::as_const(ids))
		pads.append(PadOf(id, controllers[id], nicknames.value(controllers[id]->GetVIDPIDString())));
	const CouchOutcome outcome = couch.SetPads(pads);
	Apply(outcome);
}

void StreamPlayers::Forget(int id)
{
	controllers.remove(id);
	last_buttons.remove(id);
	claims.Forget(id);
	twins.Forget(id);
	for(int seat = 1; seat < seats; seat++)
		routes[seat].rumble->Forget(id);
}

QSet<int> StreamPlayers::PlayerOne() const
{
	const QList<int> ids = couch.PlayerOne();
	return {ids.begin(), ids.end()};
}

bool StreamPlayers::MayNavigate(int id) const
{
	return !available || couch.Navigators(question_open, settings_seat, covered).contains(id);
}

int StreamPlayers::Waiting(State state) const
{
	if(available)
		for(int seat = 1; seat < seats; seat++)
			if(couch.Seat(seat).state == state)
				return seat;
	return 0;
}

bool StreamPlayers::GetPasscodeRetry() const
{
	const int seat = GetPasscodeSeat();
	return seat > 0 && couch.Seat(seat).retry;
}

int StreamPlayers::GetNewController() const
{
	// One question at a time, and not while a controller is chosen from the list, where it shows up
	return available && picking < 0 && asked >= 0 && asked == couch.Asking() ? asked : -1;
}

bool StreamPlayers::IsNewControllerUnsure() const
{
	const int id = GetNewController();
	const CouchPad *pad = couch.Pad(id);
	return pad && std::ranges::any_of(seated, [&](int other) {
		const CouchPad *taken = couch.Pad(other);
		return taken && taken->key == pad->key && !twins.Distinct(id, other);
	});
}

QString StreamPlayers::VidPid(int seat) const
{
	const QList<int> ids = seat == 0 ? couch.PlayerOne() : couch.Seat(seat).state == State::Ready ? QList<int>{couch.Seat(seat).device} : QList<int>();
	QString kind;
	for(const int id : ids)
	{
		const CouchPad *pad = couch.Pad(id);
		if(id == CouchSeats::keyboard || !pad || (!kind.isEmpty() && pad->key != kind))
			return {};
		kind = pad->key;
	}
	return kind;
}

QString StreamPlayers::AccountName(const QString &id) const
{
	const auto account = std::ranges::find(setup.accounts, id, &PlayerAccount::id);
	return account == setup.accounts.end() ? QString() : account->name;
}

QVariantList StreamPlayers::GetSeats() const
{
	static const QHash<State, QString> names = {
		{State::Open, "open"}, {State::ChoosingAccount, "account"}, {State::Joining, "joining"}, {State::PickingOnConsole, "tv"},
		{State::Passcode, "passcode"}, {State::Ready, "ready"}, {State::Rejoining, "rejoining"},
	};
	QVariantList list;
	const QList<int> first = couch.PlayerOne();
	list.append(QVariantMap{{"seat", 0}, {"state", "host"}, {"controller", first.size() == 1 ? couch.Name(first[0]) : QString()},
		{"controllers", first.size()}, {"vidpid", VidPid(0)}, {"keyboard", setup.keyboard && couch.KeyboardSeat() == 0}, {"account", QString()}, {"color", -1}, {"canPick", available && !controllerOptions(0).isEmpty()}});
	for(int seat = 1; seat < seats; seat++)
	{
		const CouchSeat &taken = couch.Seat(seat);
		const bool open = taken.state == State::Open;
		const int own = open ? -1 : tunings.value(taken.device).light_bar;
		list.append(QVariantMap{{"seat", seat}, {"state", names[taken.state]}, {"controller", open ? QString() : couch.Name(taken.device)},
			{"controllers", open || taken.device == CouchSeats::keyboard ? 0 : 1}, {"vidpid", VidPid(seat)}, {"keyboard", !open && taken.device == CouchSeats::keyboard}, {"account", AccountName(taken.account)}, {"color", own >= 0 && taken.state == State::Ready ? own : taken.color},
			{"canPick", available && couch.CanPick(seat)}});
	}
	return list;
}

QString StreamPlayers::NoticeText(const CouchNotice &notice, bool names) const
{
	const int player = notice.seat + 1;
	const QString account = names ? AccountName(notice.account) : QString();
	switch(notice.kind)
	{
		case CouchNotice::Kind::Joined:
			return account.isEmpty() ? tr("Player %1 joined").arg(player) : tr("%1 joined as Player %2").arg(account).arg(player);
		case CouchNotice::Kind::Left:
			return tr("Player %1 left").arg(player);
		case CouchNotice::Kind::Disconnected:
			return tr("Player %1's controller disconnected").arg(player);
		case CouchNotice::Kind::Switched:
			return tr("Player %1 switched to %2").arg(QString::number(player), notice.controller);
		case CouchNotice::Kind::JoinFailed:
			break;
	}
	QString why;
	switch(notice.failure)
	{
		case Failure::Refused:
			why = tr("The console refused the join (status %1).").arg(notice.status);
			break;
		case Failure::TimedOut:
			why = tr("The console didn't answer in time.");
			break;
		case Failure::Passcodes:
			why = tr("Three passcodes weren't accepted.");
			break;
		case Failure::UnknownAccount:
			why = tr("This PS5 doesn't recognise that account.");
			break;
		case Failure::NoFreeSeat:
			why = tr("The console has no free seat.");
			break;
		default:
			why = tr("The join couldn't be sent to the console.");
	}
	return tr("Player %1 couldn't join").arg(player) + QLatin1Char('\n') + why;
}

QVariantList StreamPlayers::GetNotices() const
{
	QVariantList list;
	for(const Notice &notice : notices)
		list.append(QVariantMap{{"id", notice.id}, {"text", NoticeText(notice.notice, true)}, {"hiddenText", NoticeText(notice.notice, false)}, {"color", notice.color}});
	return list;
}

void StreamPlayers::dismissNotice(int id)
{
	if(notices.removeIf([id](const Notice &notice) { return notice.id == id; }))
		emit NoticesChanged();
}

void StreamPlayers::SetPicking(int seat)
{
	const int next = seat >= 0 && available && couch.CanPick(seat) ? seat : -1;
	if(next == picking)
		return;
	picking = next;
	openers.clear();
	for(auto it = controllers.cbegin(); it != controllers.cend(); ++it)
		if(it.value()->GetState().state().buttons)
			openers.insert(it.key());
	emit Changed();
}

bool StreamPlayers::MayPick(int id) const
{
	if(picking < 0 || openers.contains(id) || couch.Holder(id) > 0)
		return false;
	const QList<CouchSeats::Option> options = couch.Options(picking);
	return std::ranges::any_of(options, [id](const CouchSeats::Option &option) { return option.pad.id == id && option.available; });
}

void StreamPlayers::SetSettingsSeat(int seat)
{
	const int next = available && seat >= 0 && seat < seats && !VidPid(seat).isEmpty() ? seat : -1;
	if(std::exchange(settings_seat, next) == next)
		return;
	emit Changed();
	emit NavigatorsChanged();
}

void StreamPlayers::SetQuestionOpen(bool open)
{
	if(std::exchange(question_open, open) != open)
		emit NavigatorsChanged();
}

void StreamPlayers::SetCovered(bool next)
{
	if(std::exchange(covered, next) != next)
		emit NavigatorsChanged();
}

QVariantList StreamPlayers::controllerOptions(int seat) const
{
	QVariantList list;
	for(const CouchSeats::Option &option : couch.Options(seat))
		list.append(QVariantMap{{"id", option.pad.id}, {"name", option.pad.name}, {"holder", option.holder}, {"available", option.available}});
	return list;
}

void StreamPlayers::chooseController(int seat, int id)
{
	if(!available)
		return;
	picking = -1;
	Apply(couch.Choose(seat, id));
}

QVariantList StreamPlayers::accountOptions(int seat) const
{
	static const char *const states[] = {"available", "host", "seated", "unrecognised"};
	QVariantList list;
	for(const PlayerAccount &account : setup.accounts)
	{
		const auto state = couch.Availability(account.id, seat);
		list.append(QVariantMap{{"id", account.id}, {"name", account.name}, {"state", states[static_cast<int>(state)]}, {"seat", couch.SeatOf(account.id)}});
	}
	return list;
}

void StreamPlayers::chooseAccount(int seat, const QString &id)
{
	if(available)
		Apply(couch.ChooseAccount(seat, id));
}

void StreamPlayers::enterPasscode(int seat, const QString &passcode)
{
	if(!available || seat < 1 || seat >= seats || couch.Seat(seat).state != State::Passcode)
		return;
	auto code = libchiaking::AccessCode::parse(passcode.toStdString());
	if(!code)
		return;
	const auto session = setup.session();
	if(!session || !session->seats().enter_passcode(*SeatNumber::create(static_cast<uint8_t>(seat)), std::move(*code)))
	{
		// Otherwise the console would wait for it for good
		CouchOutcome outcome = couch.Cancel(seat);
		outcome.notices = {{.kind = CouchNotice::Kind::JoinFailed, .seat = seat, .failure = Failure::NotSent}};
		Apply(outcome);
		return;
	}
	couch.PasscodeSent(seat);
	Apply({});
}

void StreamPlayers::leave(int seat)
{
	if(picking == seat)
		picking = -1;
	Apply(couch.Cancel(seat));
}

void StreamPlayers::newControllerIsPlayerOne()
{
	if(GetNewController() >= 0)
		Apply(couch.AnswerPlayerOne());
}

void StreamPlayers::newControllerIsNewPlayer()
{
	if(GetNewController() >= 0)
		Apply(couch.AnswerNewPlayer());
}

void StreamPlayers::newControllerNotNow()
{
	if(GetNewController() >= 0)
		Apply(couch.AnswerNotNow());
}

void StreamPlayers::Apply(const CouchOutcome &outcome)
{
	CouchOutcome refused;
	QSet<int> inputs = outcome.inputs;
	for(const CouchCommand &command : outcome.commands)
	{
		const auto seat = SeatNumber::create(static_cast<uint8_t>(command.seat));
		const auto session = setup.session();
		if(command.kind == CouchCommand::Kind::Remove)
		{
			if(!session)
				continue;
			SendIdle(command.seat);
			inputs.remove(command.seat);
			static_cast<void>(session->seats().remove_player(*seat));
			continue;
		}
		std::optional<libchiaking::AccountId> account;
		if(!command.account.isEmpty())
			account.emplace(command.account.toULongLong());
		if(!session || !session->seats().add_player(*seat, KindOf(command.controller), account))
			refused.Add(couch.Failed(command.seat, Failure::NotSent));
	}
	for(const CouchNotice &notice : outcome.notices + refused.notices)
	{
		const int id = ++next_notice;
		notices.append({id, notice, notice.seat > 0 ? couch.Seat(notice.seat).color : -1});
		QTimer::singleShot(notice_ms, this, [this, id] { dismissNotice(id); });
		emit NoticesChanged();
	}
	Sync(inputs + refused.inputs);
}

void StreamPlayers::Sync(const QSet<int> &inputs)
{
	if(picking >= 0 && !couch.CanPick(picking))
		picking = -1;
	// Another controller's settings would show there
	if(settings_seat >= 0 && (inputs.contains(settings_seat) || VidPid(settings_seat).isEmpty()))
		settings_seat = -1;
	if(couch.Asking() < 0)
	{
		ask_timer.stop();
		asked = -1;
	}
	else if(couch.Asking() != asked && !ask_timer.isActive())
		ask_timer.start();

	QSet<int> now;
	for(int seat = 1; seat < seats; seat++)
		if(couch.Seat(seat).state != State::Open)
			now.insert(couch.Seat(seat).device);
	const QSet<int> released = std::exchange(seated, now) - now;

	// Everyone lets go before anyone takes over, or a controller two players trade would be told twice
	QList<int> taken;
	for(int seat = 1; seat < seats; seat++)
	{
		const int device = couch.Routed(seat);
		Route &route = routes[seat];
		if(route.device == device)
			continue;
		if(Controller *before = controllers.value(route.device))
		{
			route.rumble->Quiet({route.device, before});
			LetGo(before);
		}
		route.rumble->Forget(route.device);
		route.device = device;
		route.held = true;
		route.leds = static_cast<uint8_t>(seat);
		Controller *after = controllers.value(device);
		route.stick.Configure(after && setup.stick ? setup.stick(after) : StickInput::Config());
		route.stick.Reset();
		if(device >= 0)
			taken.append(seat);
	}
	for(int seat = 1; seat < seats; seat++)
	{
		if(!couch.AwaitsPs4(seat))
			routes[seat].patience->stop();
		else if(!routes[seat].patience->isActive())
			routes[seat].patience->start();
		if(couch.Seat(seat).state == State::Open)
			routes[seat].tilt_correction = true;
		// Nobody plays there now, so nothing may stay held
		if(inputs.contains(seat) && routes[seat].device < 0)
			SendIdle(seat);
	}
	emit RoutingChanged();
	for(const int id : released)
		if(controllers.contains(id))
			emit Released(id);
	for(const int seat : std::as_const(taken))
	{
		if(Controller *controller = controllers.value(routes[seat].device))
		{
			controller->ChangePlayerIndex(routes[seat].leds);
			controller->CorrectTilt(routes[seat].tilt_correction);
			// The microphone is player one's
			controller->SetDualsenseMic(false, false);
		}
		Send(seat);
	}
	for(int seat = 1; seat < seats; seat++)
		Light(seat);
	emit Changed();
	emit NavigatorsChanged();
	CheckCopies();
}

void StreamPlayers::CheckCopies()
{
	const QHash<int, uint32_t> lone = twins.TakeLone();
	QList<int> first = couch.PlayerOne();
	// Those that were taken would be there again if they weren't copies
	for(auto copy = couch.Copies().keyBegin(); copy != couch.Copies().keyEnd(); ++copy)
		if(couch.Holder(*copy) <= 0)
			first.append(*copy);
	QMap<int, int> copies;
	for(auto it = controllers.keyBegin(); it != controllers.keyEnd(); ++it)
		for(const int other : std::as_const(seated))
			if(couch.Holder(*it) <= 0 && twins.Twins(*it, other, first == QList<int>{*it} ? ControllerTwins::needed_for_only : ControllerTwins::needed))
			{
				copies[*it] = other;
				first.removeAll(*it);
			}
	const QMap<int, int> before = couch.Copies();
	if(copies == before)
		return;
	Apply(couch.SetCopies(copies));
	for(auto it = copies.keyBegin(); it != copies.keyEnd(); ++it)
		// The microphone is player one's
		if(Controller *controller = before.contains(*it) ? nullptr : controllers.value(*it))
			controller->SetDualsenseMic(false, false);
	for(auto it = before.keyBegin(); it != before.keyEnd(); ++it)
	{
		if(!controllers.contains(*it) || IsSeated(*it))
			continue;
		emit Released(*it);
		if(lone.contains(*it) && couch.Holder(*it) == 0)
			emit PressedLate(*it, lone[*it]);
	}
}

void StreamPlayers::LetGo(Controller *controller)
{
	const uint8_t clear[10] = {0};
	controller->SetTriggerEffects(trigger_released, clear, trigger_released, clear);
}

void StreamPlayers::Light(int seat)
{
	Controller *controller = controllers.value(routes[seat].device);
	if(!controller)
		return;
	const int own = tunings.value(routes[seat].device).light_bar;
	const int color = own >= 0 ? own : couch.Seat(seat).color;
	if(color < 0)
		return;
	const uint8_t rgb[3] = {static_cast<uint8_t>(color >> 16), static_cast<uint8_t>(color >> 8), static_cast<uint8_t>(color)};
	controller->ChangeLEDColor(rgb);
}

void StreamPlayers::SendIdle(int seat)
{
	ChiakiControllerState idle;
	idle.set_idle();
	if(const auto session = setup.session())
		static_cast<void>(session->controllers().send(*SeatNumber::create(static_cast<uint8_t>(seat)), idle.state()));
}

void StreamPlayers::Send(int seat)
{
	Controller *controller = controllers.value(routes[seat].device);
	const bool keyboard = routes[seat].device == CouchSeats::keyboard && setup.keyboard;
	const auto session = setup.session();
	if(!session || !(controller || keyboard))
		return;
	Route &route = routes[seat];
	ChiakiControllerState state = keyboard ? setup.keyboard() : controller->GetState();
	if(!keyboard && setup.complete)
		setup.complete(controller, state);
	if(!state.state().buttons && !blocked)
		route.held = false;
	if(blocked || route.held)
	{
		state.set_idle();
		route.stick.Reset();
	}
	else if(!keyboard)
	{
		if(const auto own = player_buttons.constFind(seat); own != player_buttons.cend())
			PlayerButtons::Apply(*own, state);
		AdjustSticks(state, tunings.value(route.device).sticks);
		state = route.stick.Apply(state, chiaki_time_now_monotonic_us());
		if(route.stick.NeedsTick() && !stick_timer.isActive())
			stick_timer.start();
	}
	// Last, so the stick's touches and a keyboard's are dropped too
	if(setup.drops_touches && setup.drops_touches())
		PlayerButtons::DropTouchesUnlessClicked(state);
	static_cast<void>(session->controllers().send(*SeatNumber::create(static_cast<uint8_t>(seat)), state.state()));
}

void StreamPlayers::ControllerChanged(int id)
{
	Controller *controller = controllers.value(id);
	if(!controller)
		return;
	const ChiakiControllerState state = controller->GetState();
	twins.Changed(id, controller->GetVIDPIDString(), controller->GetButtons(), state.state().buttons, chiaki_time_now_monotonic_us());
	if(twins.Waiting() && !twins_timer.isActive())
		twins_timer.start();
	CheckCopies();
	CheckClaims(id, state);
	for(int seat = 1; seat < seats; seat++)
		if(routes[seat].device == id)
			Send(seat);
}

void StreamPlayers::KeyboardChanged()
{
	if(const int seat = couch.KeyboardSeat(); seat > 0 && routes[seat].device == CouchSeats::keyboard)
		Send(seat);
}

void StreamPlayers::CheckClaims(int id, const ChiakiControllerState &state)
{
	const uint32_t buttons = state.state().buttons;
	const uint32_t pressed = buttons & ~std::exchange(last_buttons[id], buttons);
	if(!(pressed & CHIAKI_CONTROLLER_BUTTON_OPTIONS) || !available)
		return;
	const uint64_t now = chiaki_time_now_monotonic_us();
	const bool may_pick = MayPick(id);
	if(!may_pick && couch.Holder(id) != CouchSeats::nobody)
		claims.SeatedPressed(now);
	// The one that is being asked about answers the question instead
	else if(may_pick || (picking < 0 && GetNewController() != id && !blocked && couch.MayClaim(id)))
	{
		claims.Hold(id, now);
		claim_timer.start();
	}
}

void StreamPlayers::BlockInput(bool block)
{
	blocked = block;
	for(int seat = 1; seat < seats; seat++)
	{
		routes[seat].held = true;
		if(routes[seat].device >= 0)
			Send(seat);
	}
}

void StreamPlayers::SetRumbleIntensity(float intensity)
{
	for(int seat = 1; seat < seats; seat++)
		routes[seat].rumble->SetIntensity(intensity);
}

void StreamPlayers::Feedback(const controllers_core::ControllerFeedback &feedback)
{
	const int seat = feedback.seat.index();
	if(seat < 1 || seat >= seats)
		return;
	// Its bytes are only there during this call
	if(const auto *haptics = feedback.get<controllers_core::HapticAudio>())
	{
		constexpr size_t frame = 2 * sizeof(int16_t);
		if(setup.haptics_gain > 0 && !haptics->pcm.empty() && haptics->pcm.size() % frame == 0)
			routes[seat].rumble->PushHaptics(reinterpret_cast<const uint8_t *>(haptics->pcm.data()), haptics->pcm.size(), setup.haptics_gain);
		return;
	}
	QMetaObject::invokeMethod(this, [this, feedback] { TakeFeedback(feedback); }, Qt::QueuedConnection);
}

void StreamPlayers::TakeFeedback(const controllers_core::ControllerFeedback &feedback)
{
	const int seat = feedback.seat.index();
	if(const auto *confirmed = feedback.get<controllers_core::SeatConfirmed>())
	{
		Confirmed(seat, ColorOf(confirmed->colour));
		return;
	}
	if(const auto *bar = feedback.get<controllers_core::Lightbar>())
	{
		couch.ColorChanged(seat, ColorOf(bar->colour));
		Light(seat);
		emit Changed();
		return;
	}
	Controller *controller = controllers.value(routes[seat].device);
	if(!controller)
		return;
	if(const auto *rumble = feedback.get<controllers_core::Rumble>())
		routes[seat].rumble->SetConsoleRumble(rumble->left, rumble->right);
	else if(const auto *player = feedback.get<controllers_core::PlayerLeds>())
	{
		routes[seat].leds = player->player;
		controller->ChangePlayerIndex(player->player);
	}
	else if(feedback.get<controllers_core::MotionReset>())
		controller->resetMotionControls();
	else if(const auto *motion = feedback.get<controllers_core::MotionSettings>())
	{
		routes[seat].tilt_correction = motion->tilt_correction != 0;
		controller->CorrectTilt(routes[seat].tilt_correction);
	}
	else if(const auto *effects = feedback.get<controllers_core::TriggerEffects>())
	{
		// Letting go of the triggers counts even while their effects are off
		const bool released = effects->left.mode == trigger_released && effects->right.mode == trigger_released;
		if(released || (triggers_on.load() && tunings.value(routes[seat].device).triggers != TriggerStrength::Off))
			controller->SetTriggerEffects(effects->left.mode, effects->left.parameters.data(), effects->right.mode, effects->right.parameters.data());
	}
}

void StreamPlayers::SessionPlaying(const QString &host_account)
{
	couch.SetHostAccount(host_account);
	available = true;
	Apply(couch.ConnectionBack());
}

void StreamPlayers::SessionLost()
{
	if(!available)
		return;
	available = false;
	picking = -1;
	settings_seat = -1;
	Apply(couch.ConnectionLost());
}

void StreamPlayers::SessionOver()
{
	available = false;
	picking = -1;
	settings_seat = -1;
	for(int seat = 1; seat < seats; seat++)
		routes[seat].rumble->Stop();
	emit Changed();
	emit NavigatorsChanged();
}

void StreamPlayers::PasscodeNeeded(int seat, bool retry)
{
	couch.PasscodeNeeded(seat, retry);
	Apply({});
}

void StreamPlayers::Joined(int seat, int color)
{
	couch.Announced(seat);
	// Black is none yet
	if(color)
		couch.ColorChanged(seat, color);
	Apply({});
}

void StreamPlayers::Confirmed(int seat, int color)
{
	Apply(couch.Confirmed(seat, color));
}

void StreamPlayers::Left(int seat)
{
	Apply(couch.Dropped(seat));
}

void StreamPlayers::Refused(const play::SeatRefusal &refusal)
{
	if(!refusal.seat())
		return;
	using Kind = play::SeatRefusal::Kind;
	Failure failure = Failure::NotSent;
	switch(refusal.kind())
	{
		case Kind::not_sent:
			break;
		case Kind::refused_by_console:
			failure = Failure::Refused;
			break;
		case Kind::passcode_attempts_used:
			failure = Failure::Passcodes;
			break;
		case Kind::timed_out:
			failure = Failure::TimedOut;
			break;
		case Kind::account_not_on_console:
			failure = Failure::UnknownAccount;
			break;
		case Kind::no_free_seat:
			failure = Failure::NoFreeSeat;
			break;
	}
	Apply(couch.Failed(refusal.seat()->index(), failure, refusal.console_status().value_or(0)));
}
