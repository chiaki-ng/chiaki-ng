// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <controllermanager.h>
#include "controllermapper.h"
#include "dualsensewave.h"

#include <QCoreApplication>
#include <QByteArray>
#include <QTimer>

#include <cstdlib>

#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#endif

/* PS5 trigger effect documentation:
   https://controllers.fandom.com/wiki/Sony_DualSense#FFB_Trigger_Modes

   Taken from SDL2, licensed under the zlib license,
   Copyright (C) 1997-2022 Sam Lantinga <slouken@libsdl.org>
   https://github.com/libsdl-org/SDL/blob/release-2.24.1/test/testgamecontroller.c#L263-L289
*/
typedef struct
{
    Uint8 ucEnableBits1;                /* 0 */
    Uint8 ucEnableBits2;                /* 1 */
    Uint8 ucRumbleRight;                /* 2 */
    Uint8 ucRumbleLeft;                 /* 3 */
    Uint8 ucHeadphoneVolume;            /* 4 */
    Uint8 ucSpeakerVolume;              /* 5 */
    Uint8 ucMicrophoneVolume;           /* 6 */
    Uint8 ucAudioEnableBits;            /* 7 */
    Uint8 ucMicLightMode;               /* 8 */
    Uint8 ucAudioMuteBits;              /* 9 */
    Uint8 rgucRightTriggerEffect[11];   /* 10 */
    Uint8 rgucLeftTriggerEffect[11];    /* 21 */
    Uint8 rgucUnknown1[6];              /* 32 */
    Uint8 ucEnableBits3;                /* 38 */
    Uint8 rgucUnknown2[2];              /* 39 */
    Uint8 ucLedAnim;                    /* 41 */
    Uint8 ucLedBrightness;              /* 42 */
    Uint8 ucPadLights;                  /* 43 */
    Uint8 ucLedRed;                     /* 44 */
    Uint8 ucLedGreen;                   /* 45 */
    Uint8 ucLedBlue;                    /* 46 */
} DS5EffectsState_t;

static QSet<QString> chiaki_motion_controller_guids({
	// Sony on Linux
	"03000000341a00003608000011010000",
	"030000004c0500006802000010010000",
	"030000004c0500006802000010810000",
	"030000004c0500006802000011010000",
	"030000004c0500006802000011810000",
	"030000006f0e00001402000011010000",
	"030000008f0e00000300000010010000",
	"050000004c0500006802000000010000",
	"050000004c0500006802000000800000",
	"050000004c0500006802000000810000",
	"05000000504c415953544154494f4e00",
	"060000004c0500006802000000010000",
	"030000004c050000a00b000011010000",
	"030000004c050000a00b000011810000",
	"030000004c050000c405000011010000",
	"030000004c050000c405000011810000",
	"030000004c050000cc09000000010000",
	"030000004c050000cc09000011010000",
	"030000004c050000cc09000011810000",
	"03000000c01100000140000011010000",
	"050000004c050000c405000000010000",
	"050000004c050000c405000000810000",
	"050000004c050000c405000001800000",
	"050000004c050000cc09000000010000",
	"050000004c050000cc09000000810000",
	"050000004c050000cc09000001800000",
	// Sony on iOS
	"050000004c050000cc090000df070000",
	// Sony on Android
	"050000004c05000068020000dfff3f00",
	"030000004c050000cc09000000006800",
	"050000004c050000c4050000fffe3f00",
	"050000004c050000cc090000fffe3f00",
	"050000004c050000cc090000ffff3f00",
	"35643031303033326130316330353564",
	// Sony on Mac OSx
	"030000004c050000cc09000000000000",
	"030000004c0500006802000000000000",
	"030000004c0500006802000000010000",
	"030000004c050000a00b000000010000",
	"030000004c050000c405000000000000",
	"030000004c050000c405000000010000",
	"030000004c050000cc09000000010000",
	"03000000c01100000140000000010000",
	// Sony on Windows
	"030000004c050000a00b000000000000",
	"030000004c050000c405000000000000",
	"030000004c050000cc09000000000000",
	"03000000250900000500000000000000",
	"030000004c0500006802000000000000",
	"03000000632500007505000000000000",
	"03000000888800000803000000000000",
	"030000008f0e00001431000000000000",
});

static QSet<QPair<uint16_t, uint16_t>> chiaki_dualsense_controller_ids({
	// in format (vendor id, product id)
	QPair<uint16_t, uint16_t>(0x054c, 0x0ce6), // DualSense controller
});

static QSet<QPair<uint16_t, uint16_t>> chiaki_dualsense_edge_controller_ids({
	// in format (vendor id, product id)
	QPair<uint16_t, uint16_t>(0x054c, 0x0df2), // DualSense Edge controller
});

static QSet<QPair<uint16_t, uint16_t>> chiaki_handheld_controller_ids({
	// in format (vendor id, product id)
	QPair<uint16_t, uint16_t>(0x28de, 0x1205), // Steam Deck
	QPair<uint16_t, uint16_t>(0x0b05, 0x1abe), // Rog Ally
	QPair<uint16_t, uint16_t>(0x17ef, 0x6182), // Legion Go
	// Legion Go 2, in each of its controller modes (USB IDs as in Linux's drivers/hid/hid-ids.h)
	QPair<uint16_t, uint16_t>(0x17ef, 0x61eb), // XInput
	QPair<uint16_t, uint16_t>(0x17ef, 0x61ec), // DInput
	QPair<uint16_t, uint16_t>(0x17ef, 0x61ed), // Dual DInput
	QPair<uint16_t, uint16_t>(0x17ef, 0x61ee), // FPS
	QPair<uint16_t, uint16_t>(0x0db0, 0x1901), // MSI Claw
});

