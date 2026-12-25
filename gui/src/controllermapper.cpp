// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "controllermapper.h"

#include <QPointF>

#include <algorithm>
#include <cstdlib>

struct Control
{
	const char *key;
	const char *label;
};

// In the order a person goes through a controller
static constexpr Control all_controls[] = {
	{"lefttrigger", QT_TRANSLATE_NOOP("ControllerMapper", "L2")},
	{"leftshoulder", QT_TRANSLATE_NOOP("ControllerMapper", "L1")},
	{"back", QT_TRANSLATE_NOOP("ControllerMapper", "Create")},
	{"dpup", QT_TRANSLATE_NOOP("ControllerMapper", "D-Pad Up")},
	{"dpleft", QT_TRANSLATE_NOOP("ControllerMapper", "D-Pad Left")},
	{"dpright", QT_TRANSLATE_NOOP("ControllerMapper", "D-Pad Right")},
	{"dpdown", QT_TRANSLATE_NOOP("ControllerMapper", "D-Pad Down")},
	{"leftstick", QT_TRANSLATE_NOOP("ControllerMapper", "L3")},
	{"guide", QT_TRANSLATE_NOOP("ControllerMapper", "PS")},
	{"touchpad", QT_TRANSLATE_NOOP("ControllerMapper", "Touchpad")},
	// Only for a player's buttons, as SDL's mappings have nothing of the kind
	{"touchpadleft", QT_TRANSLATE_NOOP("ControllerMapper", "Touchpad Left Half")},
	{"touchpadright", QT_TRANSLATE_NOOP("ControllerMapper", "Touchpad Right Half")},
	{"misc1", QT_TRANSLATE_NOOP("ControllerMapper", "Mute")},
	{"righttrigger", QT_TRANSLATE_NOOP("ControllerMapper", "R2")},
	{"rightshoulder", QT_TRANSLATE_NOOP("ControllerMapper", "R1")},
	{"start", QT_TRANSLATE_NOOP("ControllerMapper", "Options")},
	{"y", QT_TRANSLATE_NOOP("ControllerMapper", "Triangle")},
	{"x", QT_TRANSLATE_NOOP("ControllerMapper", "Square")},
	{"b", QT_TRANSLATE_NOOP("ControllerMapper", "Circle")},
	{"a", QT_TRANSLATE_NOOP("ControllerMapper", "Cross")},
	{"rightstick", QT_TRANSLATE_NOOP("ControllerMapper", "R3")},
	{"leftx", QT_TRANSLATE_NOOP("ControllerMapper", "Left Stick X")},
	{"lefty", QT_TRANSLATE_NOOP("ControllerMapper", "Left Stick Y")},
	{"rightx", QT_TRANSLATE_NOOP("ControllerMapper", "Right Stick X")},
	{"righty", QT_TRANSLATE_NOOP("ControllerMapper", "Right Stick Y")}};

static bool IsControl(const QString &key)
{
	return std::ranges::any_of(all_controls, [&key](const Control &control) { return key == QLatin1String(control.key); });
}

static bool IsStick(const QString &key)
{
	return key == "leftx" || key == "lefty" || key == "rightx" || key == "righty";
}

// "+a2", "-a2" and "a2~" are all the same axis
static QString Plain(QString input)
{
	while(input.startsWith('+') || input.startsWith('-'))
		input.remove(0, 1);
	if(input.endsWith('~'))
		input.chop(1);
	return input;
}

static bool IsAxis(const QString &input)
{
	return Plain(input).startsWith('a');
}

static bool IsHalf(const QString &input)
{
	return input.startsWith('+') || input.startsWith('-');
}

// Whether moving or pressing one is the other as well: the two halves of an axis are apart, the whole has both
static bool Overlaps(const QString &one, const QString &other)
{
	return Plain(one) == Plain(other) && !(IsHalf(one) && IsHalf(other) && one[0] != other[0]);
}

