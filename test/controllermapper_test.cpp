// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "controllermapper.h"

#include <QSignalSpy>
#include <QtTest>

static const QString standard = "030000004c050000e60c0000fd9f0000,DualSense,a:b0,b:b1,x:b2,y:b3,back:b4,guide:b5,start:b6,leftstick:b7,"
	"rightstick:b8,leftshoulder:b9,rightshoulder:b10,dpup:h0.1,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,leftx:a0,lefty:a1,rightx:a2,righty:a3,"
	"lefttrigger:a4,righttrigger:a5,crc:abcd,platform:Mac OS X,";

class ControllerMapperTest : public QObject
{
	Q_OBJECT

	private:
		static void Load(ControllerMapper &mapper, const QString &vidpid = "0x054c:0x0ce6", const QString &mapping = standard, bool by_label = true)
		{
			mapper.Load(vidpid, "Controller", ParseControllerInputs(mapping), ParseControllerInputs(standard), by_label);
		}

		static QVariantMap Find(const ControllerMapper &mapper, const QString &key)
		{
			for(const QVariant &control : mapper.Controls())
				if(control.toMap()["key"] == key)
					return control.toMap();
			return {};
		}

	private slots:
		void readsMapping()
		{
			const ControllerInputs inputs = ParseControllerInputs("guid,name,a:b0,a:b5,b:b1,platform:Linux,crc:1234,type:ps5,sdk>=:2,");
			QCOMPARE(inputs.size(), 2);
			QCOMPARE(inputs["a"], (QStringList{"b0", "b5"}));
			QCOMPARE(inputs["b"], QStringList{"b1"});
			QVERIFY(ParseControllerInputs("").isEmpty());
		}

		void picksPicture_data()
		{
			QTest::addColumn<QString>("vidpid");
			QTest::addColumn<QString>("name");
			QTest::addColumn<QString>("picture");
			QTest::newRow("DualSense") << "0x054c:0x0ce6" << "Wireless Controller" << "dualsense";
			QTest::newRow("DualSense Edge") << "0x054c:0x0df2" << "" << "dualsense";
			QTest::newRow("DualShock 4") << "0x054c:0x09cc" << "Wireless Controller" << "dualshock4";
			QTest::newRow("Xbox") << "0x045e:0x0b13" << "" << "xbox";
			QTest::newRow("Pro Controller") << "0x057e:0x2009" << "" << "pro-controller";
			QTest::newRow("another maker's Xbox") << "0x0e6f:0x0001" << "PDP Xbox One Controller" << "xbox";
			QTest::newRow("unknown") << "0x2dc8:0x3010" << "8BitDo Ultimate" << "generic";
			QTest::newRow("nothing known") << "" << "" << "generic";
		}

		void picksPicture()
		{
			QFETCH(QString, vidpid);
			QFETCH(QString, name);
			QFETCH(QString, picture);
			QCOMPARE(ControllerArtwork::For(vidpid, name).picture, "qrc:/icons/controllers/binding-" + picture + ".png");
		}

		void namesButtonsAsPrinted()
		{
			ControllerMapper mapper;
			Load(mapper);
			QCOMPARE(Find(mapper, "a")["inputs"].toStringList(), QStringList{"Cross"});
			QCOMPARE(mapper.InputLabel("b20"), "Button 21");
			QCOMPARE(mapper.InputLabel("h0.1"), "D-Pad Up");
			Load(mapper, "0x045e:0x0b13");
			QCOMPARE(Find(mapper, "leftshoulder")["inputs"].toStringList(), QStringList{"LB"});
		}

		// With labels SDL calls the button marked A "a", and on a Pro Controller that is the one on the right
		void nintendoLabels()
		{
			ControllerMapper mapper;
			Load(mapper, "0x057e:0x2009", standard, true);
			QCOMPARE(Find(mapper, "a")["inputs"].toStringList(), QStringList{"A"});
			const double labelled = Find(mapper, "a")["x"].toDouble();
			Load(mapper, "0x057e:0x2009", standard, false);
			QCOMPARE(Find(mapper, "a")["inputs"].toStringList(), QStringList{"B"});
			QVERIFY(labelled > Find(mapper, "a")["x"].toDouble());
		}

