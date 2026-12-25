// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_CONTROLLERMAPPER_H
#define CHIAKI_CONTROLLERMAPPER_H

#include "chiakitypes.h"
#include "controllerartwork.h"

#include <QElapsedTimer>
#include <QMap>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

#include <functional>

// SDL's names for the console's controls, each with the controller's inputs that drive it ("b0", "a4", "h0.1")
using ControllerInputs = QMap<QString, QStringList>;

// One of SDL's mapping strings, "guid,name,a:b0,b:b1,platform:Linux", with all that it says
struct ControllerMapping
{
	QString guid, name;
	// What isn't a button, such as the platform or a hint, is in here too
	ControllerInputs entries;

	static ControllerMapping Read(const QString &text);
	// As it is kept in the settings: without the GUID
	QString Saved() const;
};

// Reads "guid,name,a:b0,b:b1"; what isn't a button is left out
ControllerInputs ParseControllerInputs(const QString &mapping);

// SDL names the face buttons by where they are. Where they count by their labels, a Nintendo controller has them
// the other way around, and these are the names the other way around
ControllerInputs SwapFaceButtons(const ControllerInputs &inputs);

// A saved mapping ("name,a:b0") without a whole stick on a button, which would hold that button down all the time.
// The original tells which axes are sticks
QString RepairControllerMapping(const QString &saved, const QString &original);

bool IsControllerInput(const QString &key);

// SDL's names for what is held in the state the console gets
QStringList HeldControls(const ChiakiControllerState &state);

// The input an axis stands for once it has really been moved and not just trembled: "+a0" or "-a0" for the half of a
// stick, "a4" for what rests at one end as triggers do, and nothing before that
QString ControllerAxisInput(QHash<int, int> &rest, int axis, int value);

// What is being changed about one controller's buttons, and the wait for the button a person wants
class ControllerMapper : public QObject
{
	Q_OBJECT
	Q_PROPERTY(QString picture READ Picture NOTIFY controllerChanged)
	Q_PROPERTY(double aspect READ Aspect NOTIFY controllerChanged)
	// {key, label, symbol, inputs, symbols, placed, x, y, changed}, always in the same order
	Q_PROPERTY(QVariantList controls READ Controls NOTIFY mappingChanged)
	Q_PROPERTY(int controlCount READ ControlCount NOTIFY controllerChanged)
	// A player's own buttons are changed, on top of the controller's: only buttons and triggers, and the menus keep the controller's
	Q_PROPERTY(bool forPlayer READ ForPlayer NOTIFY controllerChanged)
	// Whose they are, from 1 for player one, or 0
	Q_PROPERTY(int player READ Player NOTIFY controllerChanged)
	// The controls whose button is held right now
	Q_PROPERTY(QStringList pressed READ Pressed NOTIFY pressedChanged)
	Q_PROPERTY(QString listening READ Listening NOTIFY listeningChanged)
	Q_PROPERTY(QString listeningLabel READ ListeningLabel NOTIFY listeningChanged)
	Q_PROPERTY(int listeningSlot READ ListeningSlot NOTIFY listeningChanged)
	Q_PROPERTY(int secondsLeft READ SecondsLeft NOTIFY secondsLeftChanged)
	// Why what was moved isn't taken
	Q_PROPERTY(QString hint READ Hint NOTIFY hintChanged)
	// What the menus would lose with the last change, which waits for keep() or undo()
	Q_PROPERTY(QString question READ Question NOTIFY mappingChanged)
	// What the last change did to another control
	Q_PROPERTY(QString notice READ Notice NOTIFY mappingChanged)
	Q_PROPERTY(bool canUndo READ CanUndo NOTIFY mappingChanged)
	Q_PROPERTY(bool isDefault READ IsDefault NOTIFY mappingChanged)

	public:
		static constexpr int listen_ms = 6000;
		static constexpr int hold_ms = 1000;
		// Nobody holds a button for this long to choose something
		static constexpr int stuck_ms = 3000;

		explicit ControllerMapper(QObject *parent = nullptr);