// How the controller's own mapping names the whole of a stick's axis ("a1" or "a1~"), or nothing for other axes
static QString StickAxis(const ControllerInputs &defaults, const QString &input)
{
	for(auto it = defaults.cbegin(); it != defaults.cend(); ++it)
	{
		// "+leftx" is half of that stick
		const bool half = IsHalf(it.key());
		if(!IsStick(half ? it.key().mid(1) : it.key()))
			continue;
		for(const QString &known : it.value())
			if(IsAxis(known) && Plain(known) == Plain(input))
				return half || IsHalf(known) ? Plain(known) : known;
	}
	return {};
}

// An axis as something that can be pressed. A stick rests in the middle, where its whole axis counts as pressed
static QString PressedAxis(const ControllerInputs &defaults, const QString &input)
{
	if(!IsAxis(input))
		return input;
	if(!StickAxis(defaults, input).isEmpty())
		return IsHalf(input) ? input : '+' + Plain(input);
	for(const char *trigger : {"lefttrigger", "righttrigger"})
		if(defaults.value(trigger).contains(Plain(input)))
			return Plain(input);
	return input;
}

bool IsControllerInput(const QString &key)
{
	return key != "crc" && key != "platform" && key != "type" && key != "face" && key != "hint" && !key.startsWith("sdk");
}

ControllerMapping ControllerMapping::Read(const QString &text)
{
	const QStringList parts = text.split(u',');
	ControllerMapping result{.guid = parts.value(0), .name = parts.value(1)};
	for(const QString &entry : parts.mid(2))
	{
		const QString key = entry.section(':', 0, 0);
		// A hint has a value of its own: "hint:!SDL_GAMECONTROLLER_USE_BUTTON_LABELS:=1"
		const QString value = entry.section(':', 1);
		if(value.isEmpty())
			continue;
		QStringList &values = result.entries[key];
		// Which older versions saved as two hints
		if(key == "hint" && value.startsWith('=') && !values.isEmpty())
			values.last() += ':' + value;
		else
			values.append(value);
	}
	return result;
}

QString ControllerMapping::Saved() const
{
	QStringList parts{name};
	for(auto it = entries.cbegin(); it != entries.cend(); ++it)
		for(const QString &value : it.value())
			parts.append(it.key() + ':' + value);
	return parts.join(',');
}

ControllerInputs ParseControllerInputs(const QString &mapping)
{
	ControllerInputs result = ControllerMapping::Read(mapping).entries;
	result.removeIf([](const std::pair<const QString &, QStringList &> &entry) { return !IsControllerInput(entry.first); });
	return result;
}

ControllerInputs SwapFaceButtons(const ControllerInputs &inputs)
{
	static const QHash<QString, QString> other = {{"a", "b"}, {"b", "a"}, {"x", "y"}, {"y", "x"}};
	ControllerInputs result;
	for(auto it = inputs.cbegin(); it != inputs.cend(); ++it)
		result.insert(other.value(it.key(), it.key()), it.value());
	return result;
}

QString RepairControllerMapping(const QString &saved, const QString &original)
{
	const ControllerInputs defaults = ParseControllerInputs(original);
	ControllerMapping mapping = ControllerMapping::Read(',' + saved);
	for(auto it = mapping.entries.begin(); it != mapping.entries.end(); ++it)
	{
		if(!IsControl(it.key()) || IsStick(it.key()))
			continue;
		for(QString &input : it.value())
			input = PressedAxis(defaults, input);
	}
	return mapping.Saved();
}

