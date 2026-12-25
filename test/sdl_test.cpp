// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
#include "audiodevice.h"
#include "controllermanager.h"
#include "rumbleplayer.h"

#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTest>
#define SDL_MAIN_HANDLED
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <atomic>
#include <memory>
#include <vector>

class SdlTest : public QObject
{
	Q_OBJECT

private:
	// What makes a Switch controller still
	inline static const std::vector<uint8_t> still = {0x10, 0, 0, 1, 0x40, 0x40, 0, 1, 0x40, 0x40};

	// What the app last sent to the pretend controller
	struct Motors
	{
		Uint16 left = 0, right = 0;
		Uint16 most_left = 0, most_right = 0;
		std::vector<std::vector<uint8_t>> effects;
		bool takes_effects = true;
		// Refuses this many more
		int refuses = 0;
		// Refuses the packet that makes a Switch controller still
		bool takes_silence = true;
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
				auto *motors = static_cast<Motors *>(userdata);
				motors->left = left;
				motors->right = right;
				motors->most_left = std::max(motors->most_left, left);
				motors->most_right = std::max(motors->most_right, right);
				return true;
			};
		if(motors)
			desc.SendEffect = [](void *userdata, const void *data, int size) {
				auto *motors = static_cast<Motors *>(userdata);
				const auto *bytes = static_cast<const uint8_t *>(data);
				const std::vector<uint8_t> effect(bytes, bytes + size);
				const bool takes = motors->takes_effects && motors->refuses == 0 && (motors->takes_silence || effect != still);
				motors->refuses = std::max(motors->refuses - 1, 0);
				if(takes)
					motors->effects.push_back(effect);
				return takes;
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

	static AudioDevice::Options Haptics()
	{
		AudioDevice::Options options;
		options.name = AudioDevice::Names(false).value(0);
		options.spec = {SDL_AUDIO_S16, 4, 48000};
		options.least_channels = 4;
		return options;
	}

	static AudioDevice::Options Sound()
	{
		AudioDevice::Options options;
		options.spec = {SDL_AUDIO_S16, 2, 48000};
		return options;
	}

	// The first to open a device decides its channels, and the sound may have moved to the DualSense by itself
	void haptics_open_where_stereo_sound_already_plays()
	{
		for(const bool tells : {false, true})
		{
			if(tells)
				AudioDevice::SetChannelReader([](SDL_AudioDeviceID) { return 4; });
			AudioDevice sound, haptics;
			QVERIFY2(sound.Open(Sound()), SDL_GetError());
			QVERIFY(sound.Uses(Haptics().name));
			QCOMPARE(AudioDevice::Channels(Haptics().name), tells ? 4 : 0);
			QVERIFY(!haptics.Open(Haptics()));
			int released = 0, reopened = 0;
			const auto release = [&] { released++; sound.Close(); };
			const auto reopen = [&] { reopened++; QVERIFY(haptics.IsOpen()); QVERIFY(sound.Open(Sound())); };
			QVERIFY2(haptics.OpenBeside(sound, Haptics(), release, reopen), SDL_GetError());
			QVERIFY(haptics.Description().startsWith("4 channels"));
			QVERIFY(sound.Description().startsWith("4 channels"));
			// The sound holds it with enough channels now, so it is left alone the next time
			haptics.Close();
			QVERIFY2(haptics.OpenBeside(sound, Haptics(), release, reopen), SDL_GetError());
			QCOMPARE(released, 1);
			QCOMPARE(reopened, 1);
		}
		AudioDevice::SetChannelReader(nullptr);
	}

	// SDL would open it with four and mix the haptics into the controller's speaker
	void haptics_leave_a_stereo_device_alone()
	{
		AudioDevice::SetChannelReader([](SDL_AudioDeviceID) { return 2; });
		AudioDevice sound, haptics;
		QVERIFY(!haptics.Open(Haptics()));
		QVERIFY(sound.Open(Sound()));
		const auto never = [] { QFAIL("the sound was interrupted"); };
		QVERIFY(!haptics.OpenBeside(sound, Haptics(), never, never));
		QVERIFY(sound.IsOpen());
		AudioDevice::SetChannelReader(nullptr);
	}

	// How many it has isn't known when the sound got there first, so it lets go once to find out
	void a_stereo_device_interrupts_the_sound_only_once()
	{
		AudioDevice sound, haptics;
		QVERIFY(sound.Open(Sound()));
		AudioDevice::SetChannelReader([](SDL_AudioDeviceID) { return 2; });
		int released = 0;
		for(int i = 0; i < 3; i++)
			QVERIFY(!haptics.OpenBeside(sound, Haptics(), [&] { released++; sound.Close(); }, [&] { QVERIFY(sound.Open(Sound())); }));
		QCOMPARE(released, 1);
		QVERIFY(sound.IsOpen());
		AudioDevice::SetChannelReader(nullptr);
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

	// SDL catches SIGINT and SIGTERM and only queues a quit event, which the app has to act on. Raising the signal
	// here would meet QTest's own handler, which SDL leaves in place, so the event is queued as SDL would
	void a_quit_event_asks_the_app_to_quit()
	{
		QSignalSpy quit(ControllerManager::GetInstance(), &ControllerManager::QuitRequested);
		SDL_Event event{};
		event.type = SDL_EVENT_QUIT;
		QVERIFY2(SDL_PushEvent(&event), SDL_GetError());
		QTRY_COMPARE(quit.count(), 1);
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

	// A block of haptics in two pieces, as the console sends them
	static void PushLeft(RumblePlayer &player)
	{
		std::vector<int16_t> pcm(64, 0);
		for(size_t i = 0; i < pcm.size(); i += 2)
			pcm[i] = i % 4 ? 16000 : -16000;
		for(int piece = 0; piece < 2; piece++)
			player.PushHaptics(reinterpret_cast<const uint8_t *>(pcm.data()), pcm.size() * 2, 1);
	}

	void haptics_rumble_on_their_own_side_and_mix_with_the_games_rumble()
	{
		Motors motors;
		const auto id = Attach(0x045e, 0x028e, &motors);
		auto *manager = ControllerManager::GetInstance();
		QTRY_VERIFY(manager->GetAvailableControllers().contains(static_cast<int>(id)));
		auto *controller = manager->OpenController(static_cast<int>(id));
		bool haptics = true;
		RumblePlayer player([&] { return QList<RumblePlayer::Target>{{static_cast<int>(id), controller, haptics}}; });
		QSignalSpy starting(&player, &RumblePlayer::MotorsStarting), stopped(&player, &RumblePlayer::MotorsStopped);

		PushLeft(player);
		QTRY_VERIFY(motors.left > 25000);
		QVERIFY(motors.right > 0 && motors.right < motors.left);
		QVERIFY(!starting.isEmpty());
		// Fades by itself
		QTRY_COMPARE(motors.left, Uint16(0));
		QTRY_COMPARE(stopped.size(), 1);

		player.SetConsoleRumble(0, 200);
		QTRY_COMPARE(motors.right, Uint16(51400));
		QCOMPARE(motors.left, Uint16(0));
		player.SetIntensity(0.5f);
		QTRY_COMPARE(motors.right, Uint16(25700));
		player.SetIntensity(0);
		QTRY_COMPARE(motors.right, Uint16(0));
		player.SetConsoleRumble(0, 0);
		player.SetIntensity(1);

		// They play natively somewhere, so the motors leave them alone
		haptics = false;
		motors.most_left = 0;
		PushLeft(player);
		QTest::qWait(60);
		QCOMPARE(motors.most_left, Uint16(0));
		controller->Unref();
		SDL_DetachVirtualJoystick(id);
	}

	void a_switch_controller_gets_hd_rumble_unless_the_game_rumbles()
	{
		Motors motors;
		const auto id = Attach(0x057e, 0x2009, &motors);
		auto *manager = ControllerManager::GetInstance();
		QTRY_VERIFY(manager->GetAvailableControllers().contains(static_cast<int>(id)));
		auto *controller = manager->OpenController(static_cast<int>(id));
		QVERIFY(controller->HasHDRumble());
		RumblePlayer player([&] { return QList<RumblePlayer::Target>{{static_cast<int>(id), controller, true}}; });

		PushLeft(player);
		QTRY_VERIFY(!motors.effects.empty());
		QCOMPARE(motors.effects[0].size(), size_t(10));
		QCOMPARE(motors.effects[0][0], uint8_t(0x10));
		QVERIFY(motors.effects[0][3] > 0x80);
		// The right side stays still, and at the end both do
		QCOMPARE(motors.effects[0][9], uint8_t(0x40));
		QTRY_VERIFY(motors.effects.back() == still);
		QCOMPARE(motors.most_left, Uint16(0));

		motors.effects.clear();
		player.SetConsoleRumble(100, 0);
		PushLeft(player);
		QTRY_VERIFY(motors.left > 0);
		QVERIFY(motors.effects.empty());
		player.SetConsoleRumble(0, 0);
		QTRY_COMPARE(motors.left, Uint16(0));

		// One refused packet doesn't end it
		motors.refuses = 1;
		motors.most_left = 0;
		PushLeft(player);
		QTRY_VERIFY(motors.effects.size() > 1 && motors.effects.back() == still);
		QCOMPARE(motors.refuses, 0);
		QCOMPARE(motors.most_left, Uint16(0));

		// The last packet is sent until it is taken, as the controller would play on otherwise
		motors.effects.clear();
		motors.takes_silence = false;
		PushLeft(player);
		QTRY_VERIFY(!motors.effects.empty());
		QTest::qWait(600);
		QVERIFY(motors.effects.back() != still);
		motors.takes_silence = true;
		QTRY_VERIFY(motors.effects.back() == still);
		const size_t taken = motors.effects.size();
		QTest::qWait(150);
		QCOMPARE(motors.effects.size(), taken);
		QCOMPARE(motors.most_left, Uint16(0));

		// Also when the haptics are cut off
		motors.effects.clear();
		PushLeft(player);
		QTRY_VERIFY(!motors.effects.empty());
		motors.takes_silence = false;
		player.Quiet({static_cast<int>(id), controller, true});
		motors.takes_silence = true;
		QTRY_VERIFY(motors.effects.back() == still);

		// Several in a row do end it, and then it gets ordinary rumble
		motors.takes_effects = false;
		QElapsedTimer timer;
		timer.start();
		while(!motors.most_left && timer.elapsed() < 3000)
		{
			PushLeft(player);
			QTest::qWait(20);
		}
		QVERIFY(motors.most_left > 0);

		// Nothing plays after the end, not even what the console holds
		motors.takes_effects = true;
		player.SetConsoleRumble(200, 200);
		QTRY_COMPARE(motors.left, Uint16(51400));
		player.Stop();
		QCOMPARE(motors.left, Uint16(0));
		motors.most_left = 0;
		player.SetConsoleRumble(100, 100);
		PushLeft(player);
		QTest::qWait(100);
		QCOMPARE(motors.most_left, Uint16(0));
		controller->Unref();
		SDL_DetachVirtualJoystick(id);
	}

	void a_controller_that_stops_playing_goes_still()
	{
		Motors pro_motors, motors;
		const auto pro_id = Attach(0x057e, 0x2009, &pro_motors), id = Attach(0x045e, 0x028e, &motors);
		auto *manager = ControllerManager::GetInstance();
		QTRY_VERIFY(manager->GetAvailableControllers().contains(static_cast<int>(pro_id)) && manager->GetAvailableControllers().contains(static_cast<int>(id)));
		auto *pro = manager->OpenController(static_cast<int>(pro_id));
		auto *controller = manager->OpenController(static_cast<int>(id));
		QList<RumblePlayer::Target> targets = {{static_cast<int>(pro_id), pro, true}};
		RumblePlayer player([&] { return targets; });
		PushLeft(player);
		QTRY_VERIFY(!pro_motors.effects.empty());
		targets.clear();
		QTRY_VERIFY(pro_motors.effects.back() == still);

		const QList<RumblePlayer::Target> ordinary = {{static_cast<int>(id), controller, true}};
		targets = ordinary;
		player.SetConsoleRumble(200, 0);
		QTRY_COMPARE(motors.left, Uint16(51400));
		targets.clear();
		QTRY_COMPARE(motors.left, Uint16(0));
		// What the console says meanwhile counts when it plays again
		player.SetConsoleRumble(0, 0);
		QTest::qWait(50);
		motors.most_left = 0;
		targets = {{static_cast<int>(id), controller, false}};
		PushLeft(player);
		QTest::qWait(100);
		QCOMPARE(motors.most_left, Uint16(0));
		player.Stop();
		pro->Unref();
		controller->Unref();
		SDL_DetachVirtualJoystick(pro_id);
		SDL_DetachVirtualJoystick(id);
	}

	void a_connection_that_never_takes_hd_rumble_gets_ordinary_rumble()
	{
		Motors motors;
		motors.takes_effects = false;
		const auto id = Attach(0x057e, 0x2009, &motors);
		auto *manager = ControllerManager::GetInstance();
		QTRY_VERIFY(manager->GetAvailableControllers().contains(static_cast<int>(id)));
		auto *controller = manager->OpenController(static_cast<int>(id));
		RumblePlayer player([&] { return QList<RumblePlayer::Target>{{static_cast<int>(id), controller, true}}; });
		PushLeft(player);
		QTRY_VERIFY(motors.most_left > 0);
		controller->Unref();
		SDL_DetachVirtualJoystick(id);
	}

	void a_dualsense_gets_its_haptics_back_when_rumble_ends()
	{
		Motors motors;
		const auto id = Attach(0x054c, 0x0ce6, &motors);
		auto *manager = ControllerManager::GetInstance();
		QTRY_VERIFY(manager->GetAvailableControllers().contains(static_cast<int>(id)));
		auto *controller = manager->OpenController(static_cast<int>(id));
		QVERIFY(controller->IsDualSense());
		motors.effects.clear();
		controller->SetHapticRumble(0x8000, 0x4000, RumbleMix::duration_ms);
		controller->SetHapticRumble(0, 0, RumbleMix::duration_ms);
		QCOMPARE(motors.effects.size(), size_t(2));
		QCOMPARE(motors.effects[0][3], uint8_t(0x80));
		QCOMPARE(motors.effects[0][2], uint8_t(0x40));
		QVERIFY(motors.effects[0][0] & 0x02);
		// The bits that keep the motors to rumble are off
		QCOMPARE(motors.effects[1][0] & 0x03, 0);
		QCOMPARE(motors.effects[1][38] & 0x04, 0);

		// Its own trigger strength holds through all of that
		ControllerManager::GetInstance()->SetDualSenseIntensity(0);
		controller->SetTriggerStrength(TriggerStrength::Weak);
		motors.effects.clear();
		controller->SetHapticRumble(0x8000, 0x4000, RumbleMix::duration_ms);
		controller->SetHapticRumble(0, 0, RumbleMix::duration_ms);
		QCOMPARE(motors.effects.size(), size_t(2));
		QVERIFY(motors.effects[0][36]);
		QCOMPARE(motors.effects[1][36], motors.effects[0][36]);

		// What the patched SDL publishes about the triggers goes to the console
		Press(controller, id, SDL_GAMEPAD_BUTTON_SOUTH);
		QVERIFY(!controller->GetState().state().trigger_states);
		SDL_SetNumberProperty(SDL_GetJoystickProperties(SDL_GetJoystickFromID(id)), "SDL.joystick.chiaki.trigger_state", 0x10000 | 5 << 8 | 2);
		Press(controller, id, SDL_GAMEPAD_BUTTON_SOUTH);
		QVERIFY(controller->GetState().state().trigger_states == (std::array<uint8_t, 2>{2, 5}));
		controller->Unref();
		SDL_DetachVirtualJoystick(id);
	}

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
		ControllerManager::SetButtonsByPos(true);
		QCOMPARE(Press(controller, id, SDL_GAMEPAD_BUTTON_SOUTH), uint32_t(CHIAKI_CONTROLLER_BUTTON_CROSS));
		QCOMPARE(Press(controller, id, SDL_GAMEPAD_BUTTON_NORTH), uint32_t(CHIAKI_CONTROLLER_BUTTON_PYRAMID));
		ControllerManager::SetButtonsByPos(false);
		QCOMPARE(Press(controller, id, SDL_GAMEPAD_BUTTON_SOUTH), uint32_t(CHIAKI_CONTROLLER_BUTTON_MOON));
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
