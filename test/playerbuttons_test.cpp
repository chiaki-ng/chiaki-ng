// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "playerbuttons.h"

#include <QtTest>

static ChiakiControllerState Pressed(uint32_t buttons, uint8_t l2 = 0, uint8_t r2 = 0)
{
	ChiakiControllerState state;
	state.set_idle();
	state.state().buttons = buttons;
	state.state().l2 = l2;
	state.state().r2 = r2;
	return state;
}

class PlayerButtonsTest : public QObject
{
	Q_OBJECT

	private slots:
		void theStandardButtonsChangeNothing()
		{
			ChiakiControllerState state = Pressed(CHIAKI_CONTROLLER_BUTTON_CROSS | CHIAKI_CONTROLLER_BUTTON_L1, 200, 30);
			state.state().left_x = 1234;
			state.state().right_y = -4321;
			PlayerButtons::Apply(PlayerButtons::Standard(), state);
			QCOMPARE(state.state().buttons, uint32_t(CHIAKI_CONTROLLER_BUTTON_CROSS | CHIAKI_CONTROLLER_BUTTON_L1));
			QCOMPARE(state.state().l2, uint8_t(200));
			QCOMPARE(state.state().r2, uint8_t(30));
			// The sticks are always the controller's
			QCOMPARE(state.state().left_x, int16_t(1234));
			QCOMPARE(state.state().right_y, int16_t(-4321));
		}

		void twoButtonsTrade()
		{
			ControllerInputs mine = PlayerButtons::Standard();
			mine["a"] = {"b"};
			mine["b"] = {"a"};
			ChiakiControllerState state = Pressed(CHIAKI_CONTROLLER_BUTTON_CROSS);
			PlayerButtons::Apply(mine, state);
			QCOMPARE(state.state().buttons, uint32_t(CHIAKI_CONTROLLER_BUTTON_MOON));
			state = Pressed(CHIAKI_CONTROLLER_BUTTON_MOON);
			PlayerButtons::Apply(mine, state);
			QCOMPARE(state.state().buttons, uint32_t(CHIAKI_CONTROLLER_BUTTON_CROSS));
		}

		void aClearedControlPressesNothing()
		{
			ControllerInputs mine = PlayerButtons::Standard();
			mine.remove("touchpad");
			ChiakiControllerState state = Pressed(CHIAKI_CONTROLLER_BUTTON_TOUCHPAD | CHIAKI_CONTROLLER_BUTTON_BOX);
			PlayerButtons::Apply(mine, state);
			QCOMPARE(state.state().buttons, uint32_t(CHIAKI_CONTROLLER_BUTTON_BOX));
		}

		void buttonsAndTriggersStandInForEachOther()
		{
			ControllerInputs mine = PlayerButtons::Standard();
			mine["lefttrigger"] = {"leftshoulder"};
			mine["leftshoulder"] = {"lefttrigger"};
			ChiakiControllerState state = Pressed(CHIAKI_CONTROLLER_BUTTON_L1);
			PlayerButtons::Apply(mine, state);
			QCOMPARE(state.state().l2, uint8_t(255));
			QCOMPARE(state.state().buttons, uint32_t(0));
			// A trigger only just touched isn't a press yet
			state = Pressed(0, 20);
			PlayerButtons::Apply(mine, state);
			QCOMPARE(state.state().buttons, uint32_t(0));
			state = Pressed(0, 180);
			PlayerButtons::Apply(mine, state);
			QCOMPARE(state.state().buttons, uint32_t(CHIAKI_CONTROLLER_BUTTON_L1));
			QCOMPARE(state.state().l2, uint8_t(0));
		}

		void twoButtonsCanPressOneControl()
		{
			ControllerInputs mine = PlayerButtons::Standard();
			mine["a"] = {"a", "rightshoulder"};
			ChiakiControllerState state = Pressed(CHIAKI_CONTROLLER_BUTTON_R1);
			PlayerButtons::Apply(mine, state);
			QCOMPARE(state.state().buttons, uint32_t(CHIAKI_CONTROLLER_BUTTON_CROSS | CHIAKI_CONTROLLER_BUTTON_R1));
		}

		void savedButtonsReadBack()
		{
			ControllerInputs mine = PlayerButtons::Standard();
			mine["a"] = {"b", "x"};
			mine.remove("guide");
			QCOMPARE(PlayerButtons::Read(PlayerButtons::Saved(mine)), mine);
			QCOMPARE(PlayerButtons::Read(PlayerButtons::Saved(PlayerButtons::Standard())), PlayerButtons::Standard());
		}

		void whatCantBeReadIsLeftOut()
		{
			const ControllerInputs read = PlayerButtons::Read("a:b,leftx:a,b:b9,nonsense,y:y,y:y");
			QCOMPARE(read, (ControllerInputs{{"a", {"b"}}, {"y", {"y"}}}));
		}

