// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "hapticrumble.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <utility>

static constexpr std::size_t channels = 2;
static constexpr std::size_t frame_size = channels * sizeof(std::int16_t);
static constexpr float full_scale = 32768.0f;
static constexpr float root_two = 1.41421356f;

// Below this a level counts as nothing
static constexpr float hold = 0.001f;

// How motors that differ follow the haptics
static constexpr float linear_release_ms = 30.0f;
static constexpr float linear_gate = 50.0f / full_scale;
// Some controllers drop the lowest 9 bits
static constexpr float linear_minimum = 512.0f / 65535.0f;
static constexpr float crossfeed = 0.35f;

// How HD rumble follows them: raised, as quiet tones are hard to feel
static constexpr float curve_release_ms = 60.0f;
static constexpr float curve_gate = 0.004f;
static constexpr float curve_floor = 0.06f;
static constexpr float curve_exponent = 0.6f;

static float LinearMotor(float strength)
{
	return strength < hold ? 0.0f : std::clamp(strength, linear_minimum, 1.0f);
}

static float CurvedMotor(float envelope)
{
	if(envelope < hold)
		return 0.0f;
	return curve_floor + (1.0f - curve_floor) * std::pow(std::min(envelope, 1.0f), curve_exponent);
}

float HapticRumble::Released(float level, std::uint64_t now_ms, float release_ms) const
{
	if(level <= 0.0f || now_ms <= updated_ms)
		return level;
	return level * std::exp(-static_cast<float>(now_ms - updated_ms) / release_ms);
}

void HapticRumble::PushPieces(const std::uint8_t *pcm, std::size_t size, float gain, std::uint64_t now_ms)
{
	if(size % frame_size != 0)
		return;
	blocks.Push(pcm, size, now_ms, [&](const auto &left, const auto &right) {
		std::array<std::int16_t, frames * channels> block;
		for(std::size_t i = 0; i < frames; i++)
		{
			block[i * channels] = left[i];
			block[i * channels + 1] = right[i];
		}
		Push(reinterpret_cast<const std::uint8_t *>(block.data()), sizeof(block), gain, now_ms);
	});
}

void HapticRumble::Push(const std::uint8_t *pcm, std::size_t size, float gain, std::uint64_t now_ms)
{
	if(size < frame_size || size % frame_size != 0 || !std::isfinite(gain) || gain < 0.0f)
		return;
	std::array<double, channels> power = {};
	for(std::size_t offset = 0; offset < size; offset += frame_size)
	{
		std::int16_t samples[channels];
		std::memcpy(samples, pcm + offset, frame_size);
		for(std::size_t channel = 0; channel < channels; channel++)
			power[channel] += static_cast<double>(samples[channel]) * samples[channel];
	}
	const double frames = static_cast<double>(size / frame_size);
	for(std::size_t channel = 0; channel < channels; channel++)
	{
		const float rms = static_cast<float>(std::sqrt(power[channel] / frames)) / full_scale;
		const float peak = gain * rms * root_two;
		envelope[channel] = std::max(peak < curve_gate ? 0.0f : peak, Released(envelope[channel], now_ms, curve_release_ms));
		strength[channel] = std::max(rms > linear_gate ? rms * gain : 0.0f, Released(strength[channel], now_ms, linear_release_ms));
	}
	updated_ms = std::max(updated_ms, now_ms);
}

RumbleSides HapticRumble::Linear(std::uint64_t now_ms, float scale) const
{
	if(!std::isfinite(scale) || scale <= 0.0f)
		return {};
	const float left = Released(strength[0], now_ms, linear_release_ms) * scale;
	const float right = Released(strength[1], now_ms, linear_release_ms) * scale;
	return {LinearMotor(std::max(left, right * crossfeed)), LinearMotor(std::max(right, left * crossfeed))};
}

RumbleSides HapticRumble::Curved(std::uint64_t now_ms, float scale) const
{
	if(!std::isfinite(scale) || scale <= 0.0f)
		return {};
	return {CurvedMotor(Released(envelope[0], now_ms, curve_release_ms) * scale),
		CurvedMotor(Released(envelope[1], now_ms, curve_release_ms) * scale)};
}

bool HapticRumble::Playing(std::uint64_t now_ms) const
{
	return !Linear(now_ms, 1.0f).Silent() || !Curved(now_ms, 1.0f).Silent();
}

// The strengths the controller knows
static constexpr std::array<std::uint16_t, 101> amplitude_steps = {
	0, 514, 775, 921, 1096, 1303, 1550, 1843, 2192, 2606, 3100, 3686,
	4383, 5213, 6199, 7372, 7698, 8039, 8395, 8767, 9155, 9560, 9984, 10426,
	10887, 11369, 11873, 12398, 12947, 13520, 14119, 14744, 15067, 15397, 15734, 16079,
	16431, 16790, 17158, 17534, 17918, 18310, 18711, 19121, 19540, 19967, 20405, 20851,
	21308, 21775, 22251, 22739, 23236, 23745, 24265, 24797, 25340, 25894, 26462, 27041,
	27633, 28238, 28856, 29488, 30134, 30794, 31468, 32157, 32861, 33581, 34316, 35068,
	35836, 36620, 37422, 38242, 39079, 39935, 40809, 41703, 42616, 43549, 44503, 45477,
	46473, 47491, 48531, 49593, 50679, 51789, 52923, 54082, 55266, 56476, 57713, 58977,
	60268, 61588, 62936, 64315, 65535,
};

