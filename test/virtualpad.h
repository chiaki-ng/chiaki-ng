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

		VirtualPad(Uint16 vendor, Uint16 product)
		{
			SDL_VirtualJoystickDesc description;
			SDL_INIT_INTERFACE(&description);
			description.type = SDL_JOYSTICK_TYPE_GAMEPAD;
			description.naxes = 6;
			description.nbuttons = 16;
			description.nhats = 1;
			description.vendor_id = vendor;
			description.product_id = product;
			description.name = "Test pad";
			description.userdata = this;
			description.Rumble = [](void *pad, Uint16 low, Uint16) {
				static_cast<VirtualPad *>(pad)->rumble = low;
				return true;
			};
			description.SendEffect = [](void *pad, const void *, int) {
				static_cast<VirtualPad *>(pad)->effects++;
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
		int rumble = 0;

	private:
		SDL_JoystickID id = 0;
		SDL_Joystick *joystick = nullptr;
};

#endif // CHIAKI_TEST_VIRTUALPAD_H
