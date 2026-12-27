// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "hidkeyboard.h"
#include "stickinput.h"

#include <QTest>

#include <cmath>

namespace
{
	constexpr uint32_t gyro_button = CHIAKI_CONTROLLER_BUTTON_R3;
	constexpr uint32_t touch_button = CHIAKI_CONTROLLER_BUTTON_SHARE;
	constexpr uint64_t ms = 1000;

	ChiakiControllerState Input(uint32_t buttons, int16_t x = 0, int16_t y = 0)
	{
		ChiakiControllerState input;
		input.set_idle();
		input.state().buttons = buttons;
		input.state().right_x = x;
		input.state().right_y = y;
		return input;
	}

	StickInput Held(StickGyroMode mode = StickGyroMode::WhileHeld)
	{
		StickInput stick;
		stick.Configure({.gyro_mode = mode, .gyro_button = gyro_button, .touch_button = touch_button});
		return stick;
	}
}

class StickInputTest : public QObject
{
	Q_OBJECT

	private slots:
		void LeavesEverythingElseAlone()
		{
			auto stick = Held();
			const auto out = stick.Apply(Input(CHIAKI_CONTROLLER_BUTTON_CROSS, 12000, -9000), ms);
			QCOMPARE(out.state().buttons, uint32_t(CHIAKI_CONTROLLER_BUTTON_CROSS));
			QCOMPARE(out.state().right_x, int16_t(12000));
			QCOMPARE(out.state().right_y, int16_t(-9000));
			QVERIFY(!stick.NeedsTick());
		}

		void SticksFollowTheirOptions()
		{
			auto input = Input(0, 32767, -32768);
			input.state().left_x = 3000;
			AdjustSticks(input, {});
			QCOMPARE(input.state().left_x, int16_t(3000));
			QCOMPARE(input.state().right_y, int16_t(-32768));

			AdjustSticks(input, {.dead_zone = 0.12f, .invert_right_y = true, .swap = false});
			QCOMPARE(input.state().left_x, int16_t(0));
			// The far end of the way stays in reach
			QCOMPARE(input.state().right_x, int16_t(32767));
			QCOMPARE(input.state().right_y, int16_t(32767));

			AdjustSticks(input, {.swap = true});
			QCOMPARE(input.state().left_x, int16_t(32767));
			QCOMPARE(input.state().right_x, int16_t(0));
		}

		void AShortPressIsTheButtonsOwn()
		{
			auto stick = Held();
			QCOMPARE(stick.Apply(Input(gyro_button), 0).state().buttons, 0u);
			QCOMPARE(stick.Apply(Input(0), 50 * ms).state().buttons, gyro_button);
			QVERIFY(stick.NeedsTick());
			QCOMPARE(stick.Apply(Input(0), 151 * ms).state().buttons, 0u);
			QVERIFY(!stick.NeedsTick());
		}

		void ALongPressWithoutTheStickIsTheButtonsOwn()
		{
			auto stick = Held();
			stick.Apply(Input(touch_button), 0);
			QCOMPARE(stick.Apply(Input(touch_button), 501 * ms).state().buttons, touch_button);
			// The stick is the game's again
			QCOMPARE(stick.Apply(Input(touch_button, 30000), 600 * ms).state().right_x, int16_t(30000));
			QCOMPARE(stick.Apply(Input(0), 700 * ms).state().buttons, 0u);
		}

		void HoldingTurnsTheGyroInsteadOfTheStick()
		{
			auto stick = Held();
			stick.Apply(Input(gyro_button), 0);
			ChiakiControllerState out;
			for(uint64_t t = 4; t <= 400; t += 4)
				out = stick.Apply(Input(gyro_button, 32767, 0), t * ms);
			QCOMPARE(out.state().buttons, 0u);
			QCOMPARE(out.state().right_x, int16_t(0));
			// To the right is a negative yaw
			QVERIFY(out.state().gyro_y < -3.5f);
			QVERIFY(std::abs(out.state().accel_y - 1) < 0.01f);

			out = stick.Apply(Input(0, 0, 0), 404 * ms);
			QCOMPARE(out.state().gyro_y, 0.0f);
			QCOMPARE(out.state().buttons, 0u);
		}