static QSet<QPair<uint16_t, uint16_t>> chiaki_steam_virtual_controller_ids({
	// in format (vendor id, product id)
#ifdef Q_OS_MACOS
    QPair<uint16_t, uint16_t>(0x045e, 0x028e), // Microsoft Xbox 360 Controller
#else
	QPair<uint16_t, uint16_t>(0x28de, 0x11ff), // Steam Virtual Controller
#endif
});

static ControllerManager *instance = nullptr;

using libchiaking::controllers::AccelZero;

#define UPDATE_INTERVAL_MS 4
#define MOVE_CHECK_MS 1000

ControllerManager *ControllerManager::GetInstance()
{
	if(!instance)
		instance = new ControllerManager(qApp);
	return instance;
}

ControllerManager::ControllerManager(QObject *parent)
	: QObject(parent), creating_controller_mapping(false),
	joystick_allow_background_events(true), dualsense_intensity(0x00), is_app_active(true)
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	SDL_SetMainReady();
	// Rumble, lights and motion on DualShock 4 and DualSense over Bluetooth
	SDL_SetHint(SDL_HINT_JOYSTICK_ENHANCED_REPORTS, "1");
	SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
	SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_STEAMDECK, "0");
	// Read even without controllers, as SDL's audio devices and its quit event on SIGINT and SIGTERM come here too
	auto timer = new QTimer(this);
	connect(timer, &QTimer::timeout, this, &ControllerManager::HandleEvents);
	timer->start(UPDATE_INTERVAL_MS);
	if(!SDL_Init(SDL_INIT_GAMEPAD))
		return;
	// One of these follows every report of every controller, and nothing here needs them
	SDL_SetEventEnabled(SDL_EVENT_JOYSTICK_UPDATE_COMPLETE, false);
	SDL_SetEventEnabled(SDL_EVENT_GAMEPAD_UPDATE_COMPLETE, false);
	auto move_timer = new QTimer(this);
	connect(move_timer, &QTimer::timeout, this, &ControllerManager::CheckMoved);
	move_timer->start(MOVE_CHECK_MS);
#endif

	UpdateAvailableControllers();
}

ControllerManager::~ControllerManager()
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	open_controllers.clear();
	SDL_Quit();
#endif
}

void ControllerManager::SetAllowJoystickBackgroundEvents(bool enabled)
{
	this->joystick_allow_background_events = enabled;
}

void ControllerManager::CheckMoved()
{
	if(this->moved)
	{
		this->moved = false;
		emit ControllerMoved();
	}
}

void ControllerManager::SetIsAppActive(bool active)
{
	const bool stops_listening = is_app_active && !active && !joystick_allow_background_events;
	this->is_app_active = active;
	if(!stops_listening)
		return;
	// What is let go of from here on goes unseen
	for(auto controller : std::as_const(open_controllers))
	{
		controller->state.set_idle();
		controller->touch_ids.clear();
		emit controller->StateChanged();
	}
}

void ControllerManager::SetButtonsByPos(bool enabled)
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	auto *manager = GetInstance();
	if(manager->buttons_by_position == enabled)
		return;
	manager->buttons_by_position = enabled;
	// A face button held right now is let go of under its other name
	for(auto controller : std::as_const(manager->open_controllers))
	{
		if(!controller->swapped_labels)
			continue;
		controller->state.state().buttons &= ~(CHIAKI_CONTROLLER_BUTTON_CROSS | CHIAKI_CONTROLLER_BUTTON_MOON
				| CHIAKI_CONTROLLER_BUTTON_BOX | CHIAKI_CONTROLLER_BUTTON_PYRAMID);
		emit controller->StateChanged();
	}
#endif
}

void ControllerManager::UpdateAvailableControllers()
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	QSet<int> current_controllers;
	int count = 0;
	SDL_JoystickID *gamepads = SDL_GetGamepads(&count);
	for(int i = 0; gamepads && i < count; i++)
	{
		// We'll try to identify pads with Motion Control
		SDL_GUID guid = SDL_GetJoystickGUIDForID(gamepads[i]);
		char guid_str[256];
		SDL_GUIDToString(guid, guid_str, sizeof(guid_str));

		if(chiaki_motion_controller_guids.contains(guid_str))
		{
			SDL_Joystick *joy = SDL_OpenJoystick(gamepads[i]);
			if(joy)
			{
				bool no_buttons = SDL_GetNumJoystickButtons(joy) == 0;
				SDL_CloseJoystick(joy);
				if(no_buttons)
					continue;
			}
		}

		current_controllers.insert(static_cast<int>(gamepads[i]));
	}
	SDL_free(gamepads);

	if(current_controllers != available_controllers)
	{
		available_controllers = std::move(current_controllers);
		emit AvailableControllersUpdated();
	}
#endif
}

void ControllerManager::creatingControllerMapping(bool creating_controller_mapping)
{
	this->creating_controller_mapping = creating_controller_mapping;
}