		void assignsFreeButton()
		{
			ControllerMapper mapper;
			Load(mapper);
			mapper.Assign("a", "b20", 0);
			QCOMPARE(mapper.Inputs()["a"], QStringList{"b20"});
			QVERIFY(!Find(mapper, "a")["placed"].toBool());
			mapper.Assign("a", "b21", 1);
			QCOMPARE(mapper.Inputs()["a"], (QStringList{"b20", "b21"}));
			mapper.Assign("a", "b22", 1);
			QCOMPARE(mapper.Inputs()["a"], (QStringList{"b20", "b22"}));
			mapper.Assign("a", "b22", 0);
			QCOMPARE(mapper.Inputs()["a"], (QStringList{"b22", "b20"}));
		}

		// A player's own buttons: SDL's names of the controller's buttons, behind "g:"
		static void LoadPlayer(ControllerMapper &mapper)
		{
			ControllerInputs standard;
			const QStringList only = {"a", "b", "x", "y", "start", "leftshoulder", "lefttrigger"};
			for(const QString &control : only)
				standard.insert(control, {"g:" + control});
			mapper.Load("0x054c:0x0ce6", "Controller", standard, standard, true, only, 2);
		}

		void showsOnlyAPlayersButtons()
		{
			ControllerMapper mapper;
			LoadPlayer(mapper);
			QVERIFY(mapper.ForPlayer());
			QCOMPARE(mapper.Player(), 2);
			QCOMPARE(mapper.ControlCount(), 7);
			QCOMPARE(mapper.Controls().size(), 7);
			QCOMPARE(Find(mapper, "a")["inputs"].toStringList(), QStringList{"Cross"});
			// A stick is never a player's
			mapper.listen("leftx", 0);
			QVERIFY(mapper.Listening().isEmpty());
			mapper.Assign("leftx", "g:a", 0);
			QVERIFY(mapper.IsDefault());
		}

		void theTouchpadHalvesAreOnlyForAPlayer()
		{
			ControllerMapper mapper;
			const ControllerInputs standard{{"a", {"g:a"}}};
			mapper.Load("0x054c:0x0ce6", "Controller", standard, standard, true, {"a", "touchpadleft", "touchpadright"}, 1);
			QCOMPARE(Find(mapper, "touchpadleft")["label"].toString(), QStringLiteral("Touchpad Left Half"));
			QCOMPARE(mapper.ControlCount(), 3);
			// The controller's own mapping offers every control but those, which SDL can't map
			mapper.Load("0x054c:0x0ce6", "Controller", standard, standard, true, {}, 0);
			for(const QVariant &control : mapper.Controls())
				QVERIFY(!control.toMap()["key"].toString().startsWith("touchpadl")
					&& !control.toMap()["key"].toString().startsWith("touchpadr"));
		}

		void withoutATouchpadBackIsTheTouchpad()
		{
			ControllerMapper mapper;
			const ControllerInputs xbox = ParseControllerInputs("guid,name,a:b0,back:b4,misc1:b15");
			mapper.SetHasTouchpad(false);
			mapper.Load("0x045e:0x0b13", "Controller", xbox, xbox, false);
			QVERIFY(mapper.MovesTouchpad());
			QCOMPARE(Find(mapper, "back")["label"].toString(), QStringLiteral("Touchpad"));
			QCOMPARE(Find(mapper, "misc1")["label"].toString(), QStringLiteral("Create"));
			QVERIFY(Find(mapper, "touchpad").isEmpty());

			// A mapping that has a touchpad keeps Back as Create
			ControllerInputs own = xbox;
			own["touchpad"] = {"b10"};
			mapper.Load("0x045e:0x0b13", "Controller", own, xbox, false);
			QVERIFY(!mapper.MovesTouchpad());
			QCOMPARE(Find(mapper, "back")["label"].toString(), QStringLiteral("Create"));
			QCOMPARE(Find(mapper, "touchpad")["label"].toString(), QStringLiteral("Touchpad"));
			// Cleared, Back is the touchpad again, and the chips stay as they were while the screen is open
			const int count = mapper.ControlCount();
			mapper.clear("touchpad");
			QVERIFY(mapper.MovesTouchpad());
			QCOMPARE(Find(mapper, "back")["label"].toString(), QStringLiteral("Touchpad"));
			QCOMPARE(mapper.ControlCount(), count);
			QCOMPARE(mapper.Controls().size(), count);

			// A controller with a touchpad, and a player's buttons, are as they were
			mapper.SetHasTouchpad(true);
			mapper.Load("0x054c:0x0ce6", "Controller", xbox, xbox, false);
			QCOMPARE(Find(mapper, "back")["label"].toString(), QStringLiteral("Create"));
		}

