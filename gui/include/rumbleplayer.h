// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_RUMBLEPLAYER_H
#define CHIAKI_RUMBLEPLAYER_H

#include "hapticrumble.h"

#include <QHash>
#include <QList>
#include <QMutex>
#include <QObject>
#include <QTimer>

#include <atomic>
#include <functional>

class Controller;

// Plays the game's rumble on every controller, together with the console's haptics on those that have no
// better way to play them
class RumblePlayer : public QObject
{
	Q_OBJECT

public:
	struct Target
	{
		int id = -1;
		Controller *controller = nullptr;
		// Whether its motors stand in for haptics now
		bool haptics = false;
		// How strongly this controller plays the console's rumble and the haptics its motors stand in for
		float rumble = 1.0f;
		float haptic_rumble = 1.0f;
	};
	using Targets = std::function<QList<Target>()>;

	explicit RumblePlayer(Targets targets, QObject *parent = nullptr);

	// From any thread; gain is how strongly the user wants haptics as rumble
	void PushHaptics(const uint8_t *pcm, size_t size, float gain);
	// From any thread: how strong the console wants it, 0 for off. A DualSense is told that itself
	void SetIntensity(float intensity) { this->intensity.store(intensity); }

	void SetConsoleRumble(uint8_t left, uint8_t right);
	// Lets go of a controller's motors, when its haptics start to play natively
	void Quiet(const Target &target);
	void Forget(int id) { outputs.remove(id); played.remove(id); }
	// Quiets every controller and takes no more rumble or haptics, for the end of the session
	void Stop();

signals:
	// Right before a controller's motors are told to run, each time, and right after they stop
	void MotorsStarting(int id);
	void MotorsStopped(int id);

private:
	struct Output
	{
		RumbleMix mix;
		HDRumblePacer hd;
		// This connection doesn't take HD rumble, so the controller gets ordinary rumble
		bool hd_refused = false;
		bool hd_taken = false;
		int hd_failures = 0;
		// The packet that ends HD rumble was refused, so it has to be sent again
		bool hd_unsilenced = false;
		int64_t hd_silence_at = 0;
	};

	void Wake();
	void Play();
	// True while something plays, so this has to be called again
	bool PlayOn(const Target &target, int64_t now);
	// Ends what a controller that is no longer a target still plays; true if it has to be told again
	bool LetGo(const Target &target, int64_t now);
	void PlayHD(Output &output, Controller *controller, const RumbleSides &tone, int64_t now);
	void StopHD(Output &output, Controller *controller, int64_t now);

	const Targets targets;
	QTimer timer;
	std::atomic<bool> awake = false;
	std::atomic<bool> stopped = false;
	std::atomic<float> intensity = 1.0f;
	mutable QMutex haptics_mutex;
	HapticRumble haptics;
	QHash<int, Output> outputs;
	// The targets the last time
	QHash<int, Target> played;
};

#endif
