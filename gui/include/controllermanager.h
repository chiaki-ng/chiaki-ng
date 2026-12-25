// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_CONTROLLERMANAGER_H
#define CHIAKI_CONTROLLERMANAGER_H

#include "chiakitypes.h"
#include "controllerpreferences.h"
#include "hapticrumble.h"

#include <QObject>
#include <QSet>
#include <QMap>
#include <QString>
#include <QTimer>

#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
#include <SDL3/SDL.h>
#endif

#define PS_TOUCHPAD_MAXX 1920
#define PS_TOUCHPAD_MAXY 1079

class Controller;

class ControllerManager : public QObject
{
	Q_OBJECT

	friend class Controller;

	private:
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
		QSet<int> available_controllers;
#endif
		QMap<int, Controller *> open_controllers;
		bool creating_controller_mapping;
		bool joystick_allow_background_events;
		bool is_app_active;
		bool moved = false;
		bool buttons_by_position = false;
		uint8_t dualsense_intensity;

		void ControllerClosed(Controller *controller);
		void CheckMoved();

	private slots:
		void UpdateAvailableControllers();
		void HandleEvents();
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
		void ControllerEvent(SDL_Event evt);
#endif

	public:
		static ControllerManager *GetInstance();

		ControllerManager(QObject *parent = nullptr);
		~ControllerManager();
		static void SetButtonsByPos(bool enabled);
		void SetAllowJoystickBackgroundEvents(bool enabled);
		void SetIsAppActive(bool active);
		// Whether what the controllers do counts now
		bool IsListening() const { return joystick_allow_background_events || is_app_active; }
		void SetDualSenseIntensity(uint8_t intensity) { dualsense_intensity = intensity; };
		uint8_t GetDualSenseIntensity() { return dualsense_intensity; };
		void creatingControllerMapping(bool creating_controller_mapping);
		QSet<int> GetAvailableControllers();
		Controller *OpenController(int device_id);

	signals:
		// SDL turns SIGINT and SIGTERM into a quit event, as it has no windows of its own to close
		void QuitRequested();
		void AvailableControllersUpdated();
		void ControllerMoved();
		void AudioOutputDeviceAdded(const QString &name);
		void AudioInputDeviceAdded();
		void AudioDeviceRemoved(quint32 device);
};

class Controller : public QObject
{
	Q_OBJECT

	friend class ControllerManager;

	private:
		Controller(int device_id, ControllerManager *manager);

#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
		void UpdateState(SDL_Event event);
		void SetDualSenseRumble(uint8_t left, uint8_t right);
		// What a DualSense says its triggers are doing, with SDL built with the trigger state patch
		void ReadTriggerStates();
		bool HandleButtonEvent(SDL_GamepadButtonEvent event);
		bool HandleAxisEvent(SDL_GamepadAxisEvent event);
		bool HandleSensorEvent(SDL_GamepadSensorEvent event);
		static bool IsUserInput(const SDL_Event &event);
		bool HandleTouchpadEvent(SDL_GamepadTouchpadEvent event);
#endif

		void TakeMappingInput(const QString &input);

		int ref;
		ControllerManager *manager;
		int id;
		libchiaking::controllers::OrientationTracker orientation_tracker;
		bool tilt_correction = true;
		ChiakiControllerState state;
		bool updating_mapping_button;
		QHash<int, int> mapping_axis_rest;
		TriggerStrength trigger_strength = TriggerStrength::Strong;
		bool is_dualsense;
		bool is_handheld;
		bool is_steam_virtual;
		bool is_steam_virtual_unmasked;
		bool is_dualsense_edge;
		bool has_led;
		// The bottom button is labelled B, as on Nintendo's controllers
		bool swapped_labels = false;
		uint16_t firmware_version;

#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
		QMap<QPair<Sint64, Sint64>, uint8_t> touch_ids;
		SDL_Gamepad *controller;
		libchiaking::controllers::AccelZero accel_zero;
		libchiaking::controllers::AccelZero real_accel;
		uint32_t last_motion_timestamp;
#endif

	public:
		~Controller();

		void Ref();
		void Unref();

		bool IsConnected();
		int GetDeviceID();
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
		SDL_Gamepad *GetController() { return controller; };
#endif
		QString GetName();
		QString GetVIDPIDString();
		QString GetType();
		bool IsPS();
		QString GetGUIDString();
		ChiakiControllerState GetState();
		void SetRumble(uint8_t left, uint8_t right);
		void SetTriggerEffects(uint8_t type_left, const uint8_t *data_left, uint8_t type_right, const uint8_t *data_right);
		// The lamp of the Mute button, and whether the controller keeps its microphone silent
		void SetDualsenseMic(bool lamp, bool silent);
		void SetHapticRumble(uint16_t left, uint16_t right, uint32_t duration_ms);
		// A strength for each side, on the one controller whose packet is known; false when it wasn't sent
		bool HasHDRumble();
		bool SetHDRumble(const RumbleSides &sides);
		// Bluetooth DualSense haptics through SDL built with the waveform patch (scripts/flatpak): turns
		// waveform reports on or off, false when this SDL or controller can't; then sends one report
		bool SetWaveformMode(bool enabled);
		bool SendWaveform(const uint8_t *report, size_t size);
		void SetTriggerStrength(TriggerStrength strength) { trigger_strength = strength; }
		void StartUpdatingMapping();
		void IsUpdatingMappingButton(bool is_updating_mapping_button);
		// Whether one of the inputs NewButtonMapping reported is still held
		bool IsInputHeld(const QString &input);
		// Whether the face buttons count by their labels though the mapping has them by where they are
		bool SwapsFaceButtons();
		void ChangeLEDColor(const uint8_t *led_color);
		void ChangePlayerIndex(const uint8_t player_index);
		bool IsDualSense();
		bool IsHandheld();
		bool IsSteamVirtual();
		bool IsSteamVirtualUnmasked();
		bool IsDualSenseEdge();
		bool IsWireless();
		bool IsWired();
		bool HasMotionSensors();
		bool HasTouchpad();
		// Without a touchpad, and with nothing mapped to one, Back is the touchpad and Misc 1 is Share, as in the macOS app
		bool MovesTouchpad();
		// The buttons there are on it, as in its state
		uint32_t GetButtons();
		void resetMotionControls();
		void CorrectTilt(bool enabled);
		bool CorrectsTilt() const { return tilt_correction; }

	signals:
		void StateChanged();
		void MicButtonPush();
		void NewButtonMapping(QString button);
		void UpdatingControllerMapping(Controller* controller);
};
#endif // CHIAKI_CONTROLLERMANAGER_H