		void aPlayersButtonsTrade()
		{
			ControllerMapper mapper;
			LoadPlayer(mapper);
			mapper.Assign("a", "g:b", 0);
			QCOMPARE(mapper.Inputs()["a"], QStringList{"g:b"});
			QCOMPARE(mapper.Inputs()["b"], QStringList{"g:a"});
			QCOMPARE(mapper.Notice(), "The Circle button is now Cross. Circle took the Cross button in return.");
			mapper.Assign("lefttrigger", "g:leftshoulder", 0);
			QCOMPARE(mapper.Inputs()["lefttrigger"], QStringList{"g:leftshoulder"});
			QCOMPARE(mapper.Inputs()["leftshoulder"], QStringList{"g:lefttrigger"});
		}

		void aPlayerWithoutMenuButtonsIsNotAsked()
		{
			ControllerMapper mapper;
			LoadPlayer(mapper);
			mapper.clear("a");
			mapper.clear("start");
			// The menus keep the controller's buttons
			QVERIFY(mapper.Question().isEmpty());
			QVERIFY(mapper.Inputs().value("a").isEmpty());
			mapper.restoreDefaults();
			QVERIFY(mapper.IsDefault());
			QCOMPARE(mapper.Notice(), "All buttons do what they do on the controller again.");
		}

		void tradesButtons()
		{
			ControllerMapper mapper;
			Load(mapper);
			mapper.Assign("a", "b1", 0);
			QCOMPARE(mapper.Inputs()["a"], QStringList{"b1"});
			QCOMPARE(mapper.Inputs()["b"], QStringList{"b0"});
			QCOMPARE(mapper.Notice(), "The Circle button is now Cross. Circle took the Cross button in return.");
			QVERIFY(Find(mapper, "b")["changed"].toBool());
			mapper.undo();
			QVERIFY(mapper.IsDefault());
			QVERIFY(!mapper.CanUndo());
		}

		void saysWhatLostItsButton()
		{
			ControllerMapper mapper;
			Load(mapper);
			mapper.Assign("a", "b9", 1);
			QCOMPARE(mapper.Inputs()["a"], (QStringList{"b0", "b9"}));
			QVERIFY(!mapper.Inputs().contains("leftshoulder"));
			QCOMPARE(mapper.Notice(), "The L1 button is now Cross. L1 has no button now.");
			mapper.Assign("b", "b0", 1);
			QCOMPARE(mapper.Inputs()["a"], QStringList{"b9"});
			QCOMPARE(mapper.Notice(), "The Cross button is now Circle. Cross keeps its other button.");
		}

		// The two halves of an axis drive two controls, and both lose it
		void halfAxes()
		{
			ControllerMapper mapper;
			Load(mapper, "0x054c:0x0ce6", "guid,name,dpup:-a1,dpdown:+a1,a:b0");
			mapper.Assign("lefty", "a1", 0);
			QCOMPARE(mapper.Inputs().keys(), (QStringList{"a", "lefty"}));
			QVERIFY(mapper.Notice().contains("D-Pad Up"));
			QVERIFY(mapper.Notice().contains("D-Pad Down"));
		}

		// The whole of a stick's axis counts as pressed while the stick rests
		void buttonsNeverGetAWholeStick()
		{
			ControllerMapper mapper;
			Load(mapper);
			mapper.Assign("a", "a0", 0);
			QCOMPARE(mapper.Inputs()["a"], QStringList{"+a0"});
			// Nothing to trade, so the stick isn't given the button
			QVERIFY(!mapper.Inputs().contains("leftx"));
			QCOMPARE(mapper.Notice(), "The Left Stick Right button is now Cross. Left Stick X has no button now.");
			mapper.undo();
			mapper.Assign("a", "-a0", 0);
			QCOMPARE(mapper.Inputs()["a"], QStringList{"-a0"});
			mapper.undo();
			// A trigger rests at one end, so its whole axis is right, also when half of it was seen moving
			mapper.Assign("a", "+a4", 0);
			QCOMPARE(mapper.Inputs()["a"], QStringList{"a4"});
			QCOMPARE(mapper.Inputs()["lefttrigger"], QStringList{"b0"});
		}

		void sticksOnlyTakeSticks()
		{
			ControllerMapper mapper;
			Load(mapper);
			for(const char *input : {"b0", "a4", "h0.1"})
			{
				mapper.Assign("leftx", input, 0);
				QVERIFY(mapper.IsDefault());
				QVERIFY(mapper.Notice().startsWith("Left Stick X needs a stick"));
			}
			mapper.Assign("leftx", "-a2", 0);
			QCOMPARE(mapper.Inputs()["leftx"], QStringList{"a2"});
			QCOMPARE(mapper.Inputs()["rightx"], QStringList{"a0"});
		}

