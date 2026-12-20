// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
#include "audiodevice.h"
#include "controllermanager.h"

#include <QSignalSpy>
#include <QTest>
#define SDL_MAIN_HANDLED
#include <SDL3/SDL_main.h>

#include <atomic>
#include <memory>
#include <vector>

class SdlTest : public QObject
{
	Q_OBJECT

private:
	// What the app last sent to the pretend controller
	struct Motors
	{
		Uint16 left = 0, right = 0;
	};

	static SDL_JoystickID Attach(Uint16 vendor, Uint16 product, Motors *motors = nullptr)
	{
		SDL_VirtualJoystickDesc desc;
		SDL_INIT_INTERFACE(&desc);
		desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
		desc.vendor_id = vendor;
		desc.product_id = product;
		desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
		desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
		desc.name = "Pretend controller";
		desc.userdata = motors;
		if(motors)
			desc.Rumble = [](void *userdata, Uint16 left, Uint16 right) {
				*static_cast<Motors *>(userdata) = {left, right};
				return true;
			};
		return SDL_AttachVirtualJoystick(&desc);
	}

	static uint32_t Press(Controller *controller, SDL_JoystickID id, SDL_GamepadButton button)
	{
		SDL_Joystick *joystick = SDL_GetJoystickFromID(id);
		SDL_SetJoystickVirtualButton(joystick, button, true);
		SDL_UpdateJoysticks();
		QTest::qWait(50);
		const uint32_t pressed = controller->GetState().state().buttons;
		SDL_SetJoystickVirtualButton(joystick, button, false);
		SDL_UpdateJoysticks();
		QTest::qWait(50);
		return pressed;
	}

private slots:
	void initTestCase()
	{
		SDL_SetMainReady();
		QVERIFY2(SDL_Init(SDL_INIT_AUDIO), SDL_GetError());
		ControllerManager::GetInstance();
	}

	void same_named_devices_get_numbers()
	{
		QCOMPARE(AudioDevice::NumberSameNames({"Speakers", "DualSense", "Speakers", "Speakers"}),
			QStringList({"Speakers", "DualSense", "Speakers (2)", "Speakers (3)"}));
		QCOMPARE(AudioDevice::NumberSameNames({}), QStringList());
	}

	void devices_open_by_the_name_in_settings()
	{
		const auto names = AudioDevice::Names(false);
		QVERIFY(!names.isEmpty());
		AudioDevice device;
		AudioDevice::Options options;
		options.name = names.last();
		options.spec = {SDL_AUDIO_S16, 2, 48000};
		QVERIFY2(device.Open(options), SDL_GetError());
		options.name = "Gone";
		QVERIFY(!device.Open(options));
		QVERIFY(!device.IsOpen());
		QVERIFY(!device.Queue("1234", 4));
		QCOMPARE(device.Queued(), size_t(0));
	}

	// The latency limits count bytes as they were queued, before SDL converts them for the device
	void queued_sound_is_counted_before_conversion()
	{
		AudioDevice device;
		AudioDevice::Options options;
		options.spec = {SDL_AUDIO_S16, 4, 48000};
		options.sample_frames = 480;
		options.queued_rate = 3000;
		QVERIFY2(device.Open(options), SDL_GetError());
		// Paused until told otherwise
		const std::vector<int16_t> second(3000 * 4, 1000);
		QVERIFY(device.Queue(second.data(), second.size() * 2));
		QCOMPARE(device.Queued(), second.size() * 2);
		QTest::qWait(100);
		QCOMPARE(device.Queued(), second.size() * 2);
		device.SetPaused(false);
		QTRY_VERIFY(device.Queued() < second.size() * 2);
		QVERIFY(device.Queued() > 0);
		device.Clear();
		QCOMPARE(device.Queued(), size_t(0));
		QVERIFY(device.Queue(second.data(), second.size() * 2));
	}

	void the_microphone_records_only_while_on()
	{
		std::atomic<size_t> got = 0;
		AudioDevice device;
		AudioDevice::Options options;
		options.spec = {SDL_AUDIO_S16, 1, 48000};
		options.sample_frames = 480;
		options.recorded = [&got](const uint8_t *, size_t size) { got += size; };
		QVERIFY2(device.Open(options), SDL_GetError());
		QTest::qWait(100);
		QCOMPARE(got.load(), size_t(0));
		device.SetPaused(false);
		QTRY_VERIFY(got.load() > 0);
		device.SetPaused(true);
		QTest::qWait(50);
		const size_t muted = got;
		QTest::qWait(100);
		QCOMPARE(got.load(), muted);
		device.Close();
	}

