// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
#include "hapticblocks.h"
#include "hapticrumble.h"

#include <QTest>

#include <cmath>
#include <vector>

// A square wave, whose power is its height
static std::vector<int16_t> Tone(int16_t left, int16_t right)
{
	std::vector<int16_t> pcm;
	for(int frame = 0; frame < 64; frame++)
	{
		const int sign = frame % 2 ? -1 : 1;
		pcm.push_back(static_cast<int16_t>(left * sign));
		pcm.push_back(static_cast<int16_t>(right * sign));
	}
	return pcm;
}

static HapticRumble Pushed(const std::vector<int16_t> &pcm, float gain, uint64_t now)
{
	HapticRumble rumble;
	rumble.Push(reinterpret_cast<const uint8_t *>(pcm.data()), pcm.size() * 2, gain, now);
	return rumble;
}

static bool Near(float a, float b) { return std::abs(a - b) <= 0.0001f; }

class HapticsTest : public QObject
{
	Q_OBJECT

private slots:
	void pieces_of_any_length_become_whole_blocks()
	{
		// The console's pieces are 16 or 32 stereo samples long
		std::vector<int16_t> pcm;
		for(int16_t i = 0; i < 96; i++)
			pcm.insert(pcm.end(), {i, static_cast<int16_t>(-i)});
		const auto *bytes = reinterpret_cast<const uint8_t *>(pcm.data());
		HapticBlocks blocks;
		std::vector<int16_t> left, right;
		size_t count = 0;
		const auto keep = [&](const HapticBlocks::Side &l, const HapticBlocks::Side &r) {
			left.insert(left.end(), l.begin(), l.end());
			right.insert(right.end(), r.begin(), r.end());
			count++;
		};
		blocks.Push(bytes, 64, 1000, keep);
		QCOMPARE(count, size_t(0));
		blocks.Push(bytes + 64, 128, 1005, keep);
		QCOMPARE(count, size_t(1));
		blocks.Push(bytes + 192, 192, 1015, keep);
		QCOMPARE(count, size_t(3));
		for(int16_t i = 0; i < 90; i++)
		{
			QCOMPARE(left[i], i);
			QCOMPARE(right[i], int16_t(-i));
		}
	}

	void a_pause_drops_what_was_held()
	{
		const std::vector<int16_t> loud(40, 1000), quiet(60, 0);
		HapticBlocks blocks;
		const auto none = [](const HapticBlocks::Side &, const HapticBlocks::Side &) { QFAIL("no whole block"); };
		blocks.Push(reinterpret_cast<const uint8_t *>(loud.data()), 80, 1000, none);
		int16_t first = 1;
		blocks.Push(reinterpret_cast<const uint8_t *>(quiet.data()), 120, 2000,
			[&first](const HapticBlocks::Side &left, const HapticBlocks::Side &) { first = left[0]; });
		QCOMPARE(first, int16_t(0));
	}

	void the_consoles_pieces_rumble_like_whole_blocks()
	{
		// 20 Hz ticks and a steady tone, as the same rumble must come of them however they are cut
		std::vector<int16_t> pcm;
		for(int frame = 0; frame < 3000; frame++)
		{
			const int tick = frame % 150 < 4 ? 20000 : 0;
			pcm.insert(pcm.end(), {static_cast<int16_t>(tick), static_cast<int16_t>(frame % 8 < 4 ? 6000 : -6000)});
		}
		const auto *bytes = reinterpret_cast<const uint8_t *>(pcm.data());
		for(const size_t piece : {size_t(16), size_t(32), size_t(48)})
		{
			HapticRumble whole, pieces;
			size_t played = 0;
			for(size_t frame = 0; frame + piece <= 3000; frame += piece)
			{
				const uint64_t now = 1000 + (frame + piece) / 3;
				pieces.PushPieces(bytes + frame * 4, piece * 4, 1, now);
				for(; (played + 1) * 64 <= frame + piece; played++)
					whole.Push(bytes + played * 256, 256, 1, now);
				QVERIFY(pieces.Linear(now, 1) == whole.Linear(now, 1));
				QVERIFY(pieces.Curved(now, 1) == whole.Curved(now, 1));
			}
			QVERIFY(played > 40);
		}
	}

