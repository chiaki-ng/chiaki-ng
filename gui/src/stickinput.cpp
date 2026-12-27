// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "stickinput.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <numbers>
#include <utility>

using libchiaking::controllers::MotionVector;
using libchiaking::controllers::Quaternion;

// Radians per second at full deflection, and how the stick ramps up to it
static constexpr float full_turn_rate = 4.0f;
static constexpr float turn_response = 1.8f;
static constexpr float pitch_limit = std::numbers::pi_v<float> * 80.0f / 180.0f;
static constexpr float turn_dead_zone = 0.12f;
static constexpr uint64_t max_turn_step_us = 100000;
// How far from the touchpad's centre a full deflection reaches
static constexpr float touch_reach = 0.45f;
static constexpr uint8_t touch_id_mask = libchiaking::controllers::ControllerInput::touch_id_mask;

void StickHold::Press(bool down, uint64_t now_us)
{
	if(down)
	{
		phase = Phase::Held;
		since_us = now_us;
	}
	else if(phase == Phase::Held)
	{
		phase = Phase::Tapping;
		since_us = now_us;
	}
	else
		phase = Phase::Idle;
}

void StickHold::Stick(float magnitude)
{
	if(phase == Phase::Held && magnitude > threshold)
		phase = Phase::Steering;
}

bool StickHold::Tick(uint64_t now_us)
{
	if(phase == Phase::Held && now_us - since_us >= pass_through_us)
		phase = Phase::PassingThrough;
	else if(phase == Phase::Tapping && now_us - since_us >= tap_us)
		phase = Phase::Idle;
	else
		return false;
	return true;
}

static Quaternion Multiplied(const Quaternion &a, const Quaternion &b)
{
	return {
		a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
		a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
		a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
		a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
	};
}

static Quaternion Rotation(float angle, float x, float y, float z)
{
	const float s = std::sin(angle / 2);
	return {x * s, y * s, z * s, std::cos(angle / 2)};
}

// A direction in the world as the controller sees it
static MotionVector InControllerAxes(const Quaternion &orientation, const MotionVector &world)
{
	const Quaternion inverse{-orientation.x, -orientation.y, -orientation.z, orientation.w};
	const Quaternion rotated = Multiplied(Multiplied(inverse, {world.x, world.y, world.z, 0}), orientation);
	return {rotated.x, rotated.y, rotated.z};
}

static int16_t PastDeadZone(int16_t value, float dead_zone)
{
	if(dead_zone <= 0 || dead_zone >= 1)
		return value;
	const float position = std::clamp(static_cast<float>(value) / 32767.0f, -1.0f, 1.0f);
	if(std::abs(position) <= dead_zone)
		return 0;
	// What is left of the way still covers the whole range
	const float reach = (std::abs(position) - dead_zone) / (1 - dead_zone);
	return static_cast<int16_t>(std::lround(std::copysign(reach, position) * 32767.0f));
}

void AdjustSticks(ChiakiControllerState &input, const StickOptions &options)
{
	auto &state = input.state();
	for(auto *axis : {&state.left_x, &state.left_y, &state.right_x, &state.right_y})
		*axis = PastDeadZone(*axis, options.dead_zone);
	if(options.swap)
	{
		std::swap(state.left_x, state.right_x);
		std::swap(state.left_y, state.right_y);
	}
	if(options.invert_right_y)
		state.right_y = static_cast<int16_t>(-std::max<int>(state.right_y, -32767));
}

void StickInput::Configure(const Config &next)
{
	if(next == config)
		return;
	config = next;
	Reset();
}

void StickInput::Reset()
{
	gyro_hold.Reset();
	touch_hold.Reset();
	gyro_down = false;
	touch_down = false;
	stick_clicks = false;
	stick_was_down = false;
	touch_id.reset();
	last_turn_us.reset();
}

bool StickInput::GyroTurning() const
{
	return config.gyro_mode == StickGyroMode::Always || (config.gyro_mode == StickGyroMode::WhileHeld && gyro_hold.Steering());
}

bool StickInput::NeedsTick() const
{
	return GyroTurning() || gyro_hold.NeedsTick() || touch_hold.NeedsTick();
}

