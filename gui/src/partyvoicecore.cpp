// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "partyvoicecore.h"
#include "controllermanager.h"
#include "corelibrary.h"
#include "settings.h"
#ifdef Q_OS_MACOS
#include "macMicPermission.h"
#endif

#include <libchiaking/chiaki_ng.hpp>
#include <libchiaking/consoles.hpp>
#include <libchiaking/detail/consoles/session_sharing.hpp>
#include <libchiaking/party.hpp>

#include <QCoreApplication>

#include <mutex>
#include <utility>

using namespace libchiaking;

namespace
{
	class CoreConnection final : public VoiceConnection
	{
		public:
			CoreConnection(std::shared_ptr<users::PsUser> user, std::unique_ptr<party::VoiceChat> chat)
				: user(std::move(user)),
				chat(std::move(chat)) {}
			void Leave() override { chat->leave(); }
			void SetMuted(bool muted) override { chat->set_microphone_muted(muted); }
			void SetMemberMuted(uint64_t member, bool muted) override { chat->set_member_muted(member, muted); }
			void SendMicrophone(std::span<const int16_t, VoiceAudio::frame_samples> samples) override
			{
				static_assert(VoiceAudio::frame_samples == party::VoiceChat::samples_per_frame && VoiceAudio::rate == party::VoiceChat::sample_rate);
				static_cast<void>(chat->send_microphone(samples));
			}

		private:
			// The chat uses it until it has left
			std::shared_ptr<users::PsUser> user;
			std::unique_ptr<party::VoiceChat> chat;
	};

	class ComputerSound final : public VoiceSound
	{
		public:
			explicit ComputerSound(std::shared_ptr<SharedSound> shared) : audio(std::move(shared)) {}
			void Start(VoiceAudio::Recorded recorded) override
			{
				VoiceAudio::Options chosen;
				{
					const std::lock_guard lock(mutex);
					chosen = options;
				}
				audio.Start(chosen, std::move(recorded));
			}
			void Stop() override { audio.Stop(); }
			void Play(std::span<const int16_t> samples) override { audio.Play(samples); }
			void Choose(const VoiceAudio::Options &chosen)
			{
				const std::lock_guard lock(mutex);
				options = chosen;
			}

			VoiceAudio audio;

		private:
			std::mutex mutex;
			VoiceAudio::Options options;
	};

	void AskForMicrophone(std::function<void(bool)> answer)
	{
#ifdef Q_OS_MACOS
		// The answer comes on any thread
		macMicPermission([](Authorization authorization, void *user) {
			auto *answer = static_cast<std::function<void(bool)> *>(user);
			QMetaObject::invokeMethod(qApp, [answer, authorization] {
				const std::unique_ptr<std::function<void(bool)>> called(answer);
				(*called)(authorization == AUTHORIZED);
			}, Qt::QueuedConnection);
		}, new std::function<void(bool)>(std::move(answer)));
#else
		// Other systems ask by themselves, or let an app find no microphone
		answer(true);
#endif
	}
}

std::unique_ptr<PartyVoiceChat> MakePartyVoice(std::function<CoreLibrary *()> core, std::function<Settings *()> settings, std::shared_ptr<SharedSound> shared)
{
	auto sound = std::make_shared<ComputerSound>(std::move(shared));
	auto signed_in = [core = std::move(core), settings = std::move(settings), sound]() -> std::optional<PartyVoiceChat::Account> {
		CoreLibrary *library = core();
		library->ReloadSignIn();
		const auto user = library->PsnAppUser();
		if(!user)
			return std::nullopt;
		return PartyVoiceChat::Account{settings()->GetPsnAccountId(), [library, user, sound, settings](const std::string &id) -> PartyVisits::Open {
			const Settings *current = settings();
			VoiceAudio::Options options;
			options.output = current->GetAudioOutDevice();
			options.input = current->GetAudioInDevice();
#if CHIAKI_GUI_ENABLE_SPEEX
			options.noise_suppress_db = current->GetNoiseSuppressLevel();
			options.echo_suppress_db = current->GetEchoSuppressLevel();
#endif
			sound->Choose(options);
			const party::VoiceChatOptions how{.bridge_only = current->GetPartyVoiceHidesAddress()};
			return [library, user, id, how](party::VoiceChatListener &listener) -> PartyVisits::Opened {
				auto &voice = library->Chiaki().party_voice();
				auto chat = id.empty() ? voice.start_party(*user, listener, how) : voice.join(*user, id, listener, how);
				if(!chat)
					return unexpected(chat.error());
				return std::make_unique<CoreConnection>(user, std::move(chat.value()));
			};
		}};
	};
	auto made = std::make_unique<PartyVoiceChat>(sound, std::move(signed_in), AskForMicrophone);
	QObject::connect(&sound->audio, &VoiceAudio::MicrophoneFound, made.get(), &PartyVoiceChat::SetHasMicrophone);
	const auto *devices = ControllerManager::GetInstance();
	QObject::connect(devices, &ControllerManager::AudioDeviceRemoved, &sound->audio, &VoiceAudio::DeviceRemoved);
	QObject::connect(devices, &ControllerManager::AudioOutputDeviceAdded, &sound->audio, &VoiceAudio::DevicesAdded);
	QObject::connect(devices, &ControllerManager::AudioInputDeviceAdded, &sound->audio, &VoiceAudio::DevicesAdded);
	return made;
}