		void theMapperGetsItsOwnNames()
		{
			ControllerInputs mine = PlayerButtons::Standard();
			mine["a"] = {"b"};
			const ControllerInputs inputs = PlayerButtons::ForMapper(mine);
			QCOMPARE(inputs.value("a"), QStringList{"g:b"});
			QCOMPARE(PlayerButtons::FromMapper(inputs), mine);
			// The sticks never become the player's
			ControllerInputs with_stick = inputs;
			with_stick["leftx"] = {"a0"};
			QCOMPARE(PlayerButtons::FromMapper(with_stick), mine);
		}

		void whatTheHeldButtonsPress()
		{
			ControllerInputs mine = PlayerButtons::Standard();
			mine["a"] = {"b"};
			mine["b"] = {"a"};
			QCOMPARE(PlayerButtons::Pressing(mine, {"a", "start"}), (QStringList{"b", "start"}));
		}

		void aTouchWithoutAClickIsDropped()
		{
			ChiakiControllerState state = Pressed(CHIAKI_CONTROLLER_BUTTON_CROSS);
			state.state().touches[0] = {3, 400, 300};
			state.state().touches[1] = {4, 1500, 600};
			PlayerButtons::DropTouchesUnlessClicked(state);
			QCOMPARE(state.state().touches[0].id, int8_t(-1));
			QCOMPARE(state.state().touches[1].id, int8_t(-1));
			// Everything else goes on as it was
			QCOMPARE(state.state().buttons, uint32_t(CHIAKI_CONTROLLER_BUTTON_CROSS));
		}

		void aButtonTouchesHalfTheTouchpad()
		{
			// D-pad Left touches the left half and D-pad Right the right one
			ControllerInputs buttons = PlayerButtons::Read("touchpadleft:dpleft,touchpadright:dpright,a:a");
			QCOMPARE(buttons.value("touchpadleft"), QStringList{"dpleft"});
			ChiakiControllerState state = Pressed(CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT);
			PlayerButtons::Apply(buttons, state);
			QCOMPARE(state.state().buttons, uint32_t(CHIAKI_CONTROLLER_BUTTON_TOUCHPAD));
			QCOMPARE(state.state().touches[0].id, int8_t(0x7e));
			QVERIFY(state.state().touches[0].x < 1919 / 2);
			QCOMPARE(state.state().touches[1].id, int8_t(-1));
			// Both at once: a finger on each half, and one click
			state = Pressed(CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT | CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT | CHIAKI_CONTROLLER_BUTTON_CROSS);
			PlayerButtons::Apply(buttons, state);
			QCOMPARE(state.state().buttons, uint32_t(CHIAKI_CONTROLLER_BUTTON_TOUCHPAD | CHIAKI_CONTROLLER_BUTTON_CROSS));
			QCOMPARE(state.state().touches[0].id, int8_t(0x7e));
			QCOMPARE(state.state().touches[1].id, int8_t(0x7f));
			QVERIFY(state.state().touches[1].x > 1919 / 2);
			// Let go, the controller's own fingers come through again
			state = Pressed(0);
			state.state().touches[0] = {5, 900, 400};
			PlayerButtons::Apply(buttons, state);
			QCOMPARE(state.state().touches[0].id, int8_t(5));
			QCOMPARE(state.state().buttons, 0u);
		}

		void aTouchpadHalfIsNeverAButtonOrStandard()
		{
			QVERIFY(PlayerButtons::Controls().contains("touchpadleft"));
			QVERIFY(!PlayerButtons::Standard().contains("touchpadleft"));
			// A half can't be the button that presses something
			QVERIFY(PlayerButtons::Read("a:touchpadleft").isEmpty());
			QVERIFY(PlayerButtons::FromMapper({{"a", {"g:touchpadright"}}}).isEmpty());
			// Kept and read back
			const ControllerInputs buttons{{"touchpadright", {"leftshoulder"}}};
			QCOMPARE(PlayerButtons::Read(PlayerButtons::Saved(buttons)), buttons);
		}

		void aClickKeepsWhereTheFingerIs()
		{
			ChiakiControllerState state = Pressed(CHIAKI_CONTROLLER_BUTTON_TOUCHPAD);
			state.state().touches[0] = {3, 1700, 500};
			PlayerButtons::DropTouchesUnlessClicked(state);
			QCOMPARE(state.state().touches[0].id, int8_t(3));
			QCOMPARE(state.state().touches[0].x, uint16_t(1700));
			QCOMPARE(state.state().touches[0].y, uint16_t(500));
			QCOMPARE(state.state().buttons, uint32_t(CHIAKI_CONTROLLER_BUTTON_TOUCHPAD));
		}
};

QTEST_GUILESS_MAIN(PlayerButtonsTest)
#include "playerbuttons_test.moc"