QStringList HeldControls(const ChiakiControllerState &input)
{
	static constexpr std::pair<uint32_t, const char *> buttons[] = {
		{CHIAKI_CONTROLLER_BUTTON_CROSS, "a"}, {CHIAKI_CONTROLLER_BUTTON_MOON, "b"}, {CHIAKI_CONTROLLER_BUTTON_BOX, "x"}, {CHIAKI_CONTROLLER_BUTTON_PYRAMID, "y"},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT, "dpleft"}, {CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT, "dpright"},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_UP, "dpup"}, {CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN, "dpdown"},
		{CHIAKI_CONTROLLER_BUTTON_L1, "leftshoulder"}, {CHIAKI_CONTROLLER_BUTTON_R1, "rightshoulder"},
		{CHIAKI_CONTROLLER_BUTTON_L3, "leftstick"}, {CHIAKI_CONTROLLER_BUTTON_R3, "rightstick"},
		{CHIAKI_CONTROLLER_BUTTON_OPTIONS, "start"}, {CHIAKI_CONTROLLER_BUTTON_SHARE, "back"},
		{CHIAKI_CONTROLLER_BUTTON_TOUCHPAD, "touchpad"}, {CHIAKI_CONTROLLER_BUTTON_PS, "guide"}};
	const auto &state = input.state();
	QStringList held;
	for(const auto &[button, key] : buttons)
		if(state.buttons & button)
			held.append(QLatin1String(key));
	if(state.l2 > 60)
		held.append("lefttrigger");
	if(state.r2 > 60)
		held.append("righttrigger");
	for(const auto &[value, key] : {std::pair<int, const char *>{state.left_x, "leftx"}, {state.left_y, "lefty"}, {state.right_x, "rightx"}, {state.right_y, "righty"}})
		if(std::abs(value) > 16000)
			held.append(QLatin1String(key));
	return held;
}

QString ControllerAxisInput(QHash<int, int> &rest, int axis, int value)
{
	const QString name = QStringLiteral("a%1").arg(axis);
	auto it = rest.constFind(axis);
	if(it == rest.cend())
		// The first report is where it rests, unless it is already well on its way
		it = rest.insert(axis, value < -24000 ? -32768 : 0);
	if(std::abs(value - *it) <= 16000)
		return {};
	if(*it != 0)
		return name;
	return (value < 0 ? '-' : '+') + name;
}

ControllerMapper::ControllerMapper(QObject *parent)
	: QObject(parent)
	, artwork(ControllerArtwork::For({}, {}))
{
	timer.setInterval(30);
	connect(&timer, &QTimer::timeout, this, &ControllerMapper::Tick);
}

void ControllerMapper::Load(const QString &vidpid, const QString &name, const ControllerInputs &new_inputs, const ControllerInputs &new_defaults, bool label,
	const QStringList &new_only, int new_player)
{
	only = new_only;
	player = new_player;
	artwork = ControllerArtwork::For(vidpid, name);
	by_label = label;
	inputs = loaded = before = new_inputs;
	defaults = new_defaults;
	touchpad_hidden = MovesTouchpad();
	held.clear();
	stuck.clear();
	pressed.clear();
	changed.clear();
	notice.clear();
	question.clear();
	can_undo = false;
	emit controllerChanged();
	emit mappingChanged();
	emit pressedChanged();
	// The press that chose this controller isn't for the screen that opens
	target.clear();
	SetState(State::Settling);
}

void ControllerMapper::Unload()
{
	target.clear();
	SetState(State::Idle);
	held.clear();
	if(!pressed.isEmpty())
	{
		pressed.clear();
		emit pressedChanged();
	}
}

void ControllerMapper::Flush()
{
	if(inputs == loaded || !question.isEmpty())
		return;
	loaded = inputs;
	emit saveWanted();
	UpdatePressed();
}

int ControllerMapper::ControlCount() const
{
	return static_cast<int>(std::ranges::count_if(all_controls, [this](const Control &control) { return Offered(QLatin1String(control.key)); }));
}

bool ControllerMapper::MovesTouchpad() const
{
	return !has_touchpad && only.isEmpty() && inputs.value(QStringLiteral("touchpad")).isEmpty();
}

QString ControllerMapper::Label(const QString &control) const
{
	if(MovesTouchpad())
	{
		if(control == QLatin1String("back"))
			return tr("Touchpad");
		if(control == QLatin1String("misc1"))
			return tr("Create");
	}
	return ControlLabel(control);
}

bool ControllerMapper::Offered(const QString &control) const
{
	if(control == QLatin1String("touchpad") && touchpad_hidden)
		return false;
	if(control.startsWith(QLatin1String("touchpad")) && control != QLatin1String("touchpad"))
		return only.contains(control);
	return IsControl(control) && (only.isEmpty() || only.contains(control));
}