void StickInput::Turn(float x, float y, uint64_t now_us)
{
	const float length = std::hypot(x, y);
	float pitch_rate = 0;
	float yaw_rate = 0;
	if(length > turn_dead_zone)
	{
		const float deflection = std::min((length - turn_dead_zone) / (1 - turn_dead_zone), 1.0f);
		const float scale = full_turn_rate * std::pow(deflection, turn_response) / length;
		pitch_rate = -y * scale;
		yaw_rate = -x * scale;
	}

	const MotionVector up{0, 1, 0};
	const float pitch = std::asin(std::clamp(-InControllerAxes(orientation, up).z, -1.0f, 1.0f));
	if((pitch >= pitch_limit && pitch_rate > 0) || (pitch <= -pitch_limit && pitch_rate < 0))
		pitch_rate = 0;

	if(last_turn_us && now_us > *last_turn_us)
	{
		const float seconds = static_cast<float>(std::min(now_us - *last_turn_us, max_turn_step_us)) / 1e6f;
		orientation = Multiplied(Multiplied(Rotation(yaw_rate * seconds, 0, 1, 0), orientation), Rotation(pitch_rate * seconds, 1, 0, 0));
		const float norm = std::sqrt(orientation.x * orientation.x + orientation.y * orientation.y
			+ orientation.z * orientation.z + orientation.w * orientation.w);
		orientation = {orientation.x / norm, orientation.y / norm, orientation.z / norm, orientation.w / norm};
	}
	last_turn_us = now_us;

	MotionVector gyro = InControllerAxes(orientation, {0, yaw_rate, 0});
	gyro.x += pitch_rate;
	const std::chrono::microseconds time(now_us);
	motion.accelerometer(InControllerAxes(orientation, up), time);
	motion.gyroscope(gyro, time);
	turned = true;
}

ChiakiControllerState StickInput::Apply(const ChiakiControllerState &input, uint64_t now_us)
{
	ChiakiControllerState output = input;
	auto &state = output.state();
	const float x = std::clamp(static_cast<float>(state.right_x) / 32767.0f, -1.0f, 1.0f);
	const float y = std::clamp(static_cast<float>(state.right_y) / 32767.0f, -1.0f, 1.0f);
	const float magnitude = std::min(std::hypot(x, y), 1.0f);

	// tap_button is what a quick press without moving the stick passes on
	const auto follow = [&](StickHold &hold, bool &was_down, uint32_t button, uint32_t tap_button) {
		if(!button)
			return;
		const bool down = (state.buttons & button) != 0;
		if(down != was_down)
			hold.Press(down, now_us);
		was_down = down;
		hold.Stick(magnitude);
		hold.Tick(now_us);
		state.buttons &= ~button;
		if(hold.PressesButton())
			state.buttons |= hold.Tapping() ? tap_button : button;
	};
	// A tap of the touch button clicks the touchpad, as in the macOS app
	follow(touch_hold, touch_down, config.touch_button, CHIAKI_CONTROLLER_BUTTON_TOUCHPAD);
	// Pressing the stick in presses the finger down, as on a touchpad, so a click lands where the finger is
	if(config.touch_button && config.touch_button != CHIAKI_CONTROLLER_BUTTON_R3)
	{
		const bool stick_down = (state.buttons & CHIAKI_CONTROLLER_BUTTON_R3) != 0;
		// Only a new press: one already down belongs to whatever it was pressed for, such as holding for gyro
		if(stick_down && !stick_was_down && touch_hold.HoldsStick())
		{
			touch_hold.Place();
			stick_clicks = true;
		}
		else if(!stick_down)
			stick_clicks = false;
		stick_was_down = stick_down;
		if(stick_clicks)
		{
			state.buttons &= ~CHIAKI_CONTROLLER_BUTTON_R3;
			if(touch_hold.Steering())
				state.buttons |= CHIAKI_CONTROLLER_BUTTON_TOUCHPAD;
		}
	}
	if(config.gyro_mode == StickGyroMode::WhileHeld && config.gyro_button != config.touch_button)
		follow(gyro_hold, gyro_down, config.gyro_button, config.gyro_button);

	const bool turning = GyroTurning();
	if(turning)
	{
		// The finger has the stick while both are asked for
		if(touch_hold.HoldsStick())
			Turn(0, 0, now_us);
		else
			Turn(x, y, now_us);
	}
	else if(was_turning)
	{
		const std::chrono::microseconds time(now_us);
		motion.accelerometer(InControllerAxes(orientation, {0, 1, 0}), time);
		motion.gyroscope({0, 0, 0}, time);
		last_turn_us.reset();
	}
	was_turning = turning;
	if(turned && config.gyro_mode != StickGyroMode::Off)
		motion.apply(state);

	if(touch_hold.Steering())
	{
		if(!touch_id)
		{
			touch_id = next_touch_id;
			next_touch_id = (next_touch_id + 1) & touch_id_mask;
			// Those are a touchpad half's
			while(IsTouchpadHalf(static_cast<int8_t>(next_touch_id)))
				next_touch_id = (next_touch_id + 1) & touch_id_mask;
		}
		// A touchpad half held by a button stays beside the stick's finger, so its click is still on its half
		libchiaking::controllers::ControllerTouch half{};
		for(const auto &touch : state.touches)
			if(IsTouchpadHalf(touch.id))
			{
				half = touch;
				break;
			}
		state.touches = {};
		state.touches[1] = half;
		state.touches[0] = {
			static_cast<int8_t>(*touch_id),
			static_cast<uint16_t>(std::lround((0.5f + x * touch_reach) * config.touchpad_width)),
			static_cast<uint16_t>(std::lround((0.5f + y * touch_reach) * config.touchpad_height)),
		};
	}
	else
		touch_id.reset();

	if(turning || gyro_hold.HoldsStick() || touch_hold.HoldsStick())
	{
		state.right_x = 0;
		state.right_y = 0;
	}
	return output;
}
