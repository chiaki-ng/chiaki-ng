// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "microphoneclaim.h"

#include <utility>

std::optional<bool> MicrophoneClaim::Switch(bool on, MicrophoneChoice now)
{
	return on == (now == MicrophoneChoice::On) ? std::nullopt : std::optional(on);
}

std::optional<bool> MicrophoneClaim::Claim(std::optional<VoiceChannel> claimed, MicrophoneChoice now, bool by_itself)
{
	if(claimed == channel)
		return {};
	own = Own(now);
	const auto before = std::exchange(channel, claimed);
	stays_off = !channel && by_itself && before == VoiceChannel::Party;
	if(!channel && by_itself)
		return {};
	if(!channel)
		return Switch(own == MicrophoneChoice::On, now);
	return Switch(*channel == VoiceChannel::Game, now);
}

std::optional<bool> MicrophoneClaim::Press(MicrophoneChoice now)
{
	if(channel == VoiceChannel::Party)
	{
		own = own == MicrophoneChoice::On ? MicrophoneChoice::Muted : MicrophoneChoice::On;
		return {};
	}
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