		void upsideDownSticksStayThatWay()
		{
			ControllerMapper mapper;
			const ControllerInputs inputs = ParseControllerInputs("guid,name,a:b0,lefty:a1~,righty:a3~");
			mapper.Load("", "Controller", inputs, inputs, true);
			QCOMPARE(mapper.InputLabel("+a3"), "Right Stick Up");
			mapper.Assign("lefty", "+a3", 0);
			QCOMPARE(mapper.Inputs()["lefty"], QStringList{"a3~"});
			QCOMPARE(mapper.Inputs()["righty"], QStringList{"a1~"});
		}

		void halvesAreDifferentInputs()
		{
			ControllerMapper mapper;
			const ControllerInputs inputs = ParseControllerInputs("guid,name,a:b0,lefttrigger:+a2,righttrigger:-a2");
			mapper.Load("", "Controller", inputs, inputs, true);
			mapper.Assign("a", "-a2", 0);
			QCOMPARE(mapper.Inputs()["a"], QStringList{"-a2"});
			QCOMPARE(mapper.Inputs()["lefttrigger"], QStringList{"+a2"});
			QCOMPARE(mapper.Inputs()["righttrigger"], QStringList{"b0"});
			mapper.Assign("lefttrigger", "-a2", 0);
			QCOMPARE(mapper.Inputs()["lefttrigger"], QStringList{"-a2"});
			QCOMPARE(mapper.Inputs()["a"], QStringList{"+a2"});
		}

		// A mapping from an older version that holds Cross down
		void repairsSavedMappings()
		{
			QCOMPARE(RepairControllerMapping("Pad,a:a0,leftx:a2,righttrigger:a5,y:+a3,platform:Linux", standard),
				"Pad,a:+a0,leftx:a2,platform:Linux,righttrigger:a5,y:+a3");
		}

		void hintsStayWhole()
		{
			const QString text = "guid,Pad,a:b0,hint:!SDL_GAMECONTROLLER_USE_BUTTON_LABELS:=1,platform:Linux,";
			const ControllerMapping mapping = ControllerMapping::Read(text);
			QCOMPARE(mapping.guid, "guid");
			QCOMPARE(mapping.Saved(), "Pad,a:b0,hint:!SDL_GAMECONTROLLER_USE_BUTTON_LABELS:=1,platform:Linux");
			QVERIFY(!ParseControllerInputs(text).contains("hint"));
			// As older versions saved it
			QCOMPARE(ControllerMapping::Read("guid,Pad,hint:!SDL_GAMECONTROLLER_USE_BUTTON_LABELS,hint:=1").Saved(), "Pad,hint:!SDL_GAMECONTROLLER_USE_BUTTON_LABELS:=1");
		}

		void aStuckButtonDoesntKeepTheCaptureWaiting()
		{
			ControllerMapper mapper;
			Load(mapper);
			QTRY_VERIFY(!mapper.Busy());
			mapper.SetHeld({"a"});
			mapper.listen("y", 0);
			QSignalSpy wanted(&mapper, &ControllerMapper::inputWanted);
			QTRY_COMPARE_WITH_TIMEOUT(wanted.size(), 1, ControllerMapper::stuck_ms + 1000);
			mapper.SetHeld({"a", "b"});
			mapper.InputPressed("b1");
			QTest::qWait(150);
			QCOMPARE(mapper.Inputs()["y"], QStringList{"b3"});
			mapper.SetHeld({"a"});
			QTRY_COMPARE(mapper.Inputs()["y"], QStringList{"b1"});
			QTRY_VERIFY(!mapper.Busy());
		}

		void clearsAndRestores()
		{
			ControllerMapper mapper;
			Load(mapper);
			mapper.clear("y");
			QVERIFY(!mapper.Inputs().contains("y"));
			QVERIFY(!mapper.IsDefault());
			mapper.restoreDefaults();
			QVERIFY(mapper.IsDefault());
			mapper.undo();
			QVERIFY(!mapper.Inputs().contains("y"));
		}