	void the_end_of_old_haptics_doesnt_join_new_ones()
	{
		const auto loud = Tone(30000, 30000), quiet = Tone(0, 0);
		HapticRumble rumble;
		rumble.PushPieces(reinterpret_cast<const uint8_t *>(loud.data()), 128, 1, 1000);
		rumble.PushPieces(reinterpret_cast<const uint8_t *>(quiet.data()), 256, 1, 2000);
		QVERIFY(!rumble.Playing(2000));
		rumble.PushPieces(reinterpret_cast<const uint8_t *>(loud.data()), 255, 1, 2010);
		rumble.PushPieces(reinterpret_cast<const uint8_t *>(loud.data()), 128, 1, 2020);
		QVERIFY(!rumble.Playing(2020));
		rumble.PushPieces(reinterpret_cast<const uint8_t *>(loud.data()), 128, 1, 2030);
		QVERIFY(rumble.Playing(2030));
	}

	// The macOS app's tests for haptics as rumble, from here to the end

	void quiet_haptics_leave_the_motors_off()
	{
		QVERIFY(Pushed(Tone(0, 0), 1, 10).Linear(10, 1).Silent());
		QVERIFY(Pushed(Tone(40, 40), 1, 20).Linear(20, 1).Silent());
		QVERIFY(!Pushed(Tone(40, 40), 1, 20).Playing(20));
	}

	void each_side_drives_its_own_motor()
	{
		const auto left = Pushed(Tone(16000, 0), 1, 100).Linear(100, 1);
		QVERIFY(left.left > 0.45f && left.left < 0.55f);
		QVERIFY(left.right > 0 && left.right < left.left);
		const auto right = Pushed(Tone(0, 16000), 1, 100).Linear(100, 1);
		QVERIFY(Near(right.left, left.right) && Near(right.right, left.left));
	}

	void gain_scales_and_saturates()
	{
		const auto pcm = Tone(4000, 4000);
		QVERIFY(Pushed(pcm, 2.4f, 50).Linear(50, 1).left > Pushed(pcm, 1, 50).Linear(50, 1).left);
		QVERIFY(Pushed(pcm, 0, 50).Linear(50, 1).Silent());
		const auto full = Pushed(Tone(32767, 32767), 2.4f, 50).Linear(50, 1);
		QVERIFY(full.left > 0.999f && full.left <= 1 && full.right > 0.999f && full.right <= 1);
	}

	void the_consoles_intensity_reduces_the_motors()
	{
		const auto rumble = Pushed(Tone(12000, 12000), 1, 10);
		QVERIFY(rumble.Linear(10, 0.33f).left > 0 && rumble.Linear(10, 0.33f).left < rumble.Linear(10, 1).left);
		QVERIFY(rumble.Linear(10, 0).Silent());
		QVERIFY(rumble.Curved(10, 0).Silent());
	}

	void rumble_fades_after_the_haptics_stop()
	{
		auto rumble = Pushed(Tone(12000, 12000), 1, 1000);
		const float start = rumble.Linear(1000, 1).left, soon = rumble.Linear(1030, 1).left, tail = rumble.Linear(1060, 1).left;
		QVERIFY(soon < start && tail < soon && tail > 0);
		QVERIFY(rumble.Linear(1500, 1).Silent());
		const auto quiet = Tone(0, 0);
		rumble.Push(reinterpret_cast<const uint8_t *>(quiet.data()), quiet.size() * 2, 1, 1020);
		QVERIFY(rumble.Linear(1020, 1).left > 0 && rumble.Linear(1020, 1).left < start);
	}

	void malformed_haptics_are_ignored()
	{
		const auto pcm = Tone(20000, 20000);
		const auto *bytes = reinterpret_cast<const uint8_t *>(pcm.data());
		HapticRumble rumble;
		rumble.Push(bytes, 255, 1, 10);
		rumble.Push(bytes, 2, 1, 10);
		rumble.Push(bytes, 256, NAN, 10);
		rumble.Push(bytes, 256, -1, 10);
		QVERIFY(rumble.Linear(10, 1).Silent());
	}

	void hd_rumble_keeps_each_side_to_itself()
	{
		const auto rumble = Pushed(Tone(16000, 0), 1, 100);
		const auto sides = rumble.Curved(100, 1), motors = rumble.Linear(100, 1);
		QVERIFY(sides.left > motors.left);
		QCOMPARE(sides.right, 0.0f);
		QVERIFY(motors.right > 0);
	}

