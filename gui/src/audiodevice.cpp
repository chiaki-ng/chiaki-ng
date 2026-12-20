// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "audiodevice.h"

#include <QByteArray>
#include <QHash>
#include <QMutexLocker>

#include <algorithm>
#include <array>
#include <utility>

namespace
{
	// Which devices the app plays on, and what each device has by itself
	struct Known
	{
		QMutex mutex;
		int opening = 0;
		// The ids SDL gave to what was opened, not those of the devices themselves
		QList<SDL_AudioDeviceID> open;
		QHash<SDL_AudioDeviceID, int> channels;
		int (*reader)(SDL_AudioDeviceID id) = nullptr;
	} known;

	// With the rest, such as ALSA, SDL calls every device stereo until it is opened
	bool TellsChannels()
	{
		static const QByteArrayList telling = {"coreaudio", "wasapi", "pulseaudio", "pipewire"};
		return known.reader || telling.contains(QByteArray(SDL_GetCurrentAudioDriver()));
	}

	// Call with the lock held
	bool InUse(SDL_AudioDeviceID id)
	{
		if(known.opening > 0)
			return true;
		const QByteArray name = SDL_GetAudioDeviceName(id);
		return std::any_of(known.open.cbegin(), known.open.cend(),
			[&name](SDL_AudioDeviceID open) { return name == SDL_GetAudioDeviceName(open); });
	}
}

static QList<SDL_AudioDeviceID> DeviceIds(bool recording)
{
	int count = 0;
	SDL_AudioDeviceID *ids = recording ? SDL_GetAudioRecordingDevices(&count) : SDL_GetAudioPlaybackDevices(&count);
	QList<SDL_AudioDeviceID> result;
	if(ids)
		result = QList<SDL_AudioDeviceID>(ids, ids + count);
	SDL_free(ids);
	return result;
}

static QStringList DeviceNames(const QList<SDL_AudioDeviceID> &ids)
{
	QStringList names;
	for(const auto id : ids)
	{
		const char *name = SDL_GetAudioDeviceName(id);
		names.append(name ? QString::fromUtf8(name) : QStringLiteral("Unidentified device"));
	}
	return AudioDevice::NumberSameNames(names);
}

QStringList AudioDevice::NumberSameNames(const QStringList &names)
{
	QStringList result;
	for(qsizetype i = 0; i < names.size(); i++)
	{
		const auto same = std::count(names.begin(), names.begin() + i, names[i]);
		result.append(same ? QStringLiteral("%1 (%2)").arg(names[i]).arg(same + 1) : names[i]);
	}
	return result;
}

QStringList AudioDevice::Names(bool recording)
{
	return DeviceNames(DeviceIds(recording));
}

SDL_AudioDeviceID AudioDevice::Find(const QString &name, bool recording)
{
	if(name.isEmpty())
		return recording ? SDL_AUDIO_DEVICE_DEFAULT_RECORDING : SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
	const auto ids = DeviceIds(recording);
	const auto index = DeviceNames(ids).indexOf(name);
	if(index < 0)
	{
		SDL_SetError("No such device");
		return 0;
	}
	return ids[index];
}

int AudioDevice::ChannelsOf(SDL_AudioDeviceID id)
{
	QMutexLocker locker(&known.mutex);
	SDL_AudioSpec spec = {};
	// While it is open SDL tells what it was opened with, which is what its first user asked for. Looked
	// at again afterwards, as the system can move what plays to this device in between
	if(TellsChannels() && !InUse(id) && SDL_GetAudioDeviceFormat(id, &spec, nullptr) && !InUse(id))
		known.channels[id] = known.reader ? known.reader(id) : spec.channels;
	return known.channels.value(id);
}

int AudioDevice::Channels(const QString &name)
{
	const SDL_AudioDeviceID id = name.isEmpty() ? 0 : Find(name, false);
	return id ? ChannelsOf(id) : 0;
}

void AudioDevice::SetChannelReader(int (*reader)(SDL_AudioDeviceID id))
{
	QMutexLocker locker(&known.mutex);
	known.reader = reader;
	known.channels.clear();
}

bool AudioDevice::Uses(const QString &name) const
{
	const SDL_AudioDeviceID id = name.isEmpty() ? 0 : Find(name, false);
	QMutexLocker locker(&mutex);
	if(!id || !stream)
		return false;
	const QByteArray wanted = SDL_GetAudioDeviceName(id);
	return wanted == SDL_GetAudioDeviceName(SDL_GetAudioStreamDevice(stream));
}

bool AudioDevice::Is(SDL_AudioDeviceID id) const
{
	QMutexLocker locker(&mutex);
	return id && stream && SDL_GetAudioStreamDevice(stream) == id;
}

void SDLCALL AudioDevice::StreamRecorded(void *userdata, SDL_AudioStream *stream, int additional, int total)
{
	(void)additional;
	(void)total;
	// The stream can't be destroyed while its callback runs, so this needs no lock
	const auto *device = static_cast<AudioDevice *>(userdata);
	std::array<uint8_t, 4096> data;
	for(int got; (got = SDL_GetAudioStreamData(stream, data.data(), static_cast<int>(data.size()))) > 0;)
		device->recorded(data.data(), static_cast<size_t>(got));
}

