// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// The console's haptic audio, turned into the DualSense's Bluetooth waveform reports.
//
// The console sends stereo 16-bit haptic samples. Over USB they play through the controller's audio
// interface; over Bluetooth they go in output reports of 31 signed 8-bit stereo frames, which the
// controller plays over about 16 ms. The stream keeps up to 96 frames: when more arrive it drops the
// quietest run, so effects keep their peaks, and it drops frames older than 30 ms, so late haptics don't
// play late. Silence that arrives with nothing held is skipped.
class DualSenseWave
{
public:
	// One output report, ready for SDL_GameControllerSendEffect on a patched SDL
	static constexpr std::size_t report_size = 78;
	static constexpr std::size_t report_frames = 31;
	static constexpr std::uint8_t report_target_ms = 16;
	static constexpr std::uint64_t stale_ms = 30;
	static constexpr std::size_t channels = 2;
	static constexpr std::size_t bytes_per_frame = channels * 2;
	static constexpr std::size_t capacity = 96;
	static constexpr int gate_peak = 2;
	static constexpr float largest_gain = 4.0F;

	using Report = std::array<std::uint8_t, report_size>;

	// Adds 16-bit little-endian stereo samples scaled by gain; false when they can't be used
	bool Push(const std::uint8_t *pcm, std::size_t size, float gain, std::uint64_t now_ms);
	// The next report, when a whole one is held; Take removes it
	bool Peek(Report &report) const;
	void Take();
	// Forgets frames that have waited too long to play
	void Expire(std::uint64_t now_ms);
	void Reset();
	std::size_t Frames() const { return frames; }

	// The controller command that probes (0), enables (1) or disables (2) waveform reports on a patched SDL
	static std::array<std::uint8_t, 8> Command(std::uint8_t operation);

private:
	static std::int8_t SampleByte(const std::uint8_t *pcm, float gain);
	static long FrameEnergy(const std::int8_t *samples, std::size_t frame);
	static std::size_t QuietestRun(const std::int8_t *samples, std::size_t count, std::size_t length);

	std::array<std::int8_t, capacity * channels> samples = {};
	std::size_t frames = 0;
	std::uint64_t updated_ms = 0;
};
