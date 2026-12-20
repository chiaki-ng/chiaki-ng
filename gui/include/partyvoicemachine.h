// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_PARTYVOICEMACHINE_H
#define CHIAKI_PARTYVOICEMACHINE_H

#include <libchiaking/detail/party/voice_chat.hpp>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

enum class VoiceProblem
{
	Unavailable,
	SignedOut,
	MicrophoneDenied,
	JoinRefused,
	StartRefused,
	PartyUnreadable,
	BridgeRefused,
	ConnectionFailed,
	ConnectionLost,
	Timeout,
	PartyEnded,
	Removed,
	LeaveIncomplete,
};

// Where the user's microphone goes while a voice chat runs on this computer
enum class VoiceChannel
{
	Party,
	Game,
};

// What becomes of a stream's microphone once the voice chat is over
enum class AfterVoice
{
	// As the user had it before
	Restore,
	// As it is now
	Stay,
	// Off until the user turns it on, as somebody may still talk to the party or was muted there
	Mute,
};

// One party voice chat after another: asking for the microphone, joining, being in it, leaving and how it ended.
//
// Everything that comes back later carries the number of the visit it belongs to, so that news of one that was
// given up changes nothing. Handle() returns what its owner has to do.
class PartyVoiceMachine
{
	public:
		using Status = libchiaking::party::VoiceChatStatus;

		enum class Phase
		{
			Off,
			AskingPermission,
			Joining,
			Live,
			Leaving,
			Ended,
		};

		struct Party
		{
			enum class Kind
			{
				Existing,
				New,
				// The one that was started last, in the same session
				Rejoin,
			};
			Kind kind = Kind::New;
			// Empty for a new one
			std::string id;
			bool operator==(const Party &) const = default;
		};

		struct Command
		{
			enum class Kind
			{
				AskPermission,
				// party is empty to start a new one
				Start,
				Stop,
				SetMuted,
				SetMemberMuted,
			};
			Kind kind;
			uint64_t visit = 0;
			std::string party;
			uint64_t member = 0;
			bool muted = false;
			bool operator==(const Command &) const = default;
		};
		using Commands = std::vector<Command>;

		Commands Join(uint64_t visit, const std::string &party);
		Commands StartParty(uint64_t visit);
		// Nothing happens when no party was started
		Commands Rejoin(uint64_t visit);
		Commands Permission(uint64_t visit, bool granted);
		Commands Report(uint64_t visit, const Status &status);
		Commands End(uint64_t visit, std::optional<VoiceProblem> problem);
		// asked is false when it isn't the user who wants that
		Commands Leave(bool asked = true);
		// Flips what was asked for last, or what was reported when nothing is on its way
		Commands ToggleMute();
		Commands ToggleMemberMute(uint64_t member);
		Commands Choose(VoiceChannel channel);
		// Forgets how the last one ended
		void Dismiss();

		Phase GetPhase() const { return phase; }
		// The visit that has the voice chat, or 0
		uint64_t Visit() const { return Busy() ? visit : 0; }
		bool Busy() const { return phase != Phase::Off && phase != Phase::Ended; }
		// Joining or in it, which is when it has the microphone
		bool Running() const { return phase == Phase::Joining || phase == Phase::Live; }
		const Status &GetStatus() const { return status; }
		// It ends or ended, and nobody here asked for that: lost, removed, the party ended or it failed
		bool EndsByItself() const { return was_running && !asked_to_leave && (phase == Phase::Leaving || phase == Phase::Ended); }
		std::optional<VoiceProblem> Problem() const { return phase == Phase::Ended ? problem : std::nullopt; }
		// Of the running visit or of the one that ended last
		const Party &GetParty() const { return party; }
		// Empty while a new party isn't made yet
		std::string PartyId() const;
		// The party the user started last, which can be joined again
		const std::string &StartedParty() const { return started_party; }
		VoiceChannel Channel() const { return channel; }
		// What the stream's microphone follows, or nothing when no voice chat has the microphone
		std::optional<VoiceChannel> StreamChannel() const;
		// Whether this computer leaves once a console joined that party
		bool HandsOver(const std::string &party) const { return Running() && !party.empty() && PartyId() == party; }
		// The user's own mute: what was reported, or what is kept for the party while the game has the microphone.
		// A mute counts from the moment it was asked for, as nothing goes out from then on
		bool MicrophoneMuted() const;

	private:
		Commands Ask(uint64_t visit, Party party);
		Commands HoldForGame();
		Commands SetMuted(bool muted);

		Phase phase = Phase::Off;
		uint64_t visit = 0;
		Party party;
		Status status;
		std::optional<VoiceProblem> problem;
		std::string started_party;
		bool was_running = false;
		bool asked_to_leave = false;
		VoiceChannel channel = VoiceChannel::Party;
		// Kept for the party while the game has the microphone
		bool party_muted = false;
		// Asked for and not reported yet
		std::optional<bool> asked_muted;
		std::map<uint64_t, bool> asked_members;
};

#endif // CHIAKI_PARTYVOICEMACHINE_H
