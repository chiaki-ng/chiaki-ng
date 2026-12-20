// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "microphoneclaim.h"

std::optional<bool> MicrophoneClaim::Switch(bool on, MicrophoneChoice now)
{
	return on == (now == MicrophoneChoice::On) ? std::nullopt : std::optional(on);
}

std::optional<bool> MicrophoneClaim::Claim(std::optional<VoiceChannel> claimed, MicrophoneChoice now, AfterVoice after)
{
	if(!claimed && after == AfterVoice::Mute)
	{
		channel.reset();
		stays_off = true;
		return Switch(false, now);
	}
	if(claimed == channel)
		return {};
	own = Own(now);
	channel = claimed;
	stays_off = false;
	if(channel)
		return Switch(*channel == VoiceChannel::Game, now);
	return after == AfterVoice::Stay ? std::nullopt : Switch(own == MicrophoneChoice::On, now);
}

std::optional<bool> MicrophoneClaim::Press(MicrophoneChoice now)
{
	return now != MicrophoneChoice::On;
}

void MicrophoneClaim::Pressed(MicrophoneChoice now)
{
	if(channel == VoiceChannel::Game)
		own = now;
}

std::optional<bool> MicrophoneClaim::Start(bool with_microphone, MicrophoneChoice now)
{
	// One that the user muted already stays so
	if(!channel)
		return with_microphone && !stays_off && now == MicrophoneChoice::Off ? std::optional(true) : std::nullopt;
	if(with_microphone && own == MicrophoneChoice::Off)
		own = MicrophoneChoice::On;
	if(*channel == VoiceChannel::Game && now == MicrophoneChoice::Muted)
		return {};
	return Switch(*channel == VoiceChannel::Game, now);
}
