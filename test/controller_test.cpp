// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "controllermanager.h"
#include "controllermapper.h"
#include "qmlcontroller.h"
#include "virtualpad.h"

#include <QLoggingCategory>
#include <QSignalSpy>
#include <QtTest>

Q_LOGGING_CATEGORY(chiakiGui, "chiaki.gui", QtInfoMsg)

// Controllers that SDL makes up, through the app's own Controller
class ControllerTest : public QObject
{
	Q_OBJECT

	private:
		static Controller *Open(VirtualPad &pad)
		{
			auto *manager = ControllerManager::GetInstance();
			return QTest::qWaitFor([&] { return manager->GetAvailableControllers().contains(pad.Id()); }, 3000) ? manager->OpenController(pad.Id()) : nullptr;
		}

		static QString MappingOf(Controller *controller)
		{
			char *text = SDL_GetGamepadMapping(controller->GetController());
			const QString mapping = QString::fromUtf8(text);
			SDL_free(text);
			return mapping;
		}

		static bool Add(const QString &guid, const QString &saved)
		{
			return SDL_AddGamepadMapping((guid + ',' + saved).toUtf8().constData()) >= 0;
		}

	private slots:
		void initTestCase()
		{
			VirtualPad::KeepRealOnesOut();
			ControllerManager::GetInstance();
			VirtualPad pad(0x054c, 0x0ce6);
			if(!pad.IsValid())
				QSKIP("This SDL can't make up controllers");
		}

		// As in the macOS app, a controller without a touchpad has one on Back, and Share on Misc 1
		void withoutATouchpadBackIsTheTouchpad()
		{
			VirtualPad pad(0x045e, 0x0b13);
			Controller *controller = Open(pad);
			QVERIFY(controller);
			QVERIFY(!controller->HasTouchpad());
			QVERIFY(controller->MovesTouchpad());
			QVERIFY(controller->GetButtons() & CHIAKI_CONTROLLER_BUTTON_TOUCHPAD);
			pad.SetButton(SDL_GAMEPAD_BUTTON_BACK, true);
			QTRY_COMPARE(controller->GetState().state().buttons, uint32_t(CHIAKI_CONTROLLER_BUTTON_TOUCHPAD));
			pad.SetButton(SDL_GAMEPAD_BUTTON_BACK, false);
			pad.SetButton(SDL_GAMEPAD_BUTTON_MISC1, true);
			QTRY_COMPARE(controller->GetState().state().buttons, uint32_t(CHIAKI_CONTROLLER_BUTTON_SHARE));
			pad.SetButton(SDL_GAMEPAD_BUTTON_MISC1, false);
			QTRY_COMPARE(controller->GetState().state().buttons, 0u);

			// With a touchpad in its mapping, Back is Share again
			const QString guid = controller->GetGUIDString(), original = MappingOf(controller).section(',', 1);
			QVERIFY(Add(guid, original + ",touchpad:b10"));
			QTRY_VERIFY(!controller->MovesTouchpad());
			pad.SetButton(SDL_GAMEPAD_BUTTON_BACK, true);
			QTRY_COMPARE(controller->GetState().state().buttons, uint32_t(CHIAKI_CONTROLLER_BUTTON_SHARE));
			pad.SetButton(SDL_GAMEPAD_BUTTON_BACK, false);
			QVERIFY(Add(guid, original));
			controller->Unref();
		}

		// The mapper asks for the next input inside of the signal when a hat was between two directions
		void aNewRequestInsideOfTheSignalCounts()
		{
			VirtualPad pad(0x054c, 0x0ce6);
			Controller *controller = Open(pad);
			QVERIFY(controller);
			QStringList inputs;
			connect(controller, &Controller::NewButtonMapping, this, [&](const QString &input) {
				inputs.append(input);
				controller->IsUpdatingMappingButton(true);
			});
			controller->IsUpdatingMappingButton(true);
			pad.SetHat(SDL_HAT_RIGHTUP);
			QTRY_COMPARE(inputs, QStringList{"h0.3"});
			pad.SetHat(SDL_HAT_CENTERED);
			QTRY_COMPARE(inputs.size(), 2);
			pad.SetButton(2, true);
			QTRY_COMPARE(inputs.value(2), "b2");
			pad.SetButton(3, true);
			QTRY_COMPARE(inputs.value(3), "b3");
			pad.SetAxis(0, 200);
			QTest::qWait(50);
			pad.SetAxis(0, -30000);
			QTRY_COMPARE(inputs.value(4), "-a0");
			pad.SetAxis(0, 0);
			QTest::qWait(50);
			pad.SetAxis(0, 30000);
			QTRY_COMPARE(inputs.value(5), "+a0");
			controller->IsUpdatingMappingButton(false);
			controller->disconnect(this);
			controller->Unref();
		}

