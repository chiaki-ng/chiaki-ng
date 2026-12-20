// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_VOICEAUDIO_H
#define CHIAKI_VOICEAUDIO_H

#include "audiodevice.h"
#include "echocanceller.h"
#include "sharedsound.h"

#include <QObject>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <vector>

// The sound of a party voice chat: records the microphone, takes out what this computer plays, and plays the
// voices of the others beside the game.
//
// Opening a device and cancelling the echo happen on a thread of its own. Start(), Stop() and Play() can be
// called from any other.
class VoiceAudio : public QObject
{
	Q_OBJECT
	friend class PartyVoiceTest;

	public:
		static constexpr int rate = 48000;
		// 20 ms, as the core takes it
		static constexpr size_t frame_samples = 960;
		// Voices that wait longer than this beside what the device takes at a time are dropped, the oldest first, as
		// after the device stood still: their echo would come too late to be found
		static constexpr int most_waiting_ms = 80;

		struct Options
		{
			// Empty for the system's default devices
			QString output;
			QString input;
			int noise_suppress_db = 6;
			int echo_suppress_db = 30;
		};
		// Gets frame_samples at a time, on the thread of the sound
		using Recorded = std::function<void(std::span<const int16_t, frame_samples> samples)>;

		explicit VoiceAudio(std::shared_ptr<SharedSound> shared);
		~VoiceAudio();

		void Start(const Options &options, Recorded recorded);
		// Afterwards nothing more is recorded or played
		void Stop();
		void Play(std::span<const int16_t> samples);

	public slots:
		void DeviceRemoved(quint32 device);
		void DevicesAdded();

	signals:
		// Whether there is a microphone to record from. Without one the others are still heard
		void MicrophoneFound(bool found);

	private:
		static constexpr int retry_ms = 500;
		static constexpr int most_retries = 10;
		static constexpr int fit_ms = 1000;

		void OpenOutput(const QString &name);
		void OpenInput(const QString &name);
		void Retry();
		void FitBuffer();
		void Take(const uint8_t *data, size_t size);
		void Drain();
		void SetMicrophoneFound(bool found);

		QThread thread;
		std::shared_ptr<SharedSound> shared;
		// What follows belongs to the thread
		bool running = false;
		int retries = 0;
		Options options;
		// What is open now, which is the default one while the chosen one is away
		QString output_name;
		QString input_name;
		Recorded recorded;
		std::unique_ptr<EchoCanceller> canceller;
		int buffer_ms = 0;
		QTimer fit_timer{this};
		std::optional<bool> microphone_found;
		std::vector<int16_t> frame;

		// What the party played, until the microphone has heard it
		PlayedSound voices;
		AudioDevice output;
		AudioDevice input;
		std::atomic<bool> playing = false;
		std::atomic<size_t> most_waiting = 0;
		std::mutex taken_mutex;
		std::vector<uint8_t> taken;
		bool drain_queued = false;
};

#endif // CHIAKI_VOICEAUDIO_H
