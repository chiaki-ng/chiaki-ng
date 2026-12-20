// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_MICROPHONECLAIM_H
#define CHIAKI_MICROPHONECLAIM_H

#include "partyvoicemachine.h"

#include <optional>

enum class MicrophoneChoice
{
	// Never turned on in this stream
	Off,
	Muted,
	On,
};

// Who has the microphone in a stream while party voice runs on this computer.
//
// With Party the stream's microphone stays silent, and the mute button changes only what the user gets back when
// the voice chat ends. With Game it is on, and the button mutes and unmutes it as ever.
//
// Every call takes what the microphone does now and returns whether it has to be switched: on or off, or nothing.
class MicrophoneClaim
{
	public:
		// No channel when the voice chat ended. When that came by itself, somebody may still talk to the party: the
		// stream's microphone then doesn't come on, and one that the game has already stays as it is
		std::optional<bool> Claim(std::optional<VoiceChannel> channel, MicrophoneChoice now, bool by_itself = false);
		// The mute button, on the screen or on a controller. Pressed() comes after the switch
		std::optional<bool> Press(MicrophoneChoice now);
		void Pressed(MicrophoneChoice now);
		// The stream can take the microphone from now on, and the settings say whether it starts with it
		std::optional<bool> Start(bool with_microphone, MicrophoneChoice now);

		std::optional<VoiceChannel> Channel() const { return channel; }
		// What the user gets back when the voice chat ends
		MicrophoneChoice Own(MicrophoneChoice now) const { return channel ? own : now; }

	private:
		static std::optional<bool> Switch(bool on, MicrophoneChoice now);

		std::optional<VoiceChannel> channel;
		MicrophoneChoice own = MicrophoneChoice::Off;
		// The party's end by itself came before the stream could start with the microphone
		bool stays_off = false;
};

#endif // CHIAKI_MICROPHONECLAIM_H