void ControllerManager::HandleEvents()
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	SDL_Event event;
	while(SDL_PollEvent(&event))
	{
		switch(event.type)
		{
			case SDL_EVENT_JOYSTICK_ADDED:
			case SDL_EVENT_JOYSTICK_REMOVED:
				UpdateAvailableControllers();
				break;
			case SDL_EVENT_AUDIO_DEVICE_ADDED:
				// a DualSense's haptics audio device can appear well after the controller
				if(!event.adevice.recording)
				{
					const char *name = SDL_GetAudioDeviceName(event.adevice.which);
					emit AudioOutputDeviceAdded(name ? QString::fromUtf8(name) : QString());
				}
				else
					emit AudioInputDeviceAdded();
				break;
			case SDL_EVENT_AUDIO_DEVICE_REMOVED:
				emit AudioDeviceRemoved(event.adevice.which);
				break;
			case SDL_EVENT_QUIT:
				emit QuitRequested();
				break;
			case SDL_EVENT_JOYSTICK_AXIS_MOTION:
			case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
			case SDL_EVENT_JOYSTICK_BUTTON_UP:
			case SDL_EVENT_JOYSTICK_HAT_MOTION:
			case SDL_EVENT_GAMEPAD_BUTTON_UP:
			case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
			case SDL_EVENT_GAMEPAD_AXIS_MOTION:
#if not defined(CHIAKI_ENABLE_SETSU)
			case SDL_EVENT_GAMEPAD_SENSOR_UPDATE:
			case SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN:
			case SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION:
			case SDL_EVENT_GAMEPAD_TOUCHPAD_UP:
#endif
				if(IsListening())
					ControllerEvent(event);
				break;
		}
	}
#endif
}

#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
void ControllerManager::ControllerEvent(SDL_Event event)
{
	SDL_JoystickID device_id;
	bool start_updating_mapping = false;
	switch(event.type)
	{
		case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
			device_id = event.gbutton.which;
			break;
		case SDL_EVENT_GAMEPAD_BUTTON_UP:
			device_id = event.gbutton.which;
			break;
		case SDL_EVENT_GAMEPAD_AXIS_MOTION:
			device_id = event.gaxis.which;
			break;
		case SDL_EVENT_GAMEPAD_SENSOR_UPDATE:
			device_id = event.gsensor.which;
			break;
		case SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN:
			device_id = event.gtouchpad.which;
			break;
		case SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION:
		case SDL_EVENT_GAMEPAD_TOUCHPAD_UP:
			device_id = event.gtouchpad.which;
			break;
		case SDL_EVENT_JOYSTICK_AXIS_MOTION:
			device_id = event.jaxis.which;
			break;
		case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
			start_updating_mapping = true;
			device_id = event.jbutton.which;
			break;
		case SDL_EVENT_JOYSTICK_BUTTON_UP:
			device_id = event.jbutton.which;
			break;
		case SDL_EVENT_JOYSTICK_HAT_MOTION:
			start_updating_mapping = true;
			device_id = event.jhat.which;
			break;
		default:
			return;
	}
	if(!open_controllers.contains(device_id))
		return;
	if(creating_controller_mapping && start_updating_mapping)
	{
		open_controllers[device_id]->StartUpdatingMapping();
		creating_controller_mapping = false;
	}
	open_controllers[device_id]->UpdateState(event);
}
#endif

QSet<int> ControllerManager::GetAvailableControllers()
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	return available_controllers;
#else
	return {};
#endif
}

Controller *ControllerManager::OpenController(int device_id)
{
	Controller *controller = open_controllers.value(device_id);
	if(!controller)
	{
		controller = new Controller(device_id, this);
		open_controllers[device_id] = controller;
	}
	controller->Ref();
	return controller;
}

void ControllerManager::ControllerClosed(Controller *controller)
{
	open_controllers.remove(controller->GetDeviceID());
}

Controller::Controller(int device_id, ControllerManager *manager)
: QObject(manager), ref(0), last_motion_timestamp(0), is_dualsense(false),
  is_dualsense_edge(false), has_led(false), firmware_version(0), updating_mapping_button(false), is_handheld(false),
  is_steam_virtual(false), is_steam_virtual_unmasked(false)
{
	this->id = device_id;
	this->manager = manager;
	orientation_tracker = {};
	accel_zero = AccelZero::inactive(false);
	real_accel = AccelZero::inactive(true);
	state.set_idle();

#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	controller = SDL_OpenGamepad(static_cast<SDL_JoystickID>(device_id));
	if(!controller)
		return;
	if(SDL_GamepadHasSensor(controller, SDL_SENSOR_ACCEL))
		SDL_SetGamepadSensorEnabled(controller, SDL_SENSOR_ACCEL, true);
	if(SDL_GamepadHasSensor(controller, SDL_SENSOR_GYRO))
		SDL_SetGamepadSensorEnabled(controller, SDL_SENSOR_GYRO, true);
	has_led = SDL_GetBooleanProperty(SDL_GetGamepadProperties(controller), SDL_PROP_GAMEPAD_CAP_RGB_LED_BOOLEAN, false);
	swapped_labels = SDL_GetGamepadButtonLabel(controller, SDL_GAMEPAD_BUTTON_SOUTH) == SDL_GAMEPAD_BUTTON_LABEL_B;
	auto controller_id = QPair<uint16_t, uint16_t>(SDL_GetGamepadVendor(controller), SDL_GetGamepadProduct(controller));
	is_dualsense = chiaki_dualsense_controller_ids.contains(controller_id);
	is_handheld = chiaki_handheld_controller_ids.contains(controller_id);
	is_dualsense_edge = chiaki_dualsense_edge_controller_ids.contains(controller_id);
	firmware_version = SDL_GetGamepadFirmwareVersion(controller);
	SDL_GUID guid = SDL_GetJoystickGUID(SDL_GetGamepadJoystick(controller));
	auto guid_controller_id = QPair<uint16_t, uint16_t>(0, 0);
	uint16_t guid_version = 0;
	SDL_GetJoystickGUIDInfo(guid, &guid_controller_id.first, &guid_controller_id.second, &guid_version, NULL);
#ifdef Q_OS_MACOS
	is_steam_virtual = (guid_version == 0 && chiaki_steam_virtual_controller_ids.contains(guid_controller_id));
	is_steam_virtual_unmasked = (guid_version == 0 && chiaki_steam_virtual_controller_ids.contains(controller_id));
#else
	is_steam_virtual = chiaki_steam_virtual_controller_ids.contains(guid_controller_id);
	is_steam_virtual_unmasked = chiaki_steam_virtual_controller_ids.contains(controller_id);
#endif
#endif
}