	void faint_haptics_get_the_least_a_motor_takes()
	{
		QVERIFY(Near(Pushed(Tone(1000, 1000), 1, 10).Linear(10, 1).left, 1000.0f / 32768));
		const auto faint = Pushed(Tone(60, 60), 1, 10);
		QVERIFY(Near(faint.Linear(10, 1).left, 512.0f / 65535));
		QVERIFY(faint.Linear(200, 1).Silent());
	}

	void clicks_rumble_like_a_steady_tone_of_the_same_power()
	{
		std::vector<int16_t> clicks(128, 0);
		for(int frame = 0; frame < 64; frame += 16)
			clicks[frame * 2] = 16000;
		QVERIFY(Near(Pushed(clicks, 1, 100).Linear(100, 1).left, Pushed(Tone(4000, 0), 1, 100).Linear(100, 1).left));
	}

	void switch_amplitudes_follow_the_controllers_table()
	{
		QCOMPARE(SwitchRumble::Step(0), uint8_t(0));
		QCOMPARE(SwitchRumble::Step(-1), uint8_t(0));
		QCOMPARE(SwitchRumble::Step(1), uint8_t(100));
		QCOMPARE(SwitchRumble::Step(2), uint8_t(100));
		QCOMPARE(SwitchRumble::Step(514.0f / 65535), uint8_t(1));
		QCOMPARE(SwitchRumble::Step(0.5f), uint8_t(68));
	}

	void switch_packets_carry_each_side()
	{
		QVERIFY(SwitchRumble::PackActuator(0) == SwitchRumble::Actuator({0x00, 0x01, 0x40, 0x40}));
		QVERIFY(SwitchRumble::PackActuator(1) == SwitchRumble::Actuator({0x74, 0xc8, 0x3d, 0x72}));
		QVERIFY(SwitchRumble::PackActuator(514.0f / 65535) == SwitchRumble::Actuator({0x74, 0x02, 0xbd, 0x40}));
		QVERIFY(SwitchRumble::PackSides({1, 0}) == SwitchRumble::Packet({0x10, 0x00, 0x74, 0xc8, 0x3d, 0x72, 0x00, 0x01, 0x40, 0x40}));
	}

	void levels_scale_console_bytes_and_haptics()
	{
		QVERIFY(RumbleLevel::OfConsole(255, 128, 1) == RumbleLevel(65535, 32896));
		QVERIFY(RumbleLevel::OfConsole(200, 100, 0.5f) == RumbleLevel(25700, 12850));
		QVERIFY(RumbleLevel::OfConsole(200, 100, 3) == RumbleLevel::OfConsole(200, 100, 1));
		QVERIFY(RumbleLevel::OfConsole(200, 100, NAN).Off());
		QVERIFY(RumbleLevel::OfHaptics({1, 0.5f}) == RumbleLevel(65535, 32768));
		QVERIFY(RumbleLevel::OfHaptics({4, -1}) == RumbleLevel(65535, 0));
		QVERIFY(RumbleLevel::OfHaptics({NAN, INFINITY}).Off());
	}

	void the_stronger_source_plays_on_each_motor()
	{
		RumbleMix mix;
		RumbleLevel level;
		QVERIFY(!mix.Next(0, 1, level));
		mix.SetConsole(160, 4, 1000);
		mix.SetHaptics({10000, 30000});
		QVERIFY(mix.Next(1000, 1, level));
		QVERIFY(level == RumbleLevel(41120, 30000));
		mix.SetHaptics({});
		QVERIFY(!mix.Next(1010, 1, level));
		QVERIFY(mix.Next(1040, 1, level));
		QVERIFY(level == RumbleLevel(41120, 1028));
		mix.SetConsole(0, 0, 1050);
		QVERIFY(!mix.Next(1050, 1, level));
		QVERIFY(mix.Next(1080, 1, level));
		QVERIFY(level.Off() && !mix.Playing());
		QVERIFY(!mix.Next(1090, 1, level));
	}

	void strength_changes_reach_held_rumble()
	{
		RumbleMix mix;
		RumbleLevel level;
		mix.SetConsole(200, 200, 0);
		QVERIFY(mix.Next(0, 1, level));
		QVERIFY(level == RumbleLevel(51400, 51400));
		QVERIFY(mix.Next(50, 0.5f, level));
		QVERIFY(level == RumbleLevel(25700, 25700));
		QVERIFY(mix.Next(90, 0, level));
		QVERIFY(level.Off());
		QVERIFY(mix.Console(1000, 0.5f) == RumbleLevel(25700, 25700));
	}