		void losingTheFocusIsNoShortcut()
		{
			struct Keys : QObject
			{
				QList<int> pressed;
				bool event(QEvent *event) override
				{
					if(event->type() == QEvent::KeyPress)
						pressed.append(static_cast<QKeyEvent *>(event)->key());
					return QObject::event(event);
				}
			} keys;
			VirtualPad pad(0x054c, 0x0ce6);
			Controller *controller = Open(pad);
			QVERIFY(controller);
			auto *manager = ControllerManager::GetInstance();
			// Owns the controller from here on
			QmlController screen(controller, CHIAKI_CONTROLLER_BUTTON_L1 | CHIAKI_CONTROLLER_BUTTON_R1, &keys);
			const auto hold = [&](bool down) {
				SDL_Gamepad *gamepad = controller->GetController();
				for(const auto button : {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER})
				{
					int count = 0;
					SDL_GamepadBinding **bindings = SDL_GetGamepadBindings(gamepad, &count);
					for(int i = 0; i < count; i++)
						if(bindings[i]->output_type == SDL_GAMEPAD_BINDTYPE_BUTTON && bindings[i]->output.button == button)
							pad.SetButton(bindings[i]->input.button, down);
					SDL_free(bindings);
				}
			};
			const auto held = [&] { return controller->GetState().state().buttons & CHIAKI_CONTROLLER_BUTTON_L1; };
			manager->SetAllowJoystickBackgroundEvents(false);
			const auto listen_again = qScopeGuard([manager] { manager->SetAllowJoystickBackgroundEvents(true); });
			hold(true);
			QTRY_VERIFY(held());
			manager->SetIsAppActive(false);
			QVERIFY(!held());
			QVERIFY(!keys.pressed.contains(Qt::Key_O));
			hold(false);
			QTest::qWait(50);
			manager->SetIsAppActive(true);
			// Let go of by hand it still is one
			hold(true);
			QTRY_VERIFY(held());
			hold(false);
			QTRY_VERIFY(keys.pressed.contains(Qt::Key_O));

			// Another player's in a stream opens no menu and moves in none
			keys.pressed.clear();
			screen.setNavigates(false);
			hold(true);
			QTRY_VERIFY(held());
			hold(false);
			QTRY_VERIFY(!held());
			QTest::qWait(50);
			QVERIFY(keys.pressed.isEmpty());
			screen.setNavigates(true);
			hold(true);
			QTRY_VERIFY(keys.pressed.contains(Qt::Key_PageUp));
			hold(false);
			QTRY_VERIFY(!held());
		}

		void capturesThroughTheMapper()
		{
			VirtualPad pad(0x054c, 0x0ce6);
			Controller *controller = Open(pad);
			QVERIFY(controller);
			const ControllerInputs inputs = ParseControllerInputs(MappingOf(controller));
			ControllerMapper mapper;
			connect(&mapper, &ControllerMapper::inputWanted, controller, &Controller::IsUpdatingMappingButton);
			connect(controller, &Controller::NewButtonMapping, &mapper, &ControllerMapper::InputPressed);
			connect(controller, &Controller::StateChanged, &mapper, [&] { mapper.SetHeld(HeldControls(controller->GetState())); });
			mapper.Load("", "Controller", inputs, inputs, false);
			QTRY_VERIFY(!mapper.Busy());
			QSignalSpy wanted(&mapper, &ControllerMapper::inputWanted);
			mapper.listen("a", 0);
			QTRY_COMPARE(wanted.size(), 1);
			pad.SetHat(SDL_HAT_LEFTDOWN);
			QTest::qWait(50);
			pad.SetHat(SDL_HAT_CENTERED);
			QTest::qWait(50);
			QCOMPARE(mapper.Listening(), "a");
			pad.SetButton(1, true);
			QTest::qWait(50);
			pad.SetButton(1, false);
			QTRY_COMPARE(mapper.Inputs()["a"], QStringList{"b1"});
			QTRY_VERIFY(!mapper.Busy());
			// A button that does nothing yet can be held to cancel like any other
			mapper.SetInputHeld([controller](const QString &input) { return controller->IsInputHeld(input); });
			wanted.clear();
			mapper.listen("a", 0);
			QTRY_COMPARE(wanted.size(), 1);
			pad.SetButton(15, true);
			QTRY_VERIFY_WITH_TIMEOUT(mapper.Listening().isEmpty(), ControllerMapper::hold_ms + 1000);
			pad.SetButton(15, false);
			QTRY_VERIFY(!mapper.Busy());
			QCOMPARE(mapper.Inputs()["a"], QStringList{"b1"});
			// So can triggers be used without further ado
			mapper.listen("a", 0);
			pad.SetAxis(4, -32768);
			QTest::qWait(150);
			pad.SetAxis(4, 30000);
			QTest::qWait(150);
			pad.SetAxis(4, -32768);
			QTRY_COMPARE(mapper.Inputs()["a"], QStringList{"a4"});
			mapper.disconnect(controller);
			controller->disconnect(&mapper);
			controller->Unref();
		}