Controller::~Controller()
{
	Q_ASSERT(ref == 0);
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	if(controller && SDL_WasInit(SDL_INIT_GAMEPAD)!=0)
	{
		// Clear trigger effects, SDL doesn't do it automatically
		const uint8_t clear_effect[10] = { 0 };
		this->SetTriggerEffects(0x05, clear_effect, 0x05, clear_effect);
		this->SetRumble(0,0);
		SDL_CloseGamepad(controller);
	}
#endif
}

void Controller::StartUpdatingMapping()
{
	emit UpdatingControllerMapping(this);
}

void Controller::IsUpdatingMappingButton(bool is_updating_mapping_button)
{
	this->updating_mapping_button = is_updating_mapping_button;
	mapping_axis_rest.clear();
}

void Controller::TakeMappingInput(const QString &input)
{
	// Who gets it may ask for the next one right away
	updating_mapping_button = false;
	emit NewButtonMapping(input);
}

bool Controller::SwapsFaceButtons()
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	return swapped_labels && !manager->buttons_by_position;
#else
	return false;
#endif
}

bool Controller::IsInputHeld(const QString &input)
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	SDL_Joystick *joystick = controller ? SDL_GetGamepadJoystick(controller) : nullptr;
	if(!joystick)
		return false;
	if(input.startsWith('b'))
		return SDL_GetJoystickButton(joystick, input.mid(1).toInt());
	if(input.startsWith('h'))
		return SDL_GetJoystickHat(joystick, input.mid(1).section('.', 0, 0).toInt()) & input.section('.', 1).toInt();
	// Half of an axis, or one that rests at its end
	const bool half = !input.startsWith('a');
	const int value = SDL_GetJoystickAxis(joystick, input.mid(half ? 2 : 1).toInt());
	return input.startsWith('-') ? value < -16000 : half ? value > 16000 : value > -16000;
#else
	return false;
#endif
}

#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
void Controller::UpdateState(SDL_Event event)
{
	switch(event.type)
	{
		case SDL_EVENT_JOYSTICK_AXIS_MOTION:
			if(updating_mapping_button)
			{
				// Where it was when the controller was connected tells a trigger from a stick
				Sint16 first = 0;
				if(!mapping_axis_rest.contains(event.jaxis.axis) && SDL_GetJoystickAxisInitialState(SDL_GetGamepadJoystick(controller), event.jaxis.axis, &first))
					mapping_axis_rest.insert(event.jaxis.axis, first < -24000 ? -32768 : 0);
				const QString input = ControllerAxisInput(mapping_axis_rest, event.jaxis.axis, event.jaxis.value);
				if(!input.isEmpty())
					TakeMappingInput(input);
			}
			return;
		case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
			if(updating_mapping_button)
				TakeMappingInput(QString("b%1").arg(event.jbutton.button));
			return;
		case SDL_EVENT_JOYSTICK_BUTTON_UP:
			return;
		case SDL_EVENT_JOYSTICK_HAT_MOTION:
			if(updating_mapping_button)
				TakeMappingInput(QString("h%1.%2").arg(event.jhat.hat).arg(event.jhat.value));
			return;
		case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
		case SDL_EVENT_GAMEPAD_BUTTON_UP:
			if(!HandleButtonEvent(event.gbutton))
				return;
			break;
		case SDL_EVENT_GAMEPAD_AXIS_MOTION:
			if(!HandleAxisEvent(event.gaxis))
				return;
			break;
		case SDL_EVENT_GAMEPAD_SENSOR_UPDATE:
			if(!HandleSensorEvent(event.gsensor))
				return;
			break;
		case SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN:
		case SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION:
		case SDL_EVENT_GAMEPAD_TOUCHPAD_UP:
			if(!HandleTouchpadEvent(event.gtouchpad))
				return;
			break;
		default:
			return;

	}
	ReadTriggerStates();
	emit StateChanged();
	if(IsUserInput(event))
		manager->moved = true;
}

// Whether someone is using the controller, which keeps the display awake. The motion sensors report all the
// time, even with the controller lying still, and a stick at rest wanders a little, so neither counts.
bool Controller::IsUserInput(const SDL_Event &event)
{
	switch(event.type)
	{
		case SDL_EVENT_GAMEPAD_AXIS_MOTION:
		{
			const bool trigger = event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || event.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
			return std::abs(static_cast<int>(event.gaxis.value)) > (trigger ? 4096 : 8192);
		}
		case SDL_EVENT_GAMEPAD_SENSOR_UPDATE:
			return false;
		default:
			return true;
	}
}

