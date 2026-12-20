// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_PARTYVISITS_H
#define CHIAKI_PARTYVISITS_H

#include "partyvoicemachine.h"
#include "voiceaudio.h"

#include <libchiaking/detail/party/voice_chat.hpp>

#include <QObject>

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

// A voice chat of the core, so that tests can have one without PlayStation. Destroying it leaves the party and
// waits for that, as the core's own does
class VoiceConnection
{
	public:
		virtual ~VoiceConnection() = default;
		virtual void Leave() = 0;
		virtual void SetMuted(bool muted) = 0;
		virtual void SetMemberMuted(uint64_t member, bool muted) = 0;
		virtual void SendMicrophone(std::span<const int16_t, VoiceAudio::frame_samples> samples) = 0;
};

// The sound of a visit, which tests replace as well
class VoiceSound
{
	public:
		virtual ~VoiceSound() = default;
		virtual void Start(VoiceAudio::Recorded recorded) = 0;
		virtual void Stop() = 0;
		virtual void Play(std::span<const int16_t> samples) = 0;
};

// Goes to the voice chats of parties, one after the other. Everything that can take long, such as leaving, happens
// on a thread of the visit, and what comes of it is told on the thread of this object.
class PartyVisits : public QObject
{
	Q_OBJECT

	public:
		using Status = libchiaking::party::VoiceChatStatus;
		using Opened = libchiaking::Expected<std::unique_ptr<VoiceConnection>, libchiaking::party::VoiceJoinRefusal>;
		// Called on the thread of the visit, and owns all that the visit needs, such as the user
		using Open = std::function<Opened(libchiaking::party::VoiceChatListener &listener)>;

		explicit PartyVisits(std::shared_ptr<VoiceSound> sound, QObject *parent = nullptr);
		// Leaves and waits for it
		~PartyVisits();

		// Only once the visit before was asked to leave, whose end it waits for
		void Start(uint64_t visit, Open open);
		void Leave();
		// Also before the visit has got through, which then starts with it
		void SetMuted(bool muted);
		void SetMemberMuted(uint64_t member, bool muted);
		// Whether a visit still uses the core
		bool Busy() const { return running > 0; }
		// Leaves, and returns once nothing uses the core any more. A party that hasn't said so this long after it was
		// asked to leave is let go of without
		static constexpr std::chrono::milliseconds patience{2000};
		void Finish(std::chrono::milliseconds patience = PartyVisits::patience);
		// The same without waiting here: Idle() says when
		void FinishSoon(std::chrono::milliseconds patience = PartyVisits::patience);

	signals:
		void Reported(quint64 visit, const libchiaking::party::VoiceChatStatus &status);
		void Ended(quint64 visit, std::optional<VoiceProblem> problem);
		// Nothing uses the core any more
		void Idle();

	private:
		struct Visit;

		void Run(const std::shared_ptr<Visit> &visit, const std::shared_ptr<Visit> &before, Open open);

		std::shared_ptr<VoiceSound> sound;
		std::shared_ptr<Visit> current;
		// With those before that still leave
		std::vector<std::weak_ptr<Visit>> all;
		int running = 0;
};

VoiceProblem ProblemOf(libchiaking::party::VoiceChatProblem problem);
VoiceProblem ProblemOf(libchiaking::party::VoiceJoinRefusal refusal);

#endif // CHIAKI_PARTYVISITS_H
