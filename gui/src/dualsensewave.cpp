// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
#include "dualsensewave.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

bool DualSenseWave::Push(const std::uint8_t *pcm, std::size_t size, float gain, std::uint64_t now_ms)
{
	if(!pcm || size == 0 || size % bytes_per_frame != 0 || size > capacity * bytes_per_frame
			|| !std::isfinite(gain) || gain < 0 || gain > largest_gain)
		return false;
	Expire(now_ms);
	const std::size_t held = frames;
	const std::size_t incoming = size / bytes_per_frame;
	std::array<std::int8_t, capacity * 2 * channels> joined = {};
	std::copy_n(samples.begin(), held * channels, joined.begin());
	int peak = 0;
	for(std::size_t index = 0; index < incoming * channels; index++)
	{
		const std::int8_t value = SampleByte(pcm + index * 2, gain);
		joined[held * channels + index] = value;
		peak = std::max(peak, std::abs(static_cast<int>(value)));
	}
	// Nothing to play and nothing held: leave the controller idle
	if(held == 0 && peak <= gate_peak)
		return true;
	std::size_t total = held + incoming;
	if(total > capacity)
	{
		const std::size_t excess = total - capacity;
		const std::size_t start = QuietestRun(joined.data(), total, excess);
		std::copy(joined.begin() + static_cast<std::ptrdiff_t>((start + excess) * channels),
				joined.begin() + static_cast<std::ptrdiff_t>(total * channels),
				joined.begin() + static_cast<std::ptrdiff_t>(start * channels));
		total = capacity;
	}
	std::copy_n(joined.begin(), total * channels, samples.begin());
	frames = total;
	updated_ms = now_ms;
	return true;
}

bool DualSenseWave::Peek(Report &report) const
{
	if(frames < report_frames)
		return false;
	report.fill(0);
	report[0] = 0x31;
	report[2] = 0x91;
	report[3] = 6;
	report[4] = 0x7e;
	std::fill_n(report.begin() + 5, 4, report_target_ms);
	report[10] = 0x92;
	report[11] = static_cast<std::uint8_t>(report_frames * 2);
	std::transform(samples.begin(), samples.begin() + report_frames * channels, report.begin() + 12,
			[](std::int8_t value) { return static_cast<std::uint8_t>(value); });
	return true;
}

void DualSenseWave::Take()
{
	if(frames < report_frames)
		return;
	const std::size_t remaining = frames - report_frames;
	std::copy_n(samples.begin() + report_frames * channels, remaining * channels, samples.begin());
	frames = remaining;
}

void DualSenseWave::Expire(std::uint64_t now_ms)
{
	if(frames != 0 && now_ms - updated_ms > stale_ms)
		frames = 0;
}

void DualSenseWave::Reset()
{
	frames = 0;
	updated_ms = 0;
}

std::array<std::uint8_t, 8> DualSenseWave::Command(std::uint8_t operation)
{
	return {'C', 'N', 'H', '1', operation, 0, 0, 0};
}

std::int8_t DualSenseWave::SampleByte(const std::uint8_t *pcm, float gain)
{
	const auto sample = static_cast<std::int16_t>(pcm[0] | (pcm[1] << 8));
	const int value = static_cast<int>(static_cast<float>(sample) * gain / 256.0F);
	return static_cast<std::int8_t>(std::clamp(value, -128, 127));
}

long DualSenseWave::FrameEnergy(const std::int8_t *samples, std::size_t frame)
{
	return std::abs(samples[frame * channels]) + std::abs(samples[frame * channels + 1]);
}

std::size_t DualSenseWave::QuietestRun(const std::int8_t *samples, std::size_t count, std::size_t length)
{
	long energy = 0;
	for(std::size_t index = 0; index < length; index++)
		energy += FrameEnergy(samples, index);
	long quietest = energy;
	std::size_t start = 0;
	for(std::size_t first = 1; first + length <= count; first++)
	{
		energy += FrameEnergy(samples, first + length - 1) - FrameEnergy(samples, first - 1);
		if(energy < quietest)
		{
			quietest = energy;
			start = first;
		}
	}
	return start;
}
