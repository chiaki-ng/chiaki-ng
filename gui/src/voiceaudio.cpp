// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "voiceaudio.h"

#include <QLoggingCategory>

#include <algorithm>
#include <array>
#include <cstring>
#include <utility>

Q_DECLARE_LOGGING_CATEGORY(chiakiGui)

#define FRAMES_AT_A_TIME 480
#define MOST_TAKEN_BYTES (VoiceAudio::rate / 5 * sizeof(int16_t))

VoiceAudio::VoiceAudio(std::shared_ptr<SharedSound> shared)
	: shared(std::move(shared))
{
	fit_timer.setInterval(fit_ms);
	connect(&fit_timer, &QTimer::timeout, this, &VoiceAudio::FitBuffer);
	thread.setObjectName("Party voice sound");
	moveToThread(&thread);
	thread.start();
}

VoiceAudio::~VoiceAudio()
{
	Stop();
	thread.quit();
	thread.wait();
}

void VoiceAudio::Start(const Options &options, Recorded recorded)
{
	QMetaObject::invokeMethod(this, [this, options, recorded = std::move(recorded)]() mutable {
		this->options = options;
		this->recorded = std::move(recorded);
		canceller.reset();
		voices.SetWanted(true);
		shared->game.SetWanted(true);
		microphone_found.reset();
		frame.clear();
		running = true;
		retries = 0;
		OpenOutput(options.output);
		FitBuffer();
		OpenInput(options.input);
		Retry();
		fit_timer.start();
	}, Qt::BlockingQueuedConnection);
}

void VoiceAudio::Stop()
{
	QMetaObject::invokeMethod(this, [this] {
		running = false;
		fit_timer.stop();
		playing = false;
		output.Close();
		// Waits for what is being recorded right now
		input.Close();
		shared->game.SetWanted(false);
		voices.SetWanted(false);
		recorded = nullptr;
		const std::lock_guard lock(taken_mutex);
		taken.clear();
	}, Qt::BlockingQueuedConnection);
}

void VoiceAudio::OpenOutput(const QString &name)
{
	playing = false;
	AudioDevice::Options wanted;
	wanted.name = name;
	wanted.spec = {SDL_AUDIO_S16, 1, rate};
	wanted.sample_frames = FRAMES_AT_A_TIME;
	if(!output.Open(wanted) && !name.isEmpty())
	{
		qCWarning(chiakiGui) << "Party voice: the chosen audio output couldn't be opened, using the default one:" << SDL_GetError();
		wanted.name.clear();
		output.Open(wanted);
	}
	output_name = wanted.name;
	if(!output.IsOpen())
	{
		qCWarning(chiakiGui) << "Party voice: no audio output:" << SDL_GetError();
		return;
	}
	output.SetPaused(false);
	FitBuffer();
	playing = true;
	qCInfo(chiakiGui) << "Party voice: playing to" << output.Description();
}

// SDL says nothing when a device takes more at a time than before, so it is looked at now and then
void VoiceAudio::FitBuffer()
{
	const int now = std::clamp(output.BufferMs(), 10, 200);
	if(canceller && now == buffer_ms)
		return;
	buffer_ms = now;
	most_waiting = static_cast<size_t>(rate / 1000 * (buffer_ms + most_waiting_ms));
	shared->party_buffer_ms = buffer_ms;
	canceller = std::make_unique<EchoCanceller>(frame_samples, rate, EchoCanceller::TailMs(buffer_ms), options.noise_suppress_db, options.echo_suppress_db);
}