		void TiltingStopsBeforeStraightUp()
		{
			auto stick = Held(StickGyroMode::Always);
			ChiakiControllerState out;
			for(uint64_t t = 0; t <= 3000; t += 4)
				out = stick.Apply(Input(0, 0, -32767), t * ms);
			const float pitch = std::asin(std::clamp(-out.state().accel_z, -1.0f, 1.0f)) * 180 / 3.14159265f;
			QVERIFY2(pitch > 75 && pitch < 85, qPrintable(QString::number(pitch)));
			QCOMPARE(out.state().gyro_x, 0.0f);
		}

		void HoldingPutsAFingerOnTheTouchpad()
		{
			auto stick = Held();
			stick.Apply(Input(touch_button), 0);
			auto out = stick.Apply(Input(touch_button, 32767, 0), 10 * ms);
			const auto first = out.state().touches[0];
			QVERIFY(first.id >= 0);
			QCOMPARE(first.x, uint16_t(std::lround(1919 * 0.95)));
			QCOMPARE(out.state().buttons, 0u);
			QCOMPARE(out.state().right_x, int16_t(0));

			// It stays the same finger back at the centre
			out = stick.Apply(Input(touch_button), 20 * ms);
			QCOMPARE(out.state().touches[0].id, first.id);
			QCOMPARE(out.state().touches[0].x, uint16_t(960));

			out = stick.Apply(Input(0), 30 * ms);
			QVERIFY(out.state().touches[0].id < 0);
			stick.Apply(Input(touch_button), 40 * ms);
			out = stick.Apply(Input(touch_button, 0, 32767), 50 * ms);
			QVERIFY(out.state().touches[0].id != first.id);
		}

		void ATapOfTheTouchButtonClicksTheTouchpad()
		{
			auto stick = Held();
			stick.Apply(Input(touch_button), 0);
			auto out = stick.Apply(Input(0), 50 * ms);
			QCOMPARE(out.state().buttons, uint32_t(CHIAKI_CONTROLLER_BUTTON_TOUCHPAD));
			out = stick.Apply(Input(0), 200 * ms);
			QCOMPARE(out.state().buttons, 0u);

			// Held still for longer, it is the button itself
			stick.Apply(Input(touch_button), 300 * ms);
			out = stick.Apply(Input(touch_button), 900 * ms);
			QCOMPARE(out.state().buttons, touch_button);
		}

		void PressingTheStickInClicksWhereTheFingerIs()
		{
			constexpr uint32_t r3 = CHIAKI_CONTROLLER_BUTTON_R3;
			// Without the touch button it is the stick's own click
			auto plain = Held(StickGyroMode::Off);
			QCOMPARE(plain.Apply(Input(r3), 0).state().buttons, r3);
			// One pressed before the touch button stays its own, here holding for gyro
			auto stick = Held();
			stick.Apply(Input(r3), 0);
			stick.Apply(Input(r3 | touch_button), 5 * ms);
			auto first = stick.Apply(Input(r3 | touch_button, 32767, 0), 8 * ms);
			QVERIFY(!(first.state().buttons & CHIAKI_CONTROLLER_BUTTON_TOUCHPAD));
			stick.Apply(Input(0), 10 * ms);
			stick.Apply(Input(0), 15 * ms);

			stick.Apply(Input(touch_button), 20 * ms);
			auto out = stick.Apply(Input(touch_button, 32767, 0), 30 * ms);
			QVERIFY(out.state().touches[0].id >= 0);
			QCOMPARE(out.state().buttons, 0u);
			out = stick.Apply(Input(touch_button | r3, 32767, 0), 40 * ms);
			QCOMPARE(out.state().buttons, uint32_t(CHIAKI_CONTROLLER_BUTTON_TOUCHPAD));
			QVERIFY(out.state().touches[0].id >= 0);
			QVERIFY(out.state().touches[0].x > 1500);
			out = stick.Apply(Input(touch_button, 32767, 0), 50 * ms);
			QCOMPARE(out.state().buttons, 0u);
			QVERIFY(out.state().touches[0].id >= 0);

			// Letting go of the touch button first lifts the finger, and the stick's click stays held back until it's let go
			stick.Apply(Input(touch_button | r3, 32767, 0), 60 * ms);
			out = stick.Apply(Input(r3), 70 * ms);
			QCOMPARE(out.state().buttons, 0u);
			QCOMPARE(out.state().touches[0].id, int8_t(-1));
			out = stick.Apply(Input(r3), 300 * ms);
			QCOMPARE(out.state().buttons, 0u);
			stick.Apply(Input(0), 310 * ms);

			// Without moving the stick, the click is in the middle, and letting go of the touch button is no tap
			stick.Apply(Input(touch_button), 400 * ms);
			out = stick.Apply(Input(touch_button | r3), 420 * ms);
			QCOMPARE(out.state().buttons, uint32_t(CHIAKI_CONTROLLER_BUTTON_TOUCHPAD));
			QVERIFY(out.state().touches[0].id >= 0);
			QVERIFY(std::abs(out.state().touches[0].x - 960) < 5);
			stick.Apply(Input(touch_button), 430 * ms);
			out = stick.Apply(Input(0), 440 * ms);
			QCOMPARE(out.state().buttons, 0u);
		}