		// A mapping an older version made, with Cross on the whole of a stick
		void aRepairedMappingLetsGo()
		{
			VirtualPad pad(0x054c, 0x0ce6);
			Controller *controller = Open(pad);
			QVERIFY(controller);
			const QString original = MappingOf(controller), guid = ControllerMapping::Read(original).guid;
			const auto held = [&] { return HeldControls(controller->GetState()).contains("a"); };
			const auto nudge = [&] {
				pad.SetAxis(0, 300);
				QTest::qWait(50);
				pad.SetAxis(0, 0);
				QTest::qWait(50);
			};
			QVERIFY(Add(guid, "Pad,a:a0"));
			nudge();
			QVERIFY(held());
			QVERIFY(Add(guid, RepairControllerMapping("Pad,a:a0", original)));
			nudge();
			QVERIFY(!held());
			pad.SetAxis(0, 30000);
			QTRY_VERIFY(held());
			controller->Unref();
		}

		void savedMappingsComeBack_data()
		{
			QTest::addColumn<bool>("by_position");
			QTest::addColumn<QString>("hint");
			for(const bool by_position : {false, true})
				for(const char *hint : {"", "hint:SDL_GAMECONTROLLER_USE_BUTTON_LABELS:=1,", "hint:!SDL_GAMECONTROLLER_USE_BUTTON_LABELS:=1,"})
					QTest::newRow(qPrintable(QString("%1 %2").arg(by_position ? "by position" : "by label", hint))) << by_position << QString(hint);
		}

		// What the mapper shows for a Nintendo controller is what its buttons do, before and after a save
		void savedMappingsComeBack()
		{
			QFETCH(bool, by_position);
			QFETCH(QString, hint);
			ControllerManager::SetButtonsByPos(by_position);
			VirtualPad pad(0x057e, 0x2009);
			Controller *controller = Open(pad);
			QVERIFY(controller);
			const QString guid = ControllerMapping::Read(MappingOf(controller)).guid;
			QVERIFY(Add(guid, "Pad,a:b0,b:b1,x:b2,y:b3,leftx:a0," + hint));
			const bool swapped = controller->SwapsFaceButtons();
			const auto read = [&] {
				const ControllerInputs inputs = ParseControllerInputs(MappingOf(controller));
				return swapped ? SwapFaceButtons(inputs) : inputs;
			};
			const auto check = [&](const ControllerInputs &shown) {
				for(const char *control : {"a", "b", "x", "y"})
				{
					const int button = shown[control].value(0).mid(1).toInt();
					pad.SetButton(button, true);
					QTRY_COMPARE(HeldControls(controller->GetState()), QStringList{control});
					pad.SetButton(button, false);
					QTRY_VERIFY(HeldControls(controller->GetState()).isEmpty());
				}
			};
			check(read());

			ControllerMapper mapper;
			mapper.Load("0x057e:0x2009", "Pad", read(), read(), swapped);
			mapper.Assign("a", "b5", 0);
			const ControllerInputs wanted = mapper.Inputs();
			ControllerMapping mapping = ControllerMapping::Read(MappingOf(controller));
			const QStringList facts = mapping.entries.value("hint");
			const ControllerInputs made = swapped ? SwapFaceButtons(wanted) : wanted;
			for(const char *control : {"a", "b", "x", "y"})
				mapping.entries[control] = made[control];
			const QString saved = mapping.Saved();
			QVERIFY(Add(guid, saved));
			QCOMPARE(read()["a"], QStringList{"b5"});
			QCOMPARE(ControllerMapping::Read(MappingOf(controller)).entries.value("hint"), facts);
			check(wanted);
			// And once more, as at the next start
			QVERIFY(Add(guid, RepairControllerMapping(saved, MappingOf(controller))));
			check(wanted);
			controller->Unref();
			ControllerManager::SetButtonsByPos(false);
		}
};

QTEST_MAIN(ControllerTest)

#include "controller_test.moc"