inline bool Controller::HandleButtonEvent(SDL_GamepadButtonEvent event) {
	ChiakiControllerButton ps_btn;
	uint8_t button = event.button;
	// SDL names the face buttons by position; by label a Nintendo controller has them the other way around
	if(SwapsFaceButtons())
	{
		switch(button)
		{
			case SDL_GAMEPAD_BUTTON_SOUTH: button = SDL_GAMEPAD_BUTTON_EAST; break;
			case SDL_GAMEPAD_BUTTON_EAST: button = SDL_GAMEPAD_BUTTON_SOUTH; break;
			case SDL_GAMEPAD_BUTTON_WEST: button = SDL_GAMEPAD_BUTTON_NORTH; break;
			case SDL_GAMEPAD_BUTTON_NORTH: button = SDL_GAMEPAD_BUTTON_WEST; break;
			default: break;
		}
	}
	const bool moves_touchpad = (button == SDL_GAMEPAD_BUTTON_BACK || button == SDL_GAMEPAD_BUTTON_MISC1) && MovesTouchpad();
	if(moves_touchpad)
		ps_btn = button == SDL_GAMEPAD_BUTTON_BACK ? CHIAKI_CONTROLLER_BUTTON_TOUCHPAD : CHIAKI_CONTROLLER_BUTTON_SHARE;
	else switch(button)
	{
		case SDL_GAMEPAD_BUTTON_SOUTH:
			ps_btn = CHIAKI_CONTROLLER_BUTTON_CROSS;
			break;
		case SDL_GAMEPAD_BUTTON_EAST:
			ps_btn = CHIAKI_CONTROLLER_BUTTON_MOON;
			break;
		case SDL_GAMEPAD_BUTTON_WEST:
			ps_btn = CHIAKI_CONTROLLER_BUTTON_BOX;
			break;
		case SDL_GAMEPAD_BUTTON_NORTH:
			ps_btn = CHIAKI_CONTROLLER_BUTTON_PYRAMID;
			break;
		case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
			ps_btn = CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT;
			break;
		case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
			ps_btn = CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT;
			break;
		case SDL_GAMEPAD_BUTTON_DPAD_UP:
			ps_btn = CHIAKI_CONTROLLER_BUTTON_DPAD_UP;
			break;
		case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
			ps_btn = CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN;
			break;
		case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
			ps_btn = CHIAKI_CONTROLLER_BUTTON_L1;
			break;
		case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
			ps_btn = CHIAKI_CONTROLLER_BUTTON_R1;
			break;
		case SDL_GAMEPAD_BUTTON_LEFT_STICK:
			ps_btn = CHIAKI_CONTROLLER_BUTTON_L3;
			break;
		case SDL_GAMEPAD_BUTTON_RIGHT_STICK:
			ps_btn = CHIAKI_CONTROLLER_BUTTON_R3;
			break;
		case SDL_GAMEPAD_BUTTON_START:
			ps_btn = CHIAKI_CONTROLLER_BUTTON_OPTIONS;
			break;
		case SDL_GAMEPAD_BUTTON_BACK:
			ps_btn = CHIAKI_CONTROLLER_BUTTON_SHARE;
			break;
		case SDL_GAMEPAD_BUTTON_GUIDE:
			ps_btn = CHIAKI_CONTROLLER_BUTTON_PS;
			break;
		case SDL_GAMEPAD_BUTTON_MISC1:
			if(event.type == SDL_EVENT_GAMEPAD_BUTTON_UP)
				emit MicButtonPush();
			return false;
		case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1:
			return false;
		case SDL_GAMEPAD_BUTTON_LEFT_PADDLE1:
			return false;
		case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2:
			return false;
		case SDL_GAMEPAD_BUTTON_LEFT_PADDLE2:
			return false;
		case SDL_GAMEPAD_BUTTON_TOUCHPAD:
			ps_btn = CHIAKI_CONTROLLER_BUTTON_TOUCHPAD;
			break;
		default:
			return false;
		}
	if(event.down)
		state.state().buttons |= ps_btn;
	else
		state.state().buttons &= ~ps_btn;
	return true;
}

inline bool Controller::HandleAxisEvent(SDL_GamepadAxisEvent event) {
	switch(event.axis)
	{
		case SDL_GAMEPAD_AXIS_LEFT_TRIGGER:
			state.state().l2 = (uint8_t)(event.value >> 7);
			break;
		case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER:
			state.state().r2 = (uint8_t)(event.value >> 7);
			break;
		case SDL_GAMEPAD_AXIS_LEFTX:
			state.state().left_x = event.value;
			break;
		case SDL_GAMEPAD_AXIS_LEFTY:
			state.state().left_y = event.value;
			break;
		case SDL_GAMEPAD_AXIS_RIGHTX:
			state.state().right_x = event.value;
			break;
		case SDL_GAMEPAD_AXIS_RIGHTY:
			state.state().right_y = event.value;
			break;
		default:
			return false;
	}
	return true;
}