	void buttons_sticks_and_rumble_reach_the_controller()
	{
		Motors motors;
		const auto id = Attach(0x045e, 0x028e, &motors);
		QVERIFY2(id, SDL_GetError());
		auto *manager = ControllerManager::GetInstance();
		QTRY_VERIFY(manager->GetAvailableControllers().contains(static_cast<int>(id)));
		auto *controller = manager->OpenController(static_cast<int>(id));
		QVERIFY(controller && controller->IsConnected());
		QCOMPARE(controller->GetVIDPIDString(), "0x045e:0x028e");
		QVERIFY(!controller->IsWireless());
		QCOMPARE(Press(controller, id, SDL_GAMEPAD_BUTTON_SOUTH), uint32_t(CHIAKI_CONTROLLER_BUTTON_CROSS));
		QCOMPARE(Press(controller, id, SDL_GAMEPAD_BUTTON_START), uint32_t(CHIAKI_CONTROLLER_BUTTON_OPTIONS));
		QCOMPARE(controller->GetState().state().buttons, uint32_t(0));
		SDL_SetJoystickVirtualAxis(SDL_GetJoystickFromID(id), SDL_GAMEPAD_AXIS_LEFTX, 20000);
		SDL_UpdateJoysticks();
		QTRY_COMPARE(controller->GetState().state().left_x, int16_t(20000));
		controller->SetRumble(0x40, 0x80);
		QTRY_COMPARE(motors.left, Uint16(0x4000));
		QCOMPARE(motors.right, Uint16(0x8000));
		controller->SetRumble(0, 0);
		QTRY_COMPARE(motors.left, Uint16(0));
		SDL_DetachVirtualJoystick(id);
		QTRY_VERIFY(!manager->GetAvailableControllers().contains(static_cast<int>(id)));
		QVERIFY(!controller->IsConnected());
		controller->Unref();
	}

	// Last, as buttons by position can't be turned off again
	void nintendo_buttons_go_by_label_until_told_to_go_by_position()
	{
		const auto id = Attach(0x057e, 0x2009);
		QVERIFY2(id, SDL_GetError());
		auto *manager = ControllerManager::GetInstance();
		QTRY_VERIFY(manager->GetAvailableControllers().contains(static_cast<int>(id)));
		auto *controller = manager->OpenController(static_cast<int>(id));
		QVERIFY(controller && controller->IsConnected());
		QCOMPARE(Press(controller, id, SDL_GAMEPAD_BUTTON_SOUTH), uint32_t(CHIAKI_CONTROLLER_BUTTON_MOON));
		QCOMPARE(Press(controller, id, SDL_GAMEPAD_BUTTON_EAST), uint32_t(CHIAKI_CONTROLLER_BUTTON_CROSS));
		QCOMPARE(Press(controller, id, SDL_GAMEPAD_BUTTON_NORTH), uint32_t(CHIAKI_CONTROLLER_BUTTON_BOX));
		manager->SetButtonsByPos();
		QCOMPARE(Press(controller, id, SDL_GAMEPAD_BUTTON_SOUTH), uint32_t(CHIAKI_CONTROLLER_BUTTON_CROSS));
		QCOMPARE(Press(controller, id, SDL_GAMEPAD_BUTTON_NORTH), uint32_t(CHIAKI_CONTROLLER_BUTTON_PYRAMID));
		controller->Unref();
		SDL_DetachVirtualJoystick(id);
	}

	// Mappings are kept with the GUID SDL2 wrote, which must mean the same controller
	void stored_mappings_still_apply()
	{
		const char *guid = "030000005e0400008e02000000000000";
		char again[33];
		SDL_GUIDToString(SDL_StringToGUID(guid), again, sizeof(again));
		QCOMPARE(QString(again), guid);
		QVERIFY(SDL_AddGamepadMapping("030000005e0400008e02000000000000,Stored,a:b1,b:b0,platform:") >= 0);
	}
};

QTEST_GUILESS_MAIN(SdlTest)
#include "sdl_test.moc"