QString ControllerMapper::ControlLabel(const QString &control)
{
	for(const Control &entry : all_controls)
		if(control == QLatin1String(entry.key))
			return tr(entry.label);
	return control;
}

QString ControllerMapper::ListeningLabel() const
{
	return Label(target);
}

// Where on the controller an input is, by the mapping it came with
QString ControllerMapper::Spot(const QString &input) const
{
	for(auto it = defaults.cbegin(); it != defaults.cend(); ++it)
		for(const QString &known : it.value())
			if(Overlaps(known, input))
				return ControllerSpot::Of(it.key(), artwork.family, by_label);
	return {};
}

QString ControllerMapper::InputLabel(const QString &input) const
{
	const QString stick = StickAxis(defaults, input);
	if(IsHalf(input) && !stick.isEmpty())
	{
		const QString spot = Spot(input);
		const bool left = spot.startsWith("left"), low = input.startsWith('-') != stick.endsWith('~');
		if(spot.endsWith('x'))
			return left ? (low ? tr("Left Stick Left") : tr("Left Stick Right")) : (low ? tr("Right Stick Left") : tr("Right Stick Right"));
		if(spot.endsWith('y'))
			return left ? (low ? tr("Left Stick Up") : tr("Left Stick Down")) : (low ? tr("Right Stick Up") : tr("Right Stick Down"));
	}
	const QString name = ControllerSpot::Name(Spot(input), artwork.family);
	if(!name.isEmpty())
		return name;
	const QString plain = Plain(input);
	const QString number = plain.mid(1);
	if(plain.startsWith('b'))
		return tr("Button %1").arg(number.toInt() + 1);
	if(plain.startsWith('a'))
		return tr("Axis %1").arg(number.toInt() + 1);
	switch(number.section('.', 1).toInt())
	{
		case 1: return tr("Hat Up");
		case 2: return tr("Hat Right");
		case 4: return tr("Hat Down");
		case 8: return tr("Hat Left");
		default: return input;
	}
}

QVariantList ControllerMapper::Controls() const
{
	QVariantList result;
	for(const Control &control : all_controls)
	{
		const QString key = QLatin1String(control.key);
		if(!Offered(key))
			continue;
		const QStringList own = inputs.value(key);
		QStringList labels, symbols;
		for(const QString &input : own)
		{
			labels.append(InputLabel(input));
			symbols.append(ControllerSpot::Symbol(Spot(input), artwork.family));
		}
		const std::optional<QPointF> point = own.isEmpty() ? std::nullopt : artwork.Find(Spot(own.first()));
		result.append(QVariantMap{{"key", key}, {"label", Label(key)},
			{"symbol", ControllerSpot::Symbol(key, ControllerFamily::PlayStation)}, {"inputs", labels}, {"symbols", symbols}, {"placed", point.has_value()},
			{"x", point ? point->x() : 0}, {"y", point ? point->y() : 0}, {"changed", changed.contains(key)}});
	}
	return result;
}

void ControllerMapper::Change(ControllerInputs next, const QStringList &new_changed, const QString &new_notice, bool undoable)
{
	before = inputs;
	can_undo = undoable && next != inputs;
	inputs = next;
	changed = new_changed;
	notice = new_notice;
	// Without these the menus can't be used the way they were
	static const std::pair<const char *, const char *> needed[] = {
		{"a", QT_TR_NOOP("you can't choose anything in the app's menus with this controller")},
		{"b", QT_TR_NOOP("you can't go back in the app's menus with this controller")},
		{"start", QT_TR_NOOP("you can't use a page's main button, such as Save Report, with this controller")},
		{"dpup", QT_TR_NOOP("only the left stick moves through the app's menus")},
		{"dpdown", QT_TR_NOOP("only the left stick moves through the app's menus")},
		{"dpleft", QT_TR_NOOP("only the left stick moves through the app's menus")},
		{"dpright", QT_TR_NOOP("only the left stick moves through the app's menus")}};
	QStringList lost, reasons;
	// A player's own buttons are only for the stream
	for(const auto &[key, reason] : needed)
	{
		if(ForPlayer())
			break;
		if(loaded.value(key).isEmpty() || !inputs.value(key).isEmpty())
			continue;
		lost.append(Label(key));
		if(!reasons.contains(tr(reason)))
			reasons.append(tr(reason));
	}
	question = lost.isEmpty() ? QString() : tr("Without a button for %1, %2. Save it anyway?").arg(lost.join(", "), reasons.join(", "));
	emit mappingChanged();
	UpdatePressed();
	// SDL would never see a button let go of that gets another job while it is held
	if(inputs != loaded && question.isEmpty())
		SetState(State::Settling);
}