inline bool Controller::HandleSensorEvent(SDL_GamepadSensorEvent event)
{
	float accel_x, accel_y, accel_z, gyro_x, gyro_y, gyro_z;
	switch(event.sensor)
	{
		case SDL_SENSOR_ACCEL:
			accel_x = event.data[0] / SDL_STANDARD_GRAVITY;
			accel_y = event.data[1] / SDL_STANDARD_GRAVITY;
			accel_z = event.data[2] / SDL_STANDARD_GRAVITY;
			real_accel = AccelZero::active({accel_x, accel_y, accel_z}, true);
			orientation_tracker.update({state.state().gyro_x, state.state().gyro_y, state.state().gyro_z}, {accel_x, accel_y, accel_z}, accel_zero, static_cast<uint32_t>(SDL_NS_TO_US(event.timestamp)));
			break;
		case SDL_SENSOR_GYRO:
			gyro_x = event.data[0];
			gyro_y = event.data[1];
			gyro_z = event.data[2];
			orientation_tracker.update({gyro_x, gyro_y, gyro_z}, {state.state().accel_x, state.state().accel_y, state.state().accel_z}, static_cast<uint32_t>(SDL_NS_TO_US(event.timestamp)));
			break;
		default:
			return false;
	}
	last_motion_timestamp = static_cast<uint32_t>(SDL_NS_TO_US(event.timestamp));
	orientation_tracker.apply(state.state());
	return true;
}

inline bool Controller::HandleTouchpadEvent(SDL_GamepadTouchpadEvent event)
{
	auto key = qMakePair(event.touchpad, event.finger);
	bool exists = touch_ids.contains(key);
	uint8_t chiaki_id;
	switch(event.type)
	{
		case SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN:
			if(touch_ids.size() >= CHIAKI_CONTROLLER_TOUCHES_MAX)
				return false;
			chiaki_id = chiaki_touch_id(state.start_touch(event.x * PS_TOUCHPAD_MAXX, event.y * PS_TOUCHPAD_MAXY));
			touch_ids.insert(key, chiaki_id);
			break;
		case SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION:
			if(!exists)
				return false;
			state.move_touch(touch_ids[key], event.x * PS_TOUCHPAD_MAXX, event.y * PS_TOUCHPAD_MAXY);
			break;
		case SDL_EVENT_GAMEPAD_TOUCHPAD_UP:
			if(!exists)
				return false;
			state.stop_touch(touch_ids[key]);
			touch_ids.remove(key);
			break;
		default:
			return false;
	}
	return true;
}
#endif

void Controller::Ref()
{
	ref++;
}

void Controller::Unref()
{
	if(--ref == 0)
	{
		manager->ControllerClosed(this);
		deleteLater();
	}
}

bool Controller::IsConnected()
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	return controller && SDL_GamepadConnected(controller);
#else
	return false;
#endif
}

int Controller::GetDeviceID()
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	return id;
#else
	return -1;
#endif
}

QString Controller::GetType()
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	if(!controller)
		return QString();
	SDL_Joystick *js = SDL_GetGamepadJoystick(controller);
	return QString("%1").arg(SDL_GetJoystickName(js));
#else
	return QString();
#endif
}

bool Controller::IsPS()
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	if(!controller)
		return false;
	SDL_GamepadType type = SDL_GetGamepadType(controller);
	if(type == SDL_GAMEPAD_TYPE_PS3 || type == SDL_GAMEPAD_TYPE_PS4 || type == SDL_GAMEPAD_TYPE_PS5)
		return true;
	else
		return false;
#else
	return false;
#endif
}

QString Controller::GetGUIDString()
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	if(!controller)
		return QString();
	SDL_Joystick *js = SDL_GetGamepadJoystick(controller);
	char guid_str[256];
	SDL_GUID guid = SDL_GetJoystickGUID(js);
	SDL_GUIDToString(guid, guid_str, sizeof(guid_str));
	return QString("%1").arg(guid_str);
#else
	return QString();
#endif
}

QString Controller::GetName()
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	if(!controller)
		return QString();
	SDL_Joystick *js = SDL_GetGamepadJoystick(controller);
	SDL_GUID guid = SDL_GetJoystickGUID(js);
	char guid_str[256];
	SDL_GUIDToString(guid, guid_str, sizeof(guid_str));
	return QString("%1 (%2)").arg(SDL_GetJoystickName(js), guid_str);
#else
	return QString();
#endif
}

QString Controller::GetVIDPIDString()
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	if(!controller)
		return QString();
	QString vid_pid = QString("0x%1:0x%2").arg(SDL_GetGamepadVendor(controller), 4, 16, QChar('0')).arg(SDL_GetGamepadProduct(controller), 4, 16, QChar('0'));
	return vid_pid;
#else
	return QString();
#endif
}

ChiakiControllerState Controller::GetState()
{
	return state;
}

bool Controller::HasMotionSensors()
{
#if defined(CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER)
	return controller && SDL_GamepadHasSensor(controller, SDL_SENSOR_GYRO);
#else
	return false;
#endif
}

bool Controller::HasTouchpad()
{
#if defined(CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER)
	return controller && SDL_GetNumGamepadTouchpads(controller) > 0;
#else
	return false;
#endif
}

bool Controller::MovesTouchpad()
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	return controller && !HasTouchpad() && !SDL_GamepadHasButton(controller, SDL_GAMEPAD_BUTTON_TOUCHPAD);
#else
	return false;
#endif
}

bool Controller::IsWireless()
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	if(!controller)
		return false;
	SDL_Joystick *joystick = SDL_GetGamepadJoystick(controller);
	if(!joystick)
		return false;
	// Running on battery means there is no cable; charging and unknown don't rule one out
	return SDL_GetJoystickConnectionState(joystick) == SDL_JOYSTICK_CONNECTION_WIRELESS
		&& SDL_GetJoystickPowerInfo(joystick, nullptr) == SDL_POWERSTATE_ON_BATTERY;
