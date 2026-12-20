// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_TEST_VIRTUALPAD_H
#define CHIAKI_TEST_VIRTUALPAD_H

#include <SDL3/SDL.h>

#include <QtGlobal>

// A controller that SDL makes up, with what it was told to do
class VirtualPad
{
	public:
		// Called before SDL starts, so a test never sees or moves what is plugged in
		static void KeepRealOnesOut()
		{
			for(const char *hint : {"SDL_JOYSTICK_HIDAPI", "SDL_JOYSTICK_MFI", "SDL_JOYSTICK_IOKIT", "SDL_JOYSTICK_RAWINPUT", "SDL_XINPUT_ENABLED", "SDL_JOYSTICK_WGI"})
				qputenv(hint, "0");
		}

		// SDL keeps one mapping for all of a kind that are called the same
		VirtualPad(Uint16 vendor, Uint16 product, const char *name = "Test pad")
		{
			SDL_VirtualJoystickDesc description;
			SDL_INIT_INTERFACE(&description);
			description.type = SDL_JOYSTICK_TYPE_GAMEPAD;
			description.naxes = 6;
			description.nbuttons = 16;
			description.nhats = 1;
			description.vendor_id = vendor;
			description.product_id = product;
			description.name = name;
			description.userdata = this;
			description.Rumble = [](void *pad, Uint16 low, Uint16) {
				static_cast<VirtualPad *>(pad)->rumble = low;
				return true;
			};
			description.SendEffect = [](void *pad, const void *data, int size) {
				auto *self = static_cast<VirtualPad *>(pad);
				self->effects++;
				// As SDL lays out what it sends to a DualSense
				const auto *bytes = static_cast<const Uint8 *>(data);
				if(size > 31 && (bytes[0] & 0x0c))
					self->trigger = bytes[21];
				if(size > 31 && (bytes[1] & 0x01))
					self->mic_light = bytes[8];
				// What sets its microphone
				if(size > 9 && (bytes[1] & 0x03) == 0x03)
				{
					self->microphone_lamp = bytes[8];
					self->microphone_silent = bytes[9] & 0x08;
				}
				return true;
			};
			description.SetPlayerIndex = [](void *pad, int index) { static_cast<VirtualPad *>(pad)->player = index; };
			description.SetLED = [](void *pad, Uint8 red, Uint8 green, Uint8 blue) {
				static_cast<VirtualPad *>(pad)->led = red << 16 | green << 8 | blue;
				return true;
			};
			id = SDL_AttachVirtualJoystick(&description);
			if(id)
				joystick = SDL_OpenJoystick(id);
		}

		~VirtualPad()
		{
			if(!joystick)
				return;
			SDL_CloseJoystick(joystick);
			SDL_DetachVirtualJoystick(id);
		}

		bool IsValid() const { return joystick; }
		int Id() const { return id; }
		void SetButton(int button, bool down) { SDL_SetJoystickVirtualButton(joystick, button, down); }
		void SetAxis(int axis, Sint16 value) { SDL_SetJoystickVirtualAxis(joystick, axis, value); }
		void SetHat(Uint8 value) { SDL_SetJoystickVirtualHat(joystick, 0, value); }

		int effects = 0;
		// The mode of the left trigger's effect, and the light of the mute button
		int trigger = -1;
		int mic_light = -1;
		int rumble = 0;
		int player = -1;
		int led = -1;
		int microphone_lamp = -1;
		int microphone_silent = -1;

	private:
		SDL_JoystickID id = 0;
		SDL_Joystick *joystick = nullptr;
};

#endif // CHIAKI_TEST_VIRTUALPAD_H