		// With only some controls, those are the ones that can be changed, for a player's own buttons
		void Load(const QString &vidpid, const QString &name, const ControllerInputs &inputs, const ControllerInputs &defaults, bool by_label,
			const QStringList &only = {}, int player = 0);
		void Unload();
		// A change that still waits for the buttons to be let go of is saved now
		void Flush();
		const ControllerInputs &Inputs() const { return inputs; }
		// Whether a stick that is moved is taken
		void SetSticks(bool allowed) { sticks = allowed; }
		// Before Load: without a touchpad, Back is the touchpad button unless the mapping has one
		void SetHasTouchpad(bool has) { has_touchpad = has; }
		// Tells whether an input is still held, for those the console's controls don't show
		void SetInputHeld(std::function<bool(const QString &)> held) { input_held = std::move(held); }

		// From the controller: a button's own number, and which of the console's controls are held
		void InputPressed(const QString &input);
		void SetHeld(const QStringList &controls);

		Q_INVOKABLE void listen(const QString &control, int slot);
		Q_INVOKABLE void useSlot(int slot);
		Q_INVOKABLE void cancel();
		Q_INVOKABLE void clear(const QString &control);
		Q_INVOKABLE void undo();
		Q_INVOKABLE void keep();
		Q_INVOKABLE void restoreDefaults();

		QString Picture() const { return artwork.picture; }
		double Aspect() const { return artwork.aspect; }
		QVariantList Controls() const;
		int ControlCount() const;
		QStringList Pressed() const { return pressed; }
		QString Listening() const { return IsListening() ? target : QString(); }
		QString ListeningLabel() const;
		int ListeningSlot() const { return target_slot; }
		int SecondsLeft() const { return seconds_left; }
		QString Notice() const { return notice; }
		QString Hint() const { return hint; }
		QString Question() const { return question; }
		bool CanUndo() const { return can_undo; }
		bool IsDefault() const { return inputs == defaults; }
		bool ForPlayer() const { return player > 0; }
		int Player() const { return player; }
		// The controller's buttons are meant for the mapper and not for the screen
		bool Busy() const { return state != State::Idle; }

		void Assign(const QString &control, const QString &input, int slot);
		static QString ControlLabel(const QString &control);
		// What the control does on this controller
		QString Label(const QString &control) const;
		bool MovesTouchpad() const;
		QString InputLabel(const QString &input) const;

	signals:
		void controllerChanged();
		void mappingChanged();
		void pressedChanged();
		void listeningChanged();
		void secondsLeftChanged();
		void hintChanged();
		void busyChanged();
		// The controller has to report its next button, or not
		void inputWanted(bool wanted);
		// The buttons are let go of, and the change is to be kept
		void saveWanted();

	private:
		enum class State { Idle, Arming, Listening, Holding, Settling };

		ControllerArtwork artwork;
		// What SDL goes by is loaded, which is also what is saved
		ControllerInputs inputs, defaults, loaded, before;
		bool by_label = false;
		QStringList only;
		int player = 0;
		bool has_touchpad = true;
		// Its chip, at Load: a cleared touchpad stays, so the chips don't change while the screen is open
		bool touchpad_hidden = false;
		QStringList held, pressed, changed;
		// Held though nobody presses them, so nothing waits for these to be let go of
		QStringList stuck;
		QString notice, hint, question;
		bool can_undo = false, sticks = false;
		std::function<bool(const QString &)> input_held;

		State state = State::Idle;
		QString target, taken;
		int target_slot = 0;
		int seconds_left = 0;
		QTimer timer;
		QElapsedTimer since;

		bool IsListening() const { return state == State::Arming || state == State::Listening || state == State::Holding; }
		void SetState(State next);
		void Tick();
		void Say(const QString &text);
		void SetHint(const QString &text);
		void Change(ControllerInputs next, const QStringList &changed, const QString &notice, bool undoable = true);
		void UpdatePressed();
		bool Released() const;
		QString Spot(const QString &input) const;
		bool Offered(const QString &control) const;
};

#endif // CHIAKI_CONTROLLERMAPPER_H
