// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_HAPTICBLOCKS_H
#define CHIAKI_HAPTICBLOCKS_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

// The console's haptics come in pieces of changing length. This joins and cuts them into blocks of one
// length and holds what is left for the next piece.
template<std::size_t block_frames>
class HapticBlocksOf
{
public:
	// For each side
	static constexpr std::size_t frames = block_frames;
	// What is held is dropped after a pause, so it doesn't start the next effect
	static constexpr std::uint64_t pause_ms = 100;

	using Side = std::array<std::int16_t, frames>;

	// Takes 16-bit stereo samples and calls block(left, right) for every block they complete
	template<typename Block>
	void Push(const std::uint8_t *pcm, std::size_t size, std::uint64_t now_ms, Block block)
	{
		if(now_ms - updated_ms > pause_ms)
			held = 0;
		updated_ms = now_ms;
		for(std::size_t offset = 0; offset + 2 * sizeof(std::int16_t) <= size; offset += 2 * sizeof(std::int16_t))
		{
			std::memcpy(&left[held], pcm + offset, sizeof(std::int16_t));
			std::memcpy(&right[held], pcm + offset + sizeof(std::int16_t), sizeof(std::int16_t));
			if(++held < frames)
				continue;
			held = 0;
			block(left, right);
		}
	}

private:
	Side left = {};
	Side right = {};
	std::size_t held = 0;
	std::uint64_t updated_ms = 0;
};

// The Steam Deck plays blocks of 10 ms at 3 kHz
using HapticBlocks = HapticBlocksOf<30>;

#endif