		void savesEachChangeOnceTheButtonsAreLetGoOf()
		{
			ControllerMapper mapper;
			Load(mapper);
			QTRY_VERIFY(!mapper.Busy());
			QSignalSpy saved(&mapper, &ControllerMapper::saveWanted);
			mapper.SetHeld({"y"});
			mapper.clear("y");
			QTest::qWait(250);
			QCOMPARE(saved.size(), 0);
			mapper.SetHeld({});
			QTRY_COMPARE(saved.size(), 1);
			mapper.undo();
			QTRY_COMPARE(saved.size(), 2);
			QVERIFY(mapper.IsDefault());
			// The controller goes away before that
			mapper.clear("x");
			mapper.Flush();
			QCOMPARE(saved.size(), 3);
			mapper.Flush();
			QCOMPARE(saved.size(), 3);
		}

		void asksBeforeTheMenusLoseAButton()
		{
			for(const char *control : {"a", "b", "start", "dpup", "dpdown", "dpleft", "dpright"})
			{
				ControllerMapper mapper;
				Load(mapper);
				QTRY_VERIFY(!mapper.Busy());
				QSignalSpy saved(&mapper, &ControllerMapper::saveWanted);
				mapper.clear(control);
				QVERIFY(mapper.Question().contains(mapper.Label(control)));
				// Nothing else goes on until it is answered
				mapper.listen("y", 0);
				mapper.clear("y");
				mapper.restoreDefaults();
				mapper.Flush();
				QVERIFY(mapper.Listening().isEmpty() && mapper.Inputs().contains("y") && !mapper.IsDefault());
				mapper.undo();
				QVERIFY(mapper.Question().isEmpty() && mapper.IsDefault());
				QTest::qWait(200);
				QCOMPARE(saved.size(), 0);
				mapper.clear(control);
				mapper.keep();
				QTRY_COMPARE(saved.size(), 1);
				QVERIFY(mapper.Question().isEmpty() && !mapper.Inputs().contains(control));
				// Asked once, not with every change after it
				mapper.clear("y");
				QVERIFY(mapper.Question().isEmpty());
				QTRY_COMPARE(saved.size(), 2);
			}
		}

		void saysWhyAStickIsNotTaken()
		{
			ControllerMapper mapper;
			Load(mapper);
			QTRY_VERIFY(!mapper.Busy());
			mapper.listen("y", 0);
			QSignalSpy wanted(&mapper, &ControllerMapper::inputWanted);
			QTRY_COMPARE(wanted.size(), 1);
			mapper.InputPressed("+a0");
			QCOMPARE(wanted.size(), 2);
			QVERIFY(mapper.Hint().contains("stick") && mapper.Listening() == "y");
			// Triggers are just buttons, also when they are first seen halfway
			mapper.InputPressed("+a4");
			QTRY_COMPARE(mapper.Inputs()["y"], QStringList{"a4"});
			QTRY_VERIFY(!mapper.Busy());
			mapper.SetSticks(true);
			mapper.listen("y", 0);
			QVERIFY(mapper.Hint().isEmpty());
			QTRY_COMPARE(wanted.size(), 4);
			mapper.InputPressed("+a0");
			QTRY_COMPARE(mapper.Inputs()["y"], QStringList{"+a0"});
		}

		void choosesTheSlotWhileItListens()
		{
			ControllerMapper mapper;
			Load(mapper);
			QTRY_VERIFY(!mapper.Busy());
			mapper.listen("y", 0);
			mapper.useSlot(1);
			QSignalSpy wanted(&mapper, &ControllerMapper::inputWanted);
			QTRY_COMPARE(wanted.size(), 1);
			mapper.InputPressed("b12");
			QTRY_COMPARE(mapper.Inputs()["y"], (QStringList{"b3", "b12"}));
		}

		void drawsTheButtons()
		{
			ControllerMapper mapper;
			Load(mapper);
			QCOMPARE(Find(mapper, "a")["symbol"], "cross");
			QCOMPARE(Find(mapper, "a")["symbols"], QStringList{"cross"});
			QCOMPARE(Find(mapper, "dpup")["symbols"], QStringList{"up"});
			QCOMPARE(Find(mapper, "leftshoulder")["symbols"], QStringList{""});
			Load(mapper, "0x045e:0x0b13");
			QCOMPARE(Find(mapper, "a")["symbol"], "cross");
			QCOMPARE(Find(mapper, "a")["symbols"], QStringList{"A"});
		}

