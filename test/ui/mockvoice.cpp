// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "mockvoice.h"

#include <mutex>

using namespace libchiaking::party;

struct MockVoice::Party
{
	std::mutex mutex;
	VoiceChatListener *listener = nullptr;
	VoiceChatStatus status;

	void Tell(const std::function<void(VoiceChatStatus &)> &change)
	{
		const std::lock_guard lock(mutex);
		change(status);
		if(listener)
			listener->on_status(status);
	}
};

namespace
{
	class Connection final : public VoiceConnection
	{
		public:
			explicit Connection(std::shared_ptr<MockVoice::Party> party) : party(std::move(party)) {}
			~Connection() override
			{
				const std::lock_guard lock(party->mutex);
				party->listener = nullptr;
			}
			void Leave() override { party->Tell([](auto &status) { status.stage = VoiceChatStage::left; }); }
			void SetMuted(bool muted) override { party->Tell([muted](auto &status) { status.microphone_muted = muted; }); }
			void SetMemberMuted(uint64_t member, bool muted) override
			{
				party->Tell([member, muted](auto &status) {
					for(auto &one : status.members)
						if(one.account_id == member)
							one.muted_by_you = muted;
				});
			}
			void SendMicrophone(std::span<const int16_t, VoiceAudio::frame_samples>) override {}

		private:
			std::shared_ptr<MockVoice::Party> party;
	};

	class Silence final : public VoiceSound
	{
		public:
			void Start(VoiceAudio::Recorded) override {}
			void Stop() override {}
			void Play(std::span<const int16_t>) override {}
	};

	PartyVoiceChat::SignedIn SignedIn(const std::shared_ptr<MockVoice::Party> &party)
	{
		return [party] {
			return PartyVoiceChat::Account{"sample", [party](const std::string &id) -> PartyVisits::Open {
				return [party, id](VoiceChatListener &listener) -> PartyVisits::Opened {
					{
						const std::lock_guard lock(party->mutex);
						party->listener = &listener;
						party->status = {};
						party->status.party_id = id.empty() ? "new-party" : id;
					}
					return std::make_unique<Connection>(party);
				};
			}};
		};
	}

	PartyInvites::Account Friends(bool fail)
	{
		return {[fail](const auto &) -> std::optional<QVariantList> {
			if(fail)
				return std::nullopt;
			QVariantList friends;
			for(int i = 1; i <= 12; i++)
				friends.append(QVariantMap{{"id", QString::number(i)}, {"name", QStringLiteral("friend_%1").arg(i)}, {"avatar", i == 1 ? "qrc:/icons/chiaking.svg#face" : ""},
					{"online", i <= 3}, {"playing", i == 1 ? "Sample Game" : ""}});
			return friends;
		}, [](const auto &, const auto &, const auto &) { return true; }};
	}
}

MockVoice::MockVoice()
	: party(std::make_shared<Party>()),
	voice(std::make_shared<Silence>(), SignedIn(party), [](std::function<void(bool)> answer) { answer(true); }),
	invites([fail = friends_fail] { return Friends(*fail); })
{
}

void MockVoice::Say(VoiceChatStage stage, int members, bool long_names)
{
	party->Tell([&](VoiceChatStatus &status) {
		status.stage = stage;
		status.members = {{.account_id = 1, .online_id = "sample_player", .you = true, .heard = true}};
		for(int i = 0; i < members; i++)
			status.members.push_back({.account_id = uint64_t(100 + i), .online_id = long_names ? std::string(60, 'W') : "member_" + std::to_string(i + 1),
				.heard = true, .talking = i == 0, .muted = i == 1, .muted_you = i == 2});
	});
}

void MockVoice::Fail(VoiceChatProblem problem)
{
	party->Tell([&](VoiceChatStatus &status) {
		status.stage = VoiceChatStage::failed;
		status.problem = problem;
	});
}
