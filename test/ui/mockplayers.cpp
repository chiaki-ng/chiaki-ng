// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "mockplayers.h"

using State = CouchSeat::State;

MockPlayers::MockPlayers(QStringList *calls, bool ps5, QObject *parent)
	: QObject(parent), calls(calls), accounts({"tester", "Rin", "Sam", "Guest"})
{
	Start(ps5);
}

void MockPlayers::Start(bool on_ps5)
{
	ps5 = on_ps5;
	couch = std::make_unique<CouchSeats>(ps5, "1");
	couch->SetKeyboard(true, "Keyboard");
	couch->SetPads({{1, "0x054c:0x0ce6", "DualSense Wireless Controller", CouchPad::Kind::DualSense},
		{2, "0x045e:0x0b13", "Xbox Wireless Controller", CouchPad::Kind::Other},
		{3, "0x054c:0x09cc", "DualShock 4 Wireless Controller", CouchPad::Kind::DualShock4}});
	emit Changed();
}

void MockPlayers::usePs4()
{
	Start(false);
}

void MockPlayers::connectPads(const QString &names)
{
	QList<CouchPad> pads;
	int id = 0;
	for(const QString &name : names.split(',', Qt::SkipEmptyParts))
	{
		id++;
		// A gap keeps the numbers of those after it
		if(name != "-")
			pads.append({id, "0x1234:" + name, name, CouchPad::Kind::Other});
	}
	Apply(couch->SetPads(pads));
}

void MockPlayers::setAccounts(const QString &names)
{
	accounts = names.split(',', Qt::SkipEmptyParts);
	emit Changed();
}

int MockPlayers::Waiting(State state) const
{
	for(int seat = 1; seat < CouchSeats::count; seat++)
		if(couch->Seat(seat).state == state)
			return seat;
	return 0;
}

QVariantList MockPlayers::Seats() const
{
	static const char *const names[] = {"open", "account", "joining", "tv", "passcode", "ready", "rejoining"};
	QVariantList list;
	const QList<int> first = couch->PlayerOne();
	list.append(QVariantMap{{"seat", 0}, {"state", "host"}, {"controller", first.size() == 1 ? couch->Name(first[0]) : QString()}, {"controllers", first.size()},
		{"vidpid", first.size() == 1 ? couch->Pad(first[0])->key : QString()}, {"keyboard", couch->KeyboardSeat() == 0}, {"account", QString()}, {"color", -1}, {"canPick", available}});
	for(int seat = 1; seat < CouchSeats::count; seat++)
	{
		const CouchSeat &taken = couch->Seat(seat);
		const bool open = taken.state == State::Open, keyboard = !open && taken.device == CouchSeats::keyboard;
		list.append(QVariantMap{{"seat", seat}, {"state", names[static_cast<int>(taken.state)]}, {"controller", open ? QString() : couch->Name(taken.device)},
			{"controllers", open || keyboard ? 0 : 1}, {"vidpid", taken.state == State::Ready && !keyboard ? couch->Pad(taken.device)->key : QString()},
			{"keyboard", keyboard}, {"account", accounts.value(taken.account.toInt() - 1)}, {"color", taken.color}, {"canPick", available && couch->CanPick(seat)}});
	}
	return list;
}

QVariantList MockPlayers::controllerOptions(int seat) const
{
	QVariantList list;
	for(const CouchSeats::Option &option : couch->Options(seat))
		list.append(QVariantMap{{"id", option.pad.id}, {"name", option.pad.name}, {"holder", option.holder}, {"available", option.available}});
	return list;
}

void MockPlayers::chooseController(int seat, int id)
{
	*calls << QStringLiteral("chooseController(%1,%2)").arg(seat).arg(id);
	picking = -1;
	Apply(couch->Choose(seat, id));
}

QVariantList MockPlayers::accountOptions(int seat) const
{
	static const char *const states[] = {"available", "host", "seated", "unrecognised"};
	QVariantList list;
	for(int i = 0; i < accounts.size(); i++)
	{
		const QString id = QString::number(i + 1);
		list.append(QVariantMap{{"id", id}, {"name", accounts[i]}, {"state", states[static_cast<int>(couch->Availability(id, seat))]}, {"seat", couch->SeatOf(id)}});
	}
	return list;
}

void MockPlayers::chooseAccount(int seat, const QString &id)
{
	*calls << QStringLiteral("chooseAccount(%1,%2)").arg(seat).arg(id);
	Apply(couch->ChooseAccount(seat, id));
}

void MockPlayers::enterPasscode(int seat, const QString &passcode)
{
	*calls << QStringLiteral("enterPasscode(%1,%2)").arg(seat).arg(passcode);
	couch->PasscodeSent(seat);
	Apply({});
}

void MockPlayers::leave(int seat)
{
	*calls << QStringLiteral("leave(%1)").arg(seat);
	Apply(couch->Cancel(seat));
}

void MockPlayers::confirm(int seat, int color)
{
	Apply(couch->Confirmed(seat, color));
}

void MockPlayers::askPasscode(int seat, bool retry)
{
	couch->PasscodeNeeded(seat, retry);
	Apply({});
}

void MockPlayers::dismissNotice(int id)
{
	notices.removeIf([id](const QVariant &notice) { return notice.toMap().value("id").toInt() == id; });
	emit NoticesChanged();
}

// Nobody presses anything here that would tell two of a kind apart
bool MockPlayers::NewControllerUnsure() const
{
	const CouchPad *pad = couch->Pad(NewController());
	for(int seat = 1; pad && seat < CouchSeats::count; seat++)
		if(const CouchPad *taken = couch->Pad(couch->Seat(seat).device); taken && couch->Seat(seat).state != State::Open && taken->key == pad->key)
			return true;
	return false;
}

QString MockPlayers::navigators() const
{
	QList<int> ids = couch->Navigators(question_open, settings_seat, covered).values();
	std::ranges::sort(ids);
	QStringList names;
	for(const int id : std::as_const(ids))
		names.append(QString::number(id));
	return names.join(',');
}

void MockPlayers::SetPicking(int seat)
{
	picking = seat;
	emit Changed();
}

void MockPlayers::Apply(const CouchOutcome &outcome)
{
	for(const CouchNotice &notice : outcome.notices)
	{
		const QString hidden = QStringLiteral("Player %1 changed").arg(notice.seat + 1);
		const QString name = accounts.value(notice.account.toInt() - 1);
		notices.append(QVariantMap{{"id", ++next_notice}, {"text", name.isEmpty() ? hidden + "\nThe console didn't answer in time." : name + " joined"}, {"hiddenText", hidden}, {"color", couch->Seat(notice.seat).color}});
	}
	if(!outcome.notices.isEmpty())
		emit NoticesChanged();
	// As StreamPlayers does
	if(settings_seat >= 0 && (outcome.inputs.contains(settings_seat) || Seats()[settings_seat].toMap()["vidpid"].toString().isEmpty()))
		settings_seat = -1;
	emit Changed();
	emit NavigatorsChanged();
}