void VoiceAudio::OpenInput(const QString &name)
{
	AudioDevice::Options wanted;
	wanted.name = name;
	wanted.spec = {SDL_AUDIO_S16, 1, rate};
	wanted.sample_frames = FRAMES_AT_A_TIME;
	wanted.recorded = [this](const uint8_t *data, size_t size) { Take(data, size); };
	if(!input.Open(wanted) && !name.isEmpty())
	{
		qCWarning(chiakiGui) << "Party voice: the chosen microphone couldn't be opened, using the default one:" << SDL_GetError();
		wanted.name.clear();
		input.Open(wanted);
	}
	input_name = wanted.name;
	if(input.IsOpen())
	{
		input.SetPaused(false);
		qCInfo(chiakiGui) << "Party voice: recording from" << input.Description();
		SetMicrophoneFound(true);
	}
	else
		qCWarning(chiakiGui) << "Party voice: no microphone:" << SDL_GetError();
}

// A device can need a moment, as a headset that changes how it is connected once its microphone is used
void VoiceAudio::Retry()
{
	if(!running || (output.IsOpen() && input.IsOpen()))
		return;
	if(!input.IsOpen() && retries > 0)
		SetMicrophoneFound(false);
	// From then on it waits for a device to be connected
	if(retries++ >= most_retries)
		return;
	QTimer::singleShot(retry_ms, this, [this, attempt = retries] {
		if(!running || attempt != retries)
			return;
		if(!output.IsOpen())
			OpenOutput(options.output);
		if(!input.IsOpen())
			OpenInput(options.input);
		Retry();
	});
}

void VoiceAudio::SetMicrophoneFound(bool found)
{
	if(microphone_found == found)
		return;
	microphone_found = found;
	emit MicrophoneFound(found);
}

void VoiceAudio::DeviceRemoved(quint32 device)
{
	if(!running)
		return;
	if(output.Is(device))
		OpenOutput(QString());
	if(input.Is(device))
	{
		input.Close();
		OpenInput(QString());
	}
	retries = 0;
	Retry();
}

void VoiceAudio::DevicesAdded()
{
	if(!running)
		return;
	if(!output.IsOpen() || (output_name != options.output && AudioDevice::Names(false).contains(options.output)))
		OpenOutput(options.output);
	if(!input.IsOpen() || (input_name != options.input && AudioDevice::Names(true).contains(options.input)))
		OpenInput(options.input);
	retries = 0;
	Retry();
}

void VoiceAudio::Play(std::span<const int16_t> samples)
{
	if(!playing)
		return;
	const size_t most = most_waiting * sizeof(int16_t);
	const size_t queued = output.Queued();
	if(queued > most)
		output.Drop(queued - most);
	output.Queue(samples.data(), samples.size_bytes());
	voices.Put(samples);
	shared->party.Put(samples);
}

// On the thread of SDL that records
void VoiceAudio::Take(const uint8_t *data, size_t size)
{
	{
		const std::lock_guard lock(taken_mutex);
		taken.insert(taken.end(), data, data + size);
		if(taken.size() > MOST_TAKEN_BYTES)
			taken.erase(taken.begin(), taken.end() - MOST_TAKEN_BYTES);
		if(std::exchange(drain_queued, true))
			return;
	}
	QMetaObject::invokeMethod(this, &VoiceAudio::Drain, Qt::QueuedConnection);
}

void VoiceAudio::Drain()
{
	std::vector<uint8_t> bytes;
	{
		const std::lock_guard lock(taken_mutex);
		bytes.swap(taken);
		drain_queued = false;
	}
	if(!running)
		return;
	const size_t before = frame.size();
	frame.resize(before + bytes.size() / sizeof(int16_t));
	std::memcpy(frame.data() + before, bytes.data(), (frame.size() - before) * sizeof(int16_t));
	size_t done = 0;
	for(; frame.size() - done >= frame_samples; done += frame_samples)
	{
		std::array<int16_t, frame_samples> samples;
		std::array<int16_t, frame_samples> played = {};
		std::copy_n(frame.begin() + static_cast<std::ptrdiff_t>(done), frame_samples, samples.begin());
		voices.MixInto(played);
		shared->game.MixInto(played);
		canceller->Run(samples, played);
		recorded(samples);
	}
	frame.erase(frame.begin(), frame.begin() + static_cast<std::ptrdiff_t>(done));
}
