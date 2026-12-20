// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_AUDIODEVICE_H
#define CHIAKI_AUDIODEVICE_H

#include <SDL3/SDL.h>

#include <QMutex>
#include <QString>
#include <QStringList>

#include <cstddef>
#include <cstdint>
#include <functional>

// The loudest audio_volume in settings, which plays the sound as it came
#define AUDIO_VOLUME_MAX 128

// One open SDL audio device with the stream that converts to or from its format.
//
// One thread opens and closes it while others may play: the lock keeps a stream from being destroyed while
// it is used. It isn't held while the system opens or closes the device, which can take long.
class AudioDevice
{
	friend class StreamSessionTest;

public:
	// Takes recorded sound on SDL's audio thread
	using Recorded = std::function<void(const uint8_t *data, size_t size)>;

	struct Options
	{
		// Empty for the system's default device
		QString name;
		SDL_AudioSpec spec = {};
		// How much the device takes at a time, in frames
		int sample_frames = 0;
		// The rate of the sound that is queued, when it isn't the device's
		int queued_rate = 0;
		// A device with fewer channels than this isn't used
		int least_channels = 0;
		// Records instead of playing when set
		Recorded recorded;
	};

	AudioDevice() = default;
	AudioDevice(const AudioDevice &) = delete;
	AudioDevice &operator=(const AudioDevice &) = delete;
	~AudioDevice() { Close(); }

	// Opens the device paused; false with SDL_GetError() set when it can't
	bool Open(const Options &options);
	// The same for a device that other may be using with too few channels, which the first to open a device
	// decides for all: other then lets go of it in release() and takes it again in reopen()
	bool OpenBeside(const AudioDevice &other, const Options &options, const std::function<void()> &release, const std::function<void()> &reopen);
	void Close();
	bool IsOpen() const;
	// Pausing a recording forgets what was recorded, so none of it is sent later
	void SetPaused(bool paused);
	// The bytes queued and not yet played
	size_t Queued() const;
	void Clear();
	// Forgets this many of the queued bytes, those that would be played first
	void Drop(size_t size);
	// How much the device takes at a time, in milliseconds, or 0 while that isn't known. Whoever opened it first
	// decided, and the system can change it or move what plays to another device
	int BufferMs() const;
	bool Queue(const void *data, size_t size);
	// Whether it plays on the device with this name now; the system can move one opened as the default
	bool Uses(const QString &name) const;
	// Whether SDL means this one, as when it says that a device is gone. What was opened by name then stays silent
	bool Is(SDL_AudioDeviceID id) const;
	// What the device really plays or records, for the log
	QString Description() const;

	// How many channels a playback device has itself, or 0 while that isn't known: SDL only tells as long as
	// nothing has it open, and with some drivers not at all. What it told is remembered for later
	static int Channels(const QString &name);
	// Asks this instead of SDL, for tests: SDL's silent driver has only a stereo device
	static void SetChannelReader(int (*reader)(SDL_AudioDeviceID id));
	// The names of the devices, as they are kept in settings
	static QStringList Names(bool recording);
	// Two devices can have one name: the second becomes "Name (2)", as it always was in settings
	static QStringList NumberSameNames(const QStringList &names);

private:
	static SDL_AudioDeviceID Find(const QString &name, bool recording);
	static int ChannelsOf(SDL_AudioDeviceID id);
	SDL_AudioStream *OpenStream(SDL_AudioDeviceID id, const Options &options);
	static void SDLCALL StreamRecorded(void *userdata, SDL_AudioStream *stream, int additional, int total);

	mutable QMutex mutex;
	SDL_AudioStream *stream = nullptr;
	Recorded recorded;
};

#endif