#else
	return false;
#endif
}

void Controller::SetDualSenseRumble(uint8_t left, uint8_t right)
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	if(!controller)
		return;
	if(!is_dualsense && !is_dualsense_edge)
		return;
	DS5EffectsState_t state;
	SDL_zero(state);
	if(!left && !right)
	{
		// Without the rumble bits the motors go back to playing the controller's haptics
		state.rgucUnknown1[4] = LimitTriggers(manager->GetDualSenseIntensity(), trigger_strength);
		state.ucEnableBits2 |= 0x40;
		SDL_SendGamepadEffect(controller, &state, sizeof(state));
		return;
	}
	// Match SDL's DualSense driver: the Edge and firmware 0 (often all that is read over
	// Bluetooth) take the current rumble bits, which newer firmware needs to rumble at all
	if(!is_dualsense_edge && firmware_version != 0 && firmware_version < 0x0224)
	{
		state.ucEnableBits1 |= 0x01;
		state.ucRumbleLeft = left >> 1;
		state.ucRumbleRight = right >> 1;
	}
	else
	{
		state.ucEnableBits3 |= 0x04;
		state.ucRumbleLeft = left;
		state.ucRumbleRight = right;
	}
	state.rgucUnknown1[4] = LimitTriggers(manager->GetDualSenseIntensity(), trigger_strength);
	state.ucEnableBits2 |= 0x40;
	state.ucEnableBits1 |= 0x02;
	SDL_SendGamepadEffect(controller, &state, sizeof(state));
#endif
}

#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
void Controller::ReadTriggerStates()
{
	if(!is_dualsense && !is_dualsense_edge)
		return;
	// Without the patch there is no such property, and the console works the states out by itself
	const Sint64 states = SDL_GetNumberProperty(SDL_GetGamepadProperties(controller), "SDL.joystick.chiaki.trigger_state", 0);
	if(states & 0x10000)
		state.state().trigger_states = {static_cast<uint8_t>(states), static_cast<uint8_t>(states >> 8)};
}
#endif

void Controller::SetRumble(uint8_t left, uint8_t right)
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	if(!controller)
		return;
	if(is_dualsense || is_dualsense_edge)
		SetDualSenseRumble(left, right);
	else
		SDL_RumbleGamepad(controller, (uint16_t)left << 8, (uint16_t)right << 8, 5000);
#endif
}

void Controller::ChangeLEDColor(const uint8_t *led_color)
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	if(!controller || !has_led)
		return;
	SDL_SetGamepadLED(controller, led_color[0], led_color[1], led_color[2]);
#endif
}

void Controller::ChangePlayerIndex(const uint8_t player_index)
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	if(!controller)
		return;
	SDL_SetGamepadPlayerIndex(controller, player_index);
#endif
}

void Controller::SetTriggerEffects(uint8_t type_left, const uint8_t *data_left, uint8_t type_right, const uint8_t *data_right)
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	if((!is_dualsense && !is_dualsense_edge) || !controller)
		return;
	DS5EffectsState_t state;
	SDL_zero(state);
	state.rgucUnknown1[4] = LimitTriggers(manager->GetDualSenseIntensity(), trigger_strength);
	state.ucEnableBits2 |= 0x40;
	state.ucEnableBits1 |= (0x04 /* left trigger */ | 0x08 /* right trigger */);
	state.rgucLeftTriggerEffect[0] = type_left;
	SDL_memcpy(state.rgucLeftTriggerEffect + 1, data_left, 10);
	state.rgucRightTriggerEffect[0] = type_right;
	SDL_memcpy(state.rgucRightTriggerEffect + 1, data_right, 10);
	SDL_SendGamepadEffect(controller, &state, sizeof(state));
#endif
}

void Controller::SetDualsenseMic(bool lamp, bool silent)
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	if((!is_dualsense && !is_dualsense_edge) || !controller)
		return;
	DS5EffectsState_t state;
	SDL_zero(state);
	state.ucEnableBits2 |= 0x01 /* mic light */ | 0x02 /* mic */;
	state.ucMicLightMode = lamp ? 0x01 : 0x00;
	state.ucAudioMuteBits = silent ? 0x08 : 0x00;
	SDL_SendGamepadEffect(controller, &state, sizeof(state));
#endif
}

bool Controller::SetWaveformMode(bool enabled)
{
#if defined(CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER) && defined(CHIAKI_DUALSENSE_BT_HAPTICS)
	// The patch itself refuses anything but a DualSense over Bluetooth, so no battery or wireless check: a
	// Bluetooth pad often has no battery reading yet when it connects. An unpatched SDL can't be told apart
	// here, as it would send these bytes on as an effects report, which is why this is only built against the
	// patched SDL (CHIAKI_DUALSENSE_BT_HAPTICS)
	if((!is_dualsense && !is_dualsense_edge) || !controller)
		return false;
	// The patch answers the probe without writing to the controller, and refuses it over USB
	if(enabled)
	{
		const auto probe = DualSenseWave::Command(0);
		if(!SDL_SendGamepadEffect(controller, probe.data(), static_cast<int>(probe.size())))
			return false;
	}
	const auto command = DualSenseWave::Command(enabled ? 1 : 2);
	return SDL_SendGamepadEffect(controller, command.data(), static_cast<int>(command.size()));
#else
	(void)enabled;
	return false;
#endif
}