void ControllerMapper::Say(const QString &text)
{
	notice = text;
	emit mappingChanged();
}

void ControllerMapper::SetHint(const QString &text)
{
	if(hint == text)
		return;
	hint = text;
	emit hintChanged();
}

void ControllerMapper::Assign(const QString &control, const QString &given, int slot)
{
	if(!Offered(control) || given.isEmpty() || !question.isEmpty())
		return;
	const bool stick = IsStick(control);
	// A button on a stick would hold it at one end, and so would a trigger
	const QString input = stick ? StickAxis(defaults, given) : PressedAxis(defaults, given);
	if(input.isEmpty())
	{
		Say(tr("%1 needs a stick, not a button. Turn on \"Sticks can be mapped\" and move one.").arg(Label(control)));
		return;
	}
	ControllerInputs next = inputs;
	// What this control loses to make room
	QString replaced;
	if(slot < next.value(control).size())
		replaced = next.value(control).at(slot);
	if(replaced == input)
		return;
	const auto same = [&input](const QString &known) { return Overlaps(known, input); };
	const bool own = std::ranges::any_of(next.value(control), same) && !same(replaced);
	QStringList losers;
	for(auto it = next.begin(); it != next.end(); ++it)
		if(it.value().removeIf(same) && it.key() != control)
			losers.append(it.key());
	// One control gives up its button for another's: they trade, so neither is left without. A stick and a button
	// have nothing to trade
	const bool traded = losers.size() == 1 && !replaced.isEmpty() && IsControl(losers.first()) && IsStick(losers.first()) == stick
		&& !same(replaced);
	QStringList &buttons = next[control];
	buttons.removeOne(replaced);
	buttons.insert(std::min<qsizetype>(slot, buttons.size()), input);
	if(own && !replaced.isEmpty())
		buttons.append(replaced);
	if(traded)
		next[losers.first()].prepend(replaced);
	next.removeIf([](const std::pair<const QString &, QStringList &> &entry) { return entry.second.isEmpty(); });

	QStringList notes{tr("The %1 button is now %2.").arg(InputLabel(input), Label(control))};
	for(const QString &loser : std::as_const(losers))
	{
		if(!IsControl(loser))
			continue;
		if(traded)
			notes.append(tr("%1 took the %2 button in return.").arg(Label(loser), InputLabel(replaced)));
		else if(next.value(loser).isEmpty())
			notes.append(tr("%1 has no button now.").arg(Label(loser)));
		else
			notes.append(tr("%1 keeps its other button.").arg(Label(loser)));
	}
	Change(next, QStringList{control} + losers, notes.join(' '));
}

void ControllerMapper::clear(const QString &control)
{
	if(!question.isEmpty())
		return;
	cancel();
	if(inputs.value(control).isEmpty())
		return;
	ControllerInputs next = inputs;
	next.remove(control);
	Change(next, {control}, tr("%1 has no button now.").arg(Label(control)));
}

void ControllerMapper::undo()
{
	if(can_undo)
		Change(before, changed, tr("The last change was undone."), false);
}

void ControllerMapper::keep()
{
	if(question.isEmpty())
		return;
	question.clear();
	emit mappingChanged();
	SetState(State::Settling);
}

