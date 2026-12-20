// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "rumbleplayer.h"
#include "chiakitypes.h"
#include "controllermanager.h"

#include <QMutexLocker>

#include <utility>

// Shorter than the least time between two commands to a controller
#define RUMBLE_INTERVAL_MS 10
// This many refusals in a row mean the connection doesn't take HD rumble any more
#define HD_FAILURES_MAX 3

RumblePlayer::RumblePlayer(Targets targets, QObject *parent)
	: QObject(parent), targets(std::move(targets))
{
	timer.setTimerType(Qt::PreciseTimer);
	timer.setInterval(RUMBLE_INTERVAL_MS);
	connect(&timer, &QTimer::timeout, this, &RumblePlayer::Play);
}

void RumblePlayer::PushHaptics(const uint8_t *pcm, size_t size, float gain)
{
	if(stopped.load())
		return;
	const uint64_t now = chiaki_time_now_monotonic_ms();
	{
		QMutexLocker locker(&haptics_mutex);
		haptics.PushPieces(pcm, size, gain, now);
		if(!haptics.Playing(now))
			return;
	}
	Wake();
}

void RumblePlayer::SetConsoleRumble(uint8_t left, uint8_t right)
{
	if(stopped.load())
		return;
	const int64_t now = static_cast<int64_t>(chiaki_time_now_monotonic_ms());
	for(const auto &target : targets())
		outputs[target.id];
	// Also for those that don't play now, which would come back with what the console wanted before
	for(auto &output : outputs)
		output.mix.SetConsole(left, right, now);
	Wake();
}

void RumblePlayer::Wake()
{
	if(awake.exchange(true))
		return;
	QMetaObject::invokeMethod(this, [this] {
		timer.start();
		Play();
	});
}

void RumblePlayer::Play()
{
	const int64_t now = static_cast<int64_t>(chiaki_time_now_monotonic_ms());
	// Before looking at the haptics, so what arrives after that wakes this again
	awake.store(false);
	bool playing = false;
	const auto before = std::exchange(played, {});
	for(const auto &target : targets())
	{
		playing |= PlayOn(target, now);
		played[target.id] = target;
	}
	for(const auto &target : before)
	{
		if(played.contains(target.id) || !LetGo(target, now))
			continue;
		playing = true;
		played[target.id] = target;
	}
	if(playing)
		awake.store(true);
	else if(!awake.load())
		timer.stop();
}

bool RumblePlayer::PlayOn(const Target &target, int64_t now)
{
	auto controller = target.controller;
	const bool own_intensity = controller->IsDualSense() || controller->IsDualSenseEdge();
	const float wanted = intensity.load();
	const float scale = own_intensity ? (wanted > 0.0f ? 1.0f : 0.0f) : wanted;
	Output &output = outputs[target.id];
	if(stopped.load())
	{
		StopHD(output, controller, now);
		return output.hd_unsilenced;
	}

	const bool hd = target.haptics && !output.hd_refused && controller->HasHDRumble() && output.mix.Console(now, target.rumble).Off();
	RumbleSides sides;
	bool haptics_playing = false;
	if(target.haptics)
	{
		QMutexLocker locker(&haptics_mutex);
		const float own = scale * target.haptic_rumble;
		sides = hd ? haptics.Curved(now, own) : haptics.Linear(now, own);
		haptics_playing = haptics.Playing(now);
	}
	if(hd)
	{
		output.mix.SetHaptics({});
		RumbleSides tone;
		if(output.hd.Next(sides, now, controller->IsWired(), tone))
			PlayHD(output, controller, tone, now);
		else if(!output.hd.Playing())
			StopHD(output, controller, now);
	}
	else
	{
		StopHD(output, controller, now);
		output.mix.SetHaptics(RumbleLevel::OfHaptics(sides));
	}

	const bool console_waiting = !output.mix.Console(now, 1.0f).Off();
	RumbleLevel level;
	if(output.mix.Next(now, scale * target.rumble, level))
	{
		if(!level.Off())
			emit MotorsStarting(target.id);
		controller->SetHapticRumble(level.low, level.high, RumbleMix::duration_ms);
		if(level.Off())
			emit MotorsStopped(target.id);
	}
	return haptics_playing || console_waiting || output.mix.Playing() || output.hd.Playing() || output.hd_unsilenced;
}

bool RumblePlayer::LetGo(const Target &target, int64_t now)
{
	Output &output = outputs[target.id];
	StopHD(output, target.controller, now);
	// Only if it runs, as even a zero could disturb haptics that play natively
	if(output.mix.Playing())
		target.controller->SetHapticRumble(0, 0, RumbleMix::duration_ms);
	output.mix.Silence();
	return output.hd_unsilenced;
}

void RumblePlayer::PlayHD(Output &output, Controller *controller, const RumbleSides &tone, int64_t now)
{
	if(controller->SetHDRumble(tone))
	{
		output.hd_taken = true;
		output.hd_failures = 0;
		output.hd_unsilenced = false;
		return;
	}
	if(tone.Silent())
	{
		output.hd_unsilenced = true;
		output.hd_silence_at = now;
		return;
	}
	// One refusal among others can be a full queue. The pacer tells the tone again by itself
	if(output.hd_taken && ++output.hd_failures < HD_FAILURES_MAX)
		return;
	output.hd_refused = true;
	output.hd.Stop();
	output.hd_unsilenced = output.hd_taken;
	output.hd_silence_at = now;
}

void RumblePlayer::StopHD(Output &output, Controller *controller, int64_t now)
{
	const bool due = output.hd_unsilenced && now - output.hd_silence_at >= HDRumblePacer::least_wireless_ms;
	if(output.hd.Stop() || due)
		PlayHD(output, controller, {}, now);
}

void RumblePlayer::Stop()
{
	stopped.store(true);
	const int64_t now = static_cast<int64_t>(chiaki_time_now_monotonic_ms());
	for(const auto &target : std::as_const(played))
		LetGo(target, now);
	for(const auto &target : targets())
	{
		Quiet(target);
		outputs[target.id].mix = {};
	}
}

void RumblePlayer::Quiet(const Target &target)
{
	Output &output = outputs[target.id];
	StopHD(output, target.controller, static_cast<int64_t>(chiaki_time_now_monotonic_ms()));
	if(output.hd_unsilenced)
		Wake();
	output.mix.Silence();
	target.controller->SetHapticRumble(0, 0, RumbleMix::duration_ms);
}