		void AHeldTouchpadHalfStaysBesideTheStick()
		{
			auto stick = Held();
			stick.Apply(Input(touch_button), 0);
			ChiakiControllerState given = Input(touch_button | CHIAKI_CONTROLLER_BUTTON_TOUCHPAD, 32767, 0);
			given.state().touches[0] = {touchpad_left_half_id, 480, 540};
			const auto out = stick.Apply(given, 10 * ms);
			QVERIFY(out.state().touches[0].id >= 0 && !IsTouchpadHalf(out.state().touches[0].id));
			QCOMPARE(out.state().touches[1].id, touchpad_left_half_id);
			QCOMPARE(out.state().touches[1].x, uint16_t(480));
			// The stick never hands out a half's id, however many fingers it puts down
			for(uint64_t t = 1; t < 300; t++)
			{
				const auto lifted = stick.Apply(Input(0), (20 + t * 2) * ms);
				Q_UNUSED(lifted);
				const auto down = stick.Apply(Input(touch_button), (21 + t * 2) * ms);
				QVERIFY(!IsTouchpadHalf(down.state().touches[0].id));
			}
		}

		void TheSameKeyIsTheSameUsageEverywhere()
		{
			// A, Return, left Shift, right arrow, keypad Enter, right Ctrl, Num Lock
			const uint32_t evdev[] = {30, 28, 42, 106, 96, 97, 69};
			const uint32_t windows[] = {0x1e, 0x1c, 0x2a, 0x14d, 0x11c, 0x11d, 0x145};
			const uint32_t mac[] = {0, 36, 56, 124, 76, 62, 71};
			const uint16_t usages[] = {0x04, 0x28, 0xe1, 0x4f, 0x58, 0xe4, 0x53};
			for(size_t i = 0; i < std::size(usages); i++)
			{
				QCOMPARE(HidKeyboard::UsageFromEvdev(evdev[i]), usages[i]);
				QCOMPARE(HidKeyboard::UsageFromWindowsScanCode(windows[i]), usages[i]);
				QCOMPARE(HidKeyboard::UsageFromMacKeyCode(mac[i]), usages[i]);
			}
			QCOMPARE(HidKeyboard::UsageFromEvdev(9999), uint16_t(0));
		}

		void KeysAreHeldUntilReleased()
		{
			HidKeyboard keyboard;
			QVERIFY(keyboard.Press(0xe1, true));
			QVERIFY(keyboard.Press(0x04, true));
			QVERIFY(!keyboard.Press(0x04, true));
			QVERIFY(!keyboard.Press(0, true));
			QCOMPARE(keyboard.State().modifiers(), libchiaking::play::KeyboardState::left_shift);
			QCOMPARE(keyboard.State().keys().size(), size_t(1));
			QVERIFY(keyboard.SetCapsLock(true));
			QVERIFY(keyboard.ReleaseAll());
			QVERIFY(!keyboard.ReleaseAll());
			QCOMPARE(keyboard.State().keys().size(), size_t(0));
			QCOMPARE(keyboard.State().leds(), libchiaking::play::KeyboardState::caps_lock);
			for(uint16_t usage = 4; usage < 24; usage++)
				keyboard.Press(usage, true);
			QCOMPARE(keyboard.State().keys().size(), libchiaking::play::KeyboardState::max_keys);
		}
};

QTEST_GUILESS_MAIN(StickInputTest)

#include "stickinput_test.moc"
