// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_KEYBOARDSTICKS_H
#define CHIAKI_KEYBOARDSTICKS_H

#include <array>
#include <cstddef>
#include <cstdint>

// One stick axis held by two keys. The key pressed last wins, and letting go of it
// falls back to the other one if that is still down.
class KeyboardAxis
{
	public:
		static constexpr int16_t full = 0x7fff;

		int16_t Press(bool positive, bool down)
		{
			held[positive] = down;
			if(down)
				last_positive = positive;
			return Value();
		}

		int16_t Value() const
		{
			if(held[0] && held[1])
				return last_positive ? full : -full;
			return held[1] ? full : held[0] ? -full : 0;
		}

	private:
		std::array<bool, 2> held{};
		bool last_positive = false;
};

// Both sticks, as the keyboard moves them
struct KeyboardSticks
{
	KeyboardAxis left_x, left_y, right_x, right_y;
};

#endif // CHIAKI_KEYBOARDSTICKS_H
