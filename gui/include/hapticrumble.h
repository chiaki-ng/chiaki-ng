// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_HAPTICRUMBLE_H
#define CHIAKI_HAPTICRUMBLE_H

#include "hapticblocks.h"

#include <array>
#include <cstddef>
#include <cstdint>

// Ported from the macOS app's HapticRumble, SwitchRumble, RumbleMix and HDRumblePacer.

// How strongly each side plays, 0 to 1
struct RumbleSides
{
	float left = 0.0f;
	float right = 0.0f;
	bool Silent() const { return !(left > 0.0f) && !(right > 0.0f); }
	bool operator==(const RumbleSides &) const = default;
};

// Turns the console's haptics into how strongly the motors of a controller without haptics should run.
//
// Follows the power of the signal (RMS) instead of its average, so a short click is felt as strongly as a
// steady vibration of the same power, and fades after a sound ends instead of cutting it off.
class HapticRumble
{
public:
	// As long as the macOS app's blocks. A shorter piece of a slow tick has only its loudest part, or none
	static constexpr std::size_t frames = 64;

	// Takes the console's pieces of any length and pushes them in blocks of that many frames
	void PushPieces(const std::uint8_t *pcm, std::size_t size, float gain, std::uint64_t now_ms);
	// Takes 16-bit stereo samples; ignores what isn't whole frames
	void Push(const std::uint8_t *pcm, std::size_t size, float gain, std::uint64_t now_ms);
	// For the two different motors of most controllers: some of each side is felt on the other too
	RumbleSides Linear(std::uint64_t now_ms, float scale) const;
	// For HD rumble, which has the same actuator on both sides: each keeps its own
	RumbleSides Curved(std::uint64_t now_ms, float scale) const;
	bool Playing(std::uint64_t now_ms) const;
	void Reset() { *this = HapticRumble(); }

private:
	using Levels = std::array<float, 2>;

	float Released(float level, std::uint64_t now_ms, float release_ms) const;

	HapticBlocksOf<frames> blocks;
	Levels envelope = {};
	Levels strength = {};
	std::uint64_t updated_ms = 0;
};

// The rumble packet of a Nintendo Switch Pro Controller, with a strength of its own for each side
namespace SwitchRumble
{
	using Actuator = std::array<std::uint8_t, 4>;
	using Packet = std::array<std::uint8_t, 10>;

	std::uint8_t Step(float amplitude);
	Actuator PackActuator(float amplitude);
	Packet PackSides(const RumbleSides &sides);
}

// The low and the high frequency motor, 0 to 65535
struct RumbleLevel
{
	std::uint16_t low = 0;
	std::uint16_t high = 0;

	static RumbleLevel OfConsole(std::uint8_t left, std::uint8_t right, float strength);
	static RumbleLevel OfHaptics(const RumbleSides &sides);
	RumbleLevel StrongerOf(const RumbleLevel &other) const;
	bool Differs(const RumbleLevel &other, int step) const;
	bool Off() const { return !low && !high; }
	bool operator==(const RumbleLevel &) const = default;
};

// Mixes a game's own rumble with haptics played as rumble, and limits how often a controller is told
class RumbleMix
{
public:
	// How long the controller plays what it is told, longer than the time until it is told again
	static constexpr std::uint32_t duration_ms = 600;
	static constexpr std::int64_t refresh_ms = 400;
	static constexpr std::int64_t least_ms = 30;
	// Rumble that the console doesn't renew stops after this
	static constexpr std::int64_t console_hold_ms = 5000;
	// The smallest change worth telling before the next refresh
	static constexpr int step = 1024;

	void SetConsole(std::uint8_t left, std::uint8_t right, std::int64_t now_ms);
	void SetHaptics(const RumbleLevel &level) { haptics = level; }
	RumbleLevel Console(std::int64_t now_ms, float strength) const;
	// What to tell the controller now; false for nothing
	bool Next(std::int64_t now_ms, float strength, RumbleLevel &level);
	// Forgets the haptics and what was sent, but not the game's own rumble
	void Silence();
	bool Playing() const { return playing; }

private:
	std::uint8_t console_left = 0;
	std::uint8_t console_right = 0;
	std::int64_t console_at = 0;
	RumbleLevel haptics;
	bool playing = false;
	RumbleLevel sent;
	std::int64_t sent_at = 0;
};

// Limits HD rumble to what the controller's connection can carry
class HDRumblePacer
{
public:
	static constexpr std::int64_t refresh_ms = 45;
	static constexpr std::int64_t least_wired_ms = 30;
	static constexpr std::int64_t least_wireless_ms = 45;
	static constexpr float step = 0.03f;

	// What to send now; false for nothing
	bool Next(const RumbleSides &wanted, std::int64_t now_ms, bool wired, RumbleSides &tone);
	// True when something was playing, so the controller has to be told to stop
	bool Stop();
	bool Playing() const { return playing; }

private:
	bool playing = false;
	RumbleSides sent;
	std::int64_t sent_at = 0;
};

#endif