void ControllerMapper::restoreDefaults()
{
	if(!IsDefault() && question.isEmpty())
		Change(defaults, {}, ForPlayer() ? tr("All buttons do what they do on the controller again.") : tr("All buttons are back to how the controller came."));
}

void ControllerMapper::listen(const QString &control, int slot)
{
	if(Busy() || !Offered(control) || !question.isEmpty())
		return;
	target = control;
	target_slot = slot;
	SetHint({});
	SetState(State::Arming);
}

void ControllerMapper::useSlot(int slot)
{
	if(!IsListening())
		return;
	target_slot = slot;
	emit listeningChanged();
}

void ControllerMapper::cancel()
{
	if(!IsListening())
		return;
	Say(tr("Nothing was changed."));
	SetState(State::Settling);
}

void ControllerMapper::InputPressed(const QString &input)
{
	if(state != State::Listening)
		return;
	// A hat back in the middle or between two directions isn't a button
	if(input.startsWith('h') && !QStringList{"1", "2", "4", "8"}.contains(input.section('.', 1)))
	{
		emit inputWanted(true);
		return;
	}
	if(!sticks && IsHalf(PressedAxis(defaults, input)))
	{
		SetHint(tr("That is a stick. To use it, cancel and turn on \"Sticks can be mapped\"."));
		emit inputWanted(true);
		return;
	}
	taken = input;
	SetState(State::Holding);
}

void ControllerMapper::SetHeld(const QStringList &controls)
{
	if(held == controls)
		return;
	held = controls;
	stuck.removeIf([this](const QString &control) { return !held.contains(control); });
	UpdatePressed();
}

bool ControllerMapper::Released() const
{
	return std::ranges::all_of(held, [this](const QString &control) { return stuck.contains(control); });
}

// SDL still goes by the mapping that was loaded, the screen by the one being made
void ControllerMapper::UpdatePressed()
{
	QStringList next;
	for(const QString &control : std::as_const(held))
		for(const QString &input : loaded.value(control))
			for(auto it = inputs.cbegin(); it != inputs.cend(); ++it)
				if(it.value().contains(input) && !next.contains(it.key()))
					next.append(it.key());
	if(next == pressed)
		return;
	pressed = next;
	emit pressedChanged();
}

void ControllerMapper::SetState(State next)
{
	const bool was_busy = Busy(), was_listening = IsListening(), was_wanted = state == State::Listening;
	state = next;
	since.restart();
	if(Busy())
		timer.start();
	else
		timer.stop();
	if(was_wanted != (state == State::Listening))
		emit inputWanted(state == State::Listening);
	if(state == State::Arming)
	{
		seconds_left = listen_ms / 1000;
		emit secondsLeftChanged();
	}
	if(was_listening != IsListening())
		emit listeningChanged();
	if(was_busy != Busy())
		emit busyChanged();
}

void ControllerMapper::Tick()
{
	switch(state)
	{
		case State::Idle:
			break;
		case State::Arming:
			// The press that asked for this has to end first
			if(Released() && since.elapsed() >= 60)
				SetState(State::Listening);
			else if(since.elapsed() >= stuck_ms)
				stuck = held;
			break;
		case State::Listening:
		{
			if(since.elapsed() >= listen_ms)
			{
				Say(tr("No button was pressed in time, so nothing was changed."));
				SetState(State::Settling);
				break;
			}
			const int left = (listen_ms - static_cast<int>(since.elapsed()) + 999) / 1000;
			if(left != seconds_left)
			{
				seconds_left = left;
				emit secondsLeftChanged();
			}
			break;
		}
		case State::Holding:
			if(since.elapsed() >= hold_ms)
				cancel();
			else if(Released() && !(input_held && input_held(taken)) && since.elapsed() >= 60)
			{
				const QString control = target;
				SetState(State::Settling);
				Assign(control, taken, target_slot);
			}
			break;
		case State::Settling:
			// Something that never lets go mustn't keep the controller from the screen
			if(Released() && since.elapsed() >= 120)
			{
				SetState(State::Idle);
				Flush();
			}
			else if(since.elapsed() >= stuck_ms)
				stuck = held;
			break;
	}
}
