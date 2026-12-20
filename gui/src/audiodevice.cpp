// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "audiodevice.h"

#include <QByteArray>
#include <QMutexLocker>

#include <algorithm>
#include <array>
#include <utility>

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
	if(options.sample_frames > 0)
		SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, QByteArray::number(options.sample_frames).constData());
	recorded = options.recorded;
	SDL_AudioStream *opened = SDL_OpenAudioDeviceStream(id, &options.spec, recording ? StreamRecorded : nullptr, this);
	if(!opened)
		return false;
	SDL_AudioSpec actual = {};
	if(options.least_channels > 0 && SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(opened), &actual, nullptr)
			&& actual.channels < options.least_channels)
	{
		SDL_DestroyAudioStream(opened);
		SDL_SetError("It has only %d channels", actual.channels);
		return false;
	}
	if(options.queued_rate > 0)
	{
		SDL_AudioSpec queued = options.spec;
		queued.freq = options.queued_rate;
		if(!SDL_SetAudioStreamFormat(opened, &queued, nullptr))
		{
			SDL_DestroyAudioStream(opened);
			return false;
		}
	}
	QMutexLocker locker(&mutex);
	stream = opened;
	return true;
}

void AudioDevice::Close()
{
	SDL_AudioStream *closing;
	{
		QMutexLocker locker(&mutex);
		closing = std::exchange(stream, nullptr);
	}
	// Closes the device as well, and waits for a callback that is running
	SDL_DestroyAudioStream(closing);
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