std::uint8_t SwitchRumble::Step(float amplitude)
{
	if(!std::isfinite(amplitude) || amplitude <= 0.0f)
		return 0;
	const auto value = static_cast<std::uint32_t>(std::lround(std::min(amplitude, 1.0f) * 65535.0f));
	return static_cast<std::uint8_t>(std::distance(amplitude_steps.begin(),
		std::lower_bound(amplitude_steps.begin(), amplitude_steps.end(), value)));
}

SwitchRumble::Actuator SwitchRumble::PackActuator(float amplitude)
{
	const std::uint8_t step = Step(amplitude);
	// What the controller is told to be still
	if(step == 0)
		return {0x00, 0x01, 0x40, 0x40};
	// The tones SDL uses for its own rumble, played together
	return {0x74, static_cast<std::uint8_t>(step * 2),
		static_cast<std::uint8_t>(0x3d | ((step & 1) ? 0x80 : 0)), static_cast<std::uint8_t>(0x40 + step / 2)};
}

SwitchRumble::Packet SwitchRumble::PackSides(const RumbleSides &sides)
{
	Packet packet = {0x10};
	const Actuator left = PackActuator(sides.left), right = PackActuator(sides.right);
	std::copy(left.begin(), left.end(), packet.begin() + 2);
	std::copy(right.begin(), right.end(), packet.begin() + 6);
	return packet;
}

RumbleLevel RumbleLevel::OfConsole(std::uint8_t left, std::uint8_t right, float strength)
{
	const float gain = std::isfinite(strength) ? std::clamp(strength, 0.0f, 1.0f) * 257.0f : 0.0f;
	return {static_cast<std::uint16_t>(std::lround(left * gain)), static_cast<std::uint16_t>(std::lround(right * gain))};
}

RumbleLevel RumbleLevel::OfHaptics(const RumbleSides &sides)
{
	const auto motor = [](float level) -> std::uint16_t {
		if(!std::isfinite(level) || level <= 0.0f)
			return 0;
		return static_cast<std::uint16_t>(std::lround(std::min(level, 1.0f) * 65535.0f));
	};
	return {motor(sides.left), motor(sides.right)};
}

RumbleLevel RumbleLevel::StrongerOf(const RumbleLevel &other) const
{
	return {std::max(low, other.low), std::max(high, other.high)};
}

bool RumbleLevel::Differs(const RumbleLevel &other, int step) const
{
	return std::abs(low - other.low) >= step || std::abs(high - other.high) >= step;
}

void RumbleMix::SetConsole(std::uint8_t left, std::uint8_t right, std::int64_t now_ms)
{
	console_left = left;
	console_right = right;
	console_at = now_ms;
}

RumbleLevel RumbleMix::Console(std::int64_t now_ms, float strength) const
{
	if(now_ms < console_at || now_ms - console_at > console_hold_ms)
		return {};
	return RumbleLevel::OfConsole(console_left, console_right, strength);
}

bool RumbleMix::Next(std::int64_t now_ms, float strength, RumbleLevel &level)
{
	const RumbleLevel target = Console(now_ms, strength).StrongerOf(haptics);
	if(!playing)
	{
		if(target.Off())
			return false;
	}
	else
	{
		const std::int64_t elapsed = now_ms - sent_at;
		if(elapsed >= 0 && elapsed < least_ms)
			return false;
		if(!target.Off() && elapsed >= 0 && elapsed < refresh_ms && !target.Differs(sent, step))
			return false;
	}
	playing = !target.Off();
	sent = target;
	sent_at = now_ms;
	level = target;
	return true;
}

void RumbleMix::Silence()
{
	haptics = {};
	playing = false;
}

bool HDRumblePacer::Next(const RumbleSides &wanted, std::int64_t now_ms, bool wired, RumbleSides &tone)
{
	if(!playing)
	{
		if(wanted.Silent())
			return false;
	}
	else
	{
		const std::int64_t elapsed = now_ms - sent_at;
		if(elapsed >= 0 && elapsed < (wired ? least_wired_ms : least_wireless_ms))
			return false;
		const bool changed = std::abs(wanted.left - sent.left) >= step || std::abs(wanted.right - sent.right) >= step;
		if(!wanted.Silent() && !changed && elapsed >= 0 && elapsed < refresh_ms)
			return false;
	}
	playing = !wanted.Silent();
	sent = playing ? wanted : RumbleSides();
	sent_at = now_ms;
	tone = sent;
	return true;
}

bool HDRumblePacer::Stop()
{
	return std::exchange(playing, false);
}
