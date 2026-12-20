// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_HIDKEYBOARD_H
#define CHIAKI_HIDKEYBOARD_H

#include <libchiaking/play_types.hpp>

#include <cstdint>
#include <vector>

// What a keyboard holds down, as the console reads a USB keyboard
class HidKeyboard
{
	public:
		static constexpr uint16_t caps_lock = 0x39;

		// USB usages for what each system calls the physical key, or 0 for a key without one
		static uint16_t UsageFromEvdev(uint32_t code);
		static uint16_t UsageFromWindowsScanCode(uint32_t code);
		static uint16_t UsageFromMacKeyCode(uint32_t code);

		// True when there is something new to send
		bool Press(uint16_t usage, bool down);
		bool SetCapsLock(bool on);
		bool ReleaseAll();
		libchiaking::play::KeyboardState State() const;

	private:
		std::vector<uint16_t> held;
		uint8_t modifiers = 0;
		uint8_t leds = 0;
};

#endif // CHIAKI_HIDKEYBOARD_H
