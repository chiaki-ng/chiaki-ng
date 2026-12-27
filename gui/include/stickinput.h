// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_STICKINPUT_H
#define CHIAKI_STICKINPUT_H

#include "chiakitypes.h"

#include <libchiaking/detail/controllers/motion.hpp>

#include <cstdint>
#include <optional>

// A button that does something else while it's held and the right stick moves. A short press, or a long one
// without the stick, is still the button's own.
class StickHold
{
	public:
		static constexpr uint64_t tap_us = 100000;
		static constexpr uint64_t pass_through_us = 500000;
		static constexpr float threshold = 0.25f;

		void Press(bool down, uint64_t now_us);
		void Stick(float magnitude);
		// Puts the finger down where the stick is, though it hasn't moved
		void Place() { if(phase == Phase::Held) phase = Phase::Steering; }
		// True when what the button does changed by itself
		bool Tick(uint64_t now_us);
		void Reset() { phase = Phase::Idle; }

		bool Steering() const { return phase == Phase::Steering; }
		// The right stick is kept from the console
		bool HoldsStick() const { return phase == Phase::Held || phase == Phase::Steering; }
		// The button's own press goes to the console
		bool PressesButton() const { return phase == Phase::Tapping || phase == Phase::PassingThrough; }
		bool Tapping() const { return phase == Phase::Tapping; }
		// Time alone can still change something
		bool NeedsTick() const { return phase == Phase::Held || phase == Phase::Tapping; }

	private:
		enum class Phase { Idle, Held, Steering, Tapping, PassingThrough };
		Phase phase = Phase::Idle;
		uint64_t since_us = 0;
};

// Saved in settings, so the values must not change
enum class StickGyroMode
{
	Automatic = 0, // While held, for controllers without motion sensors
	Off = 1,
	WhileHeld = 2,
	Always = 3
};

// How the sticks of every controller are read
struct StickOptions
{
	// From 0 to 1: how much around the centre is ignored
	float dead_zone = 0;
	bool invert_right_y = false;
	bool swap = false;
};

void AdjustSticks(ChiakiControllerState &input, const StickOptions &options);

// Gives one controller a gyro and a touchpad through its right stick
class StickInput
{
	public:
		struct Config
		{
			StickGyroMode gyro_mode = StickGyroMode::Off;
			uint32_t gyro_button = 0;
			uint32_t touch_button = 0;
			float touchpad_width = 1919;
			float touchpad_height = 1079;

			bool operator==(const Config &) const = default;
		};

		void Configure(const Config &config);
		// What the console gets for what the controller reports
		ChiakiControllerState Apply(const ChiakiControllerState &input, uint64_t now_us);
		// Apply has to run again though the controller reports nothing new
		bool NeedsTick() const;
		void Reset();

	private:
		bool GyroTurning() const;
		void Turn(float x, float y, uint64_t now_us);

		Config config;
		StickHold gyro_hold;
		StickHold touch_hold;
		bool gyro_down = false;
		bool touch_down = false;
		// The right stick's click is the touchpad's while the stick is a finger, until it's let go
		bool stick_clicks = false;
		bool stick_was_down = false;
		bool was_turning = false;
		bool turned = false;
		std::optional<uint64_t> last_turn_us;
		// The controller's attitude, as a quaternion
		libchiaking::controllers::Quaternion orientation{0, 0, 0, 1};
		libchiaking::controllers::MotionTracker motion;
		std::optional<uint8_t> touch_id;
		uint8_t next_touch_id = 0;
};

#endif // CHIAKI_STICKINPUT_H