bool Controller::SendWaveform(const uint8_t *report, size_t size)
{
#if defined(CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER) && defined(CHIAKI_DUALSENSE_BT_HAPTICS)
	// Refused while the controller has no room for another report; the caller tries again
	return controller && SDL_SendGamepadEffect(controller, report, static_cast<int>(size));
#else
	(void)report;
	(void)size;
	return false;
#endif
}

void Controller::SetHapticRumble(uint16_t left, uint16_t right, uint32_t duration_ms)
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	if(!controller)
		return;
	if(is_dualsense || is_dualsense_edge)
		SetDualSenseRumble(left >> 8, right >> 8);
	else
		SDL_RumbleGamepad(controller, left, right, duration_ms);
#endif
}

uint32_t Controller::GetButtons()
{
	uint32_t buttons = 0;
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	static const std::pair<SDL_GamepadButton, uint32_t> all[] = {
		{SDL_GAMEPAD_BUTTON_SOUTH, CHIAKI_CONTROLLER_BUTTON_CROSS}, {SDL_GAMEPAD_BUTTON_EAST, CHIAKI_CONTROLLER_BUTTON_MOON},
		{SDL_GAMEPAD_BUTTON_WEST, CHIAKI_CONTROLLER_BUTTON_BOX}, {SDL_GAMEPAD_BUTTON_NORTH, CHIAKI_CONTROLLER_BUTTON_PYRAMID},
		{SDL_GAMEPAD_BUTTON_DPAD_LEFT, CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT},
		{SDL_GAMEPAD_BUTTON_DPAD_UP, CHIAKI_CONTROLLER_BUTTON_DPAD_UP}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN, CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN},
		{SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, CHIAKI_CONTROLLER_BUTTON_L1}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, CHIAKI_CONTROLLER_BUTTON_R1},
		{SDL_GAMEPAD_BUTTON_LEFT_STICK, CHIAKI_CONTROLLER_BUTTON_L3}, {SDL_GAMEPAD_BUTTON_RIGHT_STICK, CHIAKI_CONTROLLER_BUTTON_R3},
		{SDL_GAMEPAD_BUTTON_START, CHIAKI_CONTROLLER_BUTTON_OPTIONS}, {SDL_GAMEPAD_BUTTON_BACK, CHIAKI_CONTROLLER_BUTTON_SHARE},
		{SDL_GAMEPAD_BUTTON_GUIDE, CHIAKI_CONTROLLER_BUTTON_PS}, {SDL_GAMEPAD_BUTTON_TOUCHPAD, CHIAKI_CONTROLLER_BUTTON_TOUCHPAD},
	};
	for(const auto &[button, flag] : all)
		if(controller && SDL_GamepadHasButton(controller, button))
			buttons |= flag;
	if(MovesTouchpad())
	{
		buttons &= ~CHIAKI_CONTROLLER_BUTTON_SHARE;
		if(SDL_GamepadHasButton(controller, SDL_GAMEPAD_BUTTON_BACK))
			buttons |= CHIAKI_CONTROLLER_BUTTON_TOUCHPAD;
		if(SDL_GamepadHasButton(controller, SDL_GAMEPAD_BUTTON_MISC1))
			buttons |= CHIAKI_CONTROLLER_BUTTON_SHARE;
	}
#endif
	return buttons;
}

bool Controller::HasHDRumble()
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	return controller && SDL_GetGamepadType(controller) == SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO
		&& SDL_GetBooleanProperty(SDL_GetGamepadProperties(controller), SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, false);
#else
	return false;
#endif
}

bool Controller::SetHDRumble(const RumbleSides &sides)
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	const auto packet = SwitchRumble::PackSides(sides);
	return controller && SDL_SendGamepadEffect(controller, packet.data(), static_cast<int>(packet.size()));
#else
	(void)sides;
	return false;
#endif
}

bool Controller::IsWired()
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	return controller && SDL_GetGamepadConnectionState(controller) == SDL_JOYSTICK_CONNECTION_WIRED;
#else
	return false;
#endif
}

bool Controller::IsDualSense()
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	if(!controller)
		return false;
	return is_dualsense;
#endif
	return false;
}

bool Controller::IsDualSenseEdge()
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	if(!controller)
		return false;
	return is_dualsense_edge;
#endif
	return false;
}

bool Controller::IsHandheld()
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	if(!controller)
		return false;
	return is_handheld;
#endif
	return false;
}

bool Controller::IsSteamVirtual()
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	if(!controller)
		return false;
	return is_steam_virtual;
#endif
	return false;
}

bool Controller::IsSteamVirtualUnmasked()
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	if(!controller)
		return false;
	return is_steam_virtual_unmasked;
#endif
	return false;
}

void Controller::resetMotionControls()
{
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	if(!controller)
		return;
	accel_zero = AccelZero::active({real_accel.offset().x, real_accel.offset().y, real_accel.offset().z}, false);
	orientation_tracker = {};
	orientation_tracker.correct_tilt(tilt_correction);
	orientation_tracker.update({state.state().gyro_x, state.state().gyro_y, state.state().gyro_z}, {real_accel.offset().x, real_accel.offset().y, real_accel.offset().z}, accel_zero, static_cast<uint32_t>(last_motion_timestamp));
	orientation_tracker.apply(state.state());
#endif
}

void Controller::CorrectTilt(bool enabled)
{
	tilt_correction = enabled;
	orientation_tracker.correct_tilt(enabled);
}