	void held_rumble_stops_when_the_console_goes_quiet()
	{
		RumbleMix mix;
		RumbleLevel level;
		mix.SetConsole(255, 255, 100000);
		QVERIFY(mix.Next(100000, 1, level));
		QVERIFY(level == RumbleLevel(65535, 65535));
		QVERIFY(mix.Next(104900, 1, level));
		QVERIFY(level == RumbleLevel(65535, 65535));
		QVERIFY(mix.Next(105200, 1, level));
		QVERIFY(level.Off());
		QVERIFY(mix.Console(99000, 1).Off());
	}

	void commands_are_limited_and_renewed()
	{
		RumbleMix mix;
		RumbleLevel level;
		mix.SetHaptics({20000, 20000});
		QVERIFY(mix.Next(10000, 1, level));
		QVERIFY(level == RumbleLevel(20000, 20000));
		mix.SetHaptics({});
		QVERIFY(!mix.Next(10004, 1, level));
		mix.SetHaptics({30000, 20000});
		QVERIFY(mix.Next(10031, 1, level));
		QVERIFY(level == RumbleLevel(30000, 20000));
		mix.SetHaptics({30500, 20000});
		QVERIFY(!mix.Next(10200, 1, level));
		QVERIFY(mix.Next(10500, 1, level));
		QVERIFY(level == RumbleLevel(30500, 20000));
		QVERIFY(mix.Next(5000, 1, level));
		QVERIFY(level == RumbleLevel(30500, 20000));
		QVERIFY(RumbleMix::refresh_ms < RumbleMix::duration_ms);
	}

	void silencing_keeps_the_games_own_rumble()
	{
		RumbleMix mix;
		RumbleLevel level;
		mix.SetConsole(100, 0, 2000);
		mix.SetHaptics({0, 30000});
		QVERIFY(mix.Next(2000, 1, level));
		mix.Silence();
		QVERIFY(!mix.Playing());
		QVERIFY(mix.Next(3000, 1, level));
		QVERIFY(level == RumbleLevel(25700, 0));
		mix.SetConsole(0, 0, 4000);
		QVERIFY(mix.Next(4000, 1, level));
		QVERIFY(level.Off());
		QVERIFY(!mix.Next(5000, 1, level));
	}

	void hd_rumble_is_paced_and_stops_once()
	{
		HDRumblePacer pacer;
		RumbleSides tone;
		QVERIFY(!pacer.Next({}, 0, true, tone));
		QVERIFY(pacer.Next({0.5f, 0}, 1000, true, tone));
		QVERIFY(!pacer.Next({0.9f, 0}, 1020, true, tone));
		QVERIFY(pacer.Next({0.9f, 0}, 1030, true, tone));
		QVERIFY(tone == RumbleSides(0.9f, 0));
		QVERIFY(!pacer.Next({}, 1040, true, tone));
		QVERIFY(pacer.Next({}, 1070, true, tone));
		QVERIFY(tone.Silent() && !pacer.Playing());
		QVERIFY(!pacer.Next({}, 1200, true, tone));
		QVERIFY(!pacer.Stop());
		QVERIFY(pacer.Next({1, 1}, 2000, true, tone));
		QVERIFY(pacer.Stop());
		QVERIFY(!pacer.Stop());
	}

	void steady_hd_rumble_waits_for_the_refresh()
	{
		HDRumblePacer pacer;
		RumbleSides tone;
		QVERIFY(pacer.Next({0.5f, 0.2f}, 0, true, tone));
		QVERIFY(!pacer.Next({0.51f, 0.2f}, 31, true, tone));
		QVERIFY(pacer.Next({0.51f, 0.2f}, 45, true, tone));
	}

	void hd_rumble_waits_longer_without_a_cable()
	{
		HDRumblePacer pacer;
		RumbleSides tone;
		QVERIFY(pacer.Next({0.2f, 0}, 0, false, tone));
		QVERIFY(!pacer.Next({0.9f, 0}, 31, false, tone));
		QVERIFY(pacer.Next({0.9f, 0}, 45, false, tone));
	}
};

QTEST_GUILESS_MAIN(HapticsTest)
#include "haptics_test.moc"