		void takesTheNextButton()
		{
			ControllerMapper mapper;
			QSignalSpy wanted(&mapper, &ControllerMapper::inputWanted);
			Load(mapper);
			QVERIFY(mapper.Busy());
			QTRY_VERIFY(!mapper.Busy());
			// Cross opens the capture and is still down
			mapper.SetHeld({"a"});
			mapper.listen("y", 0);
			QCOMPARE(mapper.Listening(), "y");
			mapper.InputPressed("b0");
			QTest::qWait(150);
			QCOMPARE(wanted.size(), 0);
			mapper.SetHeld({});
			QTRY_COMPARE(wanted.size(), 1);
			mapper.SetHeld({"b"});
			mapper.InputPressed("b1");
			QTest::qWait(150);
			QCOMPARE(mapper.Inputs()["y"], QStringList{"b3"});
			mapper.SetHeld({});
			QTRY_COMPARE(mapper.Inputs()["y"], QStringList{"b1"});
			QCOMPARE(mapper.Listening(), QString());
			// The screen gets the controller back only after the press
			QVERIFY(mapper.Busy());
			QTRY_VERIFY(!mapper.Busy());
		}

		void holdingCancels()
		{
			ControllerMapper mapper;
			Load(mapper);
			QTRY_VERIFY(!mapper.Busy());
			mapper.listen("y", 0);
			QSignalSpy wanted(&mapper, &ControllerMapper::inputWanted);
			QTRY_COMPARE(wanted.size(), 1);
			mapper.SetHeld({"b"});
			mapper.InputPressed("b1");
			QTRY_COMPARE_WITH_TIMEOUT(mapper.Listening(), QString(), ControllerMapper::hold_ms + 1000);
			QVERIFY(mapper.Busy());
			mapper.SetHeld({});
			QTRY_VERIFY(!mapper.Busy());
			QVERIFY(mapper.IsDefault());
		}

		void givesUpWaiting()
		{
			ControllerMapper mapper;
			Load(mapper);
			QTRY_VERIFY(!mapper.Busy());
			mapper.listen("y", 0);
			QCOMPARE(mapper.SecondsLeft(), 6);
			QTRY_VERIFY_WITH_TIMEOUT(!mapper.Busy(), ControllerMapper::listen_ms + 2000);
			QVERIFY(mapper.IsDefault());
			QVERIFY(mapper.Notice().contains("in time"));
		}

		void hatBackInTheMiddleIsNoButton()
		{
			ControllerMapper mapper;
			Load(mapper);
			QTRY_VERIFY(!mapper.Busy());
			mapper.listen("y", 0);
			QSignalSpy wanted(&mapper, &ControllerMapper::inputWanted);
			QTRY_COMPARE(wanted.size(), 1);
			mapper.InputPressed("h0.0");
			mapper.InputPressed("h0.3");
			QCOMPARE(wanted.size(), 3);
			QVERIFY(!mapper.Listening().isEmpty());
			mapper.InputPressed("h0.1");
			QTRY_COMPARE(mapper.Inputs()["y"], QStringList{"h0.1"});
		}

		// What is lit follows the screen's mapping though SDL still uses the old one
		void lightsThePressedButton()
		{
			ControllerMapper mapper;
			Load(mapper);
			mapper.SetHeld({"a"});
			QCOMPARE(mapper.Pressed(), QStringList{"a"});
			mapper.SetHeld({});
			mapper.Assign("a", "b1", 0);
			mapper.SetHeld({"a"});
			QCOMPARE(mapper.Pressed(), QStringList{"b"});
		}

		void readsHeldControls()
		{
			ChiakiControllerState state;
			state.set_idle();
			QVERIFY(HeldControls(state).isEmpty());
			state.state().buttons = CHIAKI_CONTROLLER_BUTTON_CROSS;
			QCOMPARE(HeldControls(state), QStringList{"a"});
		}

		void axisNeedsARealMove()
		{
			QHash<int, int> rest;
			QCOMPARE(ControllerAxisInput(rest, 0, 300), QString());
			QCOMPARE(ControllerAxisInput(rest, 0, -900), QString());
			QCOMPARE(ControllerAxisInput(rest, 0, -20000), "-a0");
			QCOMPARE(ControllerAxisInput(rest, 0, 20000), "+a0");
			// A trigger rests at one end
			QCOMPARE(ControllerAxisInput(rest, 4, -32768), QString());
			QCOMPARE(ControllerAxisInput(rest, 4, -30000), QString());
			QCOMPARE(ControllerAxisInput(rest, 4, 1000), "a4");
		}
};

QTEST_GUILESS_MAIN(ControllerMapperTest)

#include "controllermapper_test.moc"