bool AudioDevice::Open(const Options &options)
{
	Close();
	const bool recording = static_cast<bool>(options.recorded);
	const SDL_AudioDeviceID id = Find(options.name, recording);
	if(!id)
		return false;
	if(!recording)
	{
		// What the sound is about to play on may be wanted for something else later
		for(const auto device : DeviceIds(false))
			ChannelsOf(device);
	}
	if(options.least_channels > 0)
	{
		const int channels = ChannelsOf(id);
		if(channels && channels < options.least_channels)
		{
			SDL_SetError("It has only %d channels", channels);
			return false;
		}
		if(!channels && TellsChannels())
		{
			SDL_SetError("It is in use, so how many channels it has isn't known");
			return false;
		}
	}
	recorded = options.recorded;
	if(!recording)
	{
		QMutexLocker locker(&known.mutex);
		known.opening++;
	}
	SDL_AudioStream *opened = OpenStream(id, options);
	if(!recording)
	{
		QMutexLocker locker(&known.mutex);
		known.opening--;
		if(opened)
			known.open.append(SDL_GetAudioStreamDevice(opened));
	}
	QMutexLocker locker(&mutex);
	stream = opened;
	return opened;
}

SDL_AudioStream *AudioDevice::OpenStream(SDL_AudioDeviceID id, const Options &options)
{
	if(options.sample_frames > 0)
		SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, QByteArray::number(options.sample_frames).constData());
	SDL_AudioStream *opened = SDL_OpenAudioDeviceStream(id, &options.spec, options.recorded ? StreamRecorded : nullptr, this);
	if(!opened)
		return nullptr;
	SDL_AudioSpec actual = {};
	if(options.least_channels > 0 && SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(opened), &actual, nullptr)
			&& actual.channels < options.least_channels)
	{
		SDL_DestroyAudioStream(opened);
		{
			// The first to open it got all it has
			QMutexLocker locker(&known.mutex);
			known.opening--;
			if(!InUse(id))
				known.channels[id] = actual.channels;
			known.opening++;
		}
		SDL_SetError("It only plays %d channels now", actual.channels);
		return nullptr;
	}
	if(options.queued_rate > 0)
	{
		SDL_AudioSpec queued = options.spec;
		queued.freq = options.queued_rate;
		if(!SDL_SetAudioStreamFormat(opened, &queued, nullptr))
		{
			SDL_DestroyAudioStream(opened);
			return nullptr;
		}
	}
	return opened;
}

bool AudioDevice::OpenBeside(const AudioDevice &other, const Options &options, const std::function<void()> &release, const std::function<void()> &reopen)
{
	if(Open(options))
		return true;
	if(!other.Uses(options.name))
		return false;
	// Nothing to gain from interrupting the other when the device is known to have too few
	const int channels = Channels(options.name);
	if(channels && channels < options.least_channels)
		return false;
	release();
	const bool opened = Open(options);
	const QByteArray error = SDL_GetError();
	reopen();
	if(!opened)
		SDL_SetError("%s", error.constData());
	return opened;
}

void AudioDevice::Close()
{
	SDL_AudioStream *closing;
	{
		QMutexLocker locker(&mutex);
		closing = std::exchange(stream, nullptr);
	}
	if(closing)
	{
		const SDL_AudioDeviceID id = SDL_GetAudioStreamDevice(closing);
		// Closes the device as well, and waits for a callback that is running
		SDL_DestroyAudioStream(closing);
		QMutexLocker locker(&known.mutex);
		known.open.removeOne(id);
	}
	recorded = nullptr;
}

bool AudioDevice::IsOpen() const
{
	QMutexLocker locker(&mutex);
	return stream;
}

void AudioDevice::SetPaused(bool paused)
{
	QMutexLocker locker(&mutex);
	if(!stream)
		return;
	if(!paused)
	{
		SDL_ResumeAudioStreamDevice(stream);
		return;
	}
	SDL_PauseAudioStreamDevice(stream);
	if(recorded)
		SDL_ClearAudioStream(stream);
}

size_t AudioDevice::Queued() const
{
	QMutexLocker locker(&mutex);
	return stream ? static_cast<size_t>(std::max(SDL_GetAudioStreamQueued(stream), 0)) : 0;
}

void AudioDevice::Clear()
{
	QMutexLocker locker(&mutex);
	if(stream)
		SDL_ClearAudioStream(stream);
}

void AudioDevice::Drop(size_t size)
{
	QMutexLocker locker(&mutex);
	SDL_AudioSpec queued, played;
	if(!stream || !SDL_GetAudioStreamFormat(stream, &queued, &played))
		return;
	// It comes out as the device takes it
	const size_t frames = size / SDL_AUDIO_FRAMESIZE(queued) * played.freq / queued.freq;
	size_t left = frames * SDL_AUDIO_FRAMESIZE(played);
	std::array<uint8_t, 4096> data;
	while(left > 0)
	{
		const int got = SDL_GetAudioStreamData(stream, data.data(), static_cast<int>(std::min(left, data.size())));
		if(got <= 0)
			return;
		left -= got;
	}
}

int AudioDevice::BufferMs() const
{
	QMutexLocker locker(&mutex);
	SDL_AudioSpec spec = {};
	int frames = 0;
	if(!stream || !SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(stream), &spec, &frames) || spec.freq <= 0)
		return 0;
	return frames * 1000 / spec.freq;
}

bool AudioDevice::Queue(const void *data, size_t size)
{
	QMutexLocker locker(&mutex);
	return stream && SDL_PutAudioStreamData(stream, data, static_cast<int>(size));
}

QString AudioDevice::Description() const
{
	QMutexLocker locker(&mutex);
	SDL_AudioSpec spec = {};
	int frames = 0;
	if(!stream || !SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(stream), &spec, &frames))
		return QStringLiteral("unknown format");
	return QStringLiteral("%1 channels @ %2 Hz, %3, %4 frames at a time")
		.arg(spec.channels).arg(spec.freq).arg(QString::fromUtf8(SDL_GetAudioFormatName(spec.format))).arg(frames);
}
