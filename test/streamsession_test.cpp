// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "corelibrary.h"
#include "partyvoice.h"
#include "partyvoicestream.h"
#include "playerbuttons.h"
#include "settings.h"
#include "streamsession.h"
#include "virtualpad.h"

#include <libchiaking/testing/play/scripted_link.hpp>

#include <QDateTime>
#include <QDir>
#include <QSemaphore>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QKeyEvent>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QTest>

#include <array>
#include <mutex>
#include <span>
#include <thread>

#include <SDL3/SDL.h>

#include <array>
#include <thread>

#include <QLoggingCategory>

Q_LOGGING_CATEGORY(chiakiGui, "chiaki.gui", QtInfoMsg)

namespace media = libchiaking::media;
namespace play = libchiaking::play;
namespace controllers = libchiaking::controllers;
using libchiaking::AccountId;
using play::testing::ScriptedLink;

namespace
{
	constexpr int wait_ms = 5000;
	constexpr quint64 account = 7;

	media::VideoFrame Frame(std::uint16_t index, bool profile_header = false)
	{
		media::VideoFrame::Facts facts;
		facts.bytes.resize(128, std::byte{0x42});
		facts.frame_index = index;
		facts.profile_header = profile_header;
		return media::VideoFrame{std::move(facts)};
	}

	media::StreamDescription Description()
	{
		media::StreamDescription description;
		description.audio.channels = 2;
		description.audio.bits = 16;
		description.audio.rate = 48000;
		description.audio.frame_size = 480;
		description.audio.streams = 1;
		description.audio.coupled_streams = 1;
		description.audio.mapping = {0, 1};
		description.profiles.push_back({1280, 720, std::vector<std::byte>(16, std::byte{0x42})});
		return description;
	}

	// What StreamView.qml does on the session's signals, taken from the file itself
	QByteArray SessionHandlers()
	{
		QFile file(STREAM_VIEW);
		if(!file.open(QIODevice::ReadOnly))
			return {};
		const QByteArray source = file.readAll();
		QByteArrayList blocks;
		for(qsizetype at = 0; (at = source.indexOf("Connections {", at)) >= 0;)
		{
			qsizetype end = source.indexOf('{', at);
			int depth = 0;
			do
			{
				depth += source[end] == '{' ? 1 : source[end] == '}' ? -1 : 0;
				end++;
			} while(depth && end < source.size());
			const QByteArray block = source.mid(at, end - at);
			if(block.contains("target: Chiaki.session"))
				blocks << QByteArray(block).replace("Chiaki.", "chiaki.");
			at = end;
		}
		return blocks.join(",\n");
	}

	// One session on a scripted link, as the backend would run it
	// The app's own voice chat with a party that exists nowhere, without any sound
	struct Voice
	{
		using Stage = libchiaking::party::VoiceChatStage;
		struct World
		{
			std::mutex mutex;
			libchiaking::party::VoiceChatListener *listener = nullptr;
			bool muted = false;
			void Say(Stage stage, std::optional<libchiaking::party::VoiceChatProblem> problem = {})
			{
				const std::lock_guard lock(mutex);
				libchiaking::party::VoiceChatStatus status;
				status.stage = stage;
				status.party_id = "p-1";
				status.problem = problem;
				status.microphone_muted = muted;
				if(listener)
					listener->on_status(status);
			}
		};
		struct Connection final : VoiceConnection
		{
			explicit Connection(World &world) : world(world) {}
			~Connection() override
			{
				const std::lock_guard lock(world.mutex);
				world.listener = nullptr;
			}
			void Leave() override { world.Say(Stage::left); }
			void SetMuted(bool muted) override
			{
				{
					const std::lock_guard lock(world.mutex);
					world.muted = muted;
				}
				world.Say(Stage::live);
			}
			void SetMemberMuted(uint64_t, bool) override {}
			void SendMicrophone(std::span<const int16_t, VoiceAudio::frame_samples>) override {}
			World &world;
		};
		struct Silence final : VoiceSound
		{
			void Start(VoiceAudio::Recorded) override {}
			void Stop() override {}
			void Play(std::span<const int16_t>) override {}
		};

		World world;
		PartyVoiceChat chat{std::make_shared<Silence>(), [this] {
			return PartyVoiceChat::Account{"a", [this](const std::string &) -> PartyVisits::Open {
				return [this](libchiaking::party::VoiceChatListener &listener) -> PartyVisits::Opened {
					const std::lock_guard lock(world.mutex);
					world.listener = &listener;
					world.muted = false;
					return std::make_unique<Connection>(world);
				};
			}};
		}, [](std::function<void(bool)> answer) { answer(true); }};

		void GoLive()
		{
			chat.join("p-1");
			QTRY_VERIFY([this] { const std::lock_guard lock(world.mutex); return world.listener != nullptr; }());
			world.Say(Stage::live);
			QTRY_COMPARE(chat.Phase(), "live");
		}
		void Lose()
		{
			world.Say(Stage::failed, libchiaking::party::VoiceChatProblem::connection_lost);
			QTRY_COMPARE(chat.Phase(), "ended");
		}
	};

	struct Fixture
	{
		QTemporaryDir directory;
		std::optional<Settings> settings;
		std::optional<CoreLibrary> core;
		std::optional<ScriptedLink> link;
		StreamSessionConnectInfo info;

		Fixture()
		{
			QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
			settings.emplace(QString());
			core.emplace(&*settings, nullptr, directory.path());
			link.emplace(core->Platform().threading(), core->Platform().clock());
			const auto user = core->Chiaki().users().add_home_user(AccountId{account}, "tester");
			info = StreamSessionConnectInfo(&*settings, CHIAKI_TARGET_PS5_1, "192.168.1.20", "Test",
				QByteArray(16, 'a'), QByteArray(16, 'b'), QString(), QString(), false, false, false, false);
			info.core = &*core;
			info.log_file = QString();
			info.hw_decoder = QString();
			// The one codec every FFmpeg build can decode
			info.video_profile.codec = CHIAKI_CODEC_H264;
			info.starter = [this, user = *user](media::MediaSink &sink, play::SessionEvents &events, const play::Preferences &preferences) {
				return core->Chiaki().play().start_scripted(user, play::Where::home, *link, preferences, sink, events);
			};
		}
	};
}

static bool Here(std::initializer_list<const VirtualPad *> pads)
{
	const auto here = ControllerManager::GetInstance()->GetAvailableControllers();
	return std::ranges::all_of(pads, [&here](const VirtualPad *pad) { return here.contains(pad->Id()); });
}

class StreamSessionTest : public QObject
{
	Q_OBJECT

	private:
		static controllers::ControllerState Last(Fixture &f, uint8_t seat)
		{
			const auto samples = f.link->controller_samples(*controllers::SeatNumber::create(seat));
			return samples.empty() ? controllers::ControllerState{} : samples.back();
		}

		// Someone takes a seat of a PS5 with this controller, and the console confirms them
		static bool Join(Fixture &f, StreamSession &session, int seat, int device, const QString &account)
		{
			StreamPlayers *players = session.GetPlayers();
			const auto state = [&] { return players->GetSeats()[seat].toMap()["state"].toString(); };
			if(!QTest::qWaitFor([&] { return players->IsAvailable(); }, wait_ms))
				return false;
			const size_t asked = f.link->seat_requests().size();
			players->chooseController(seat, device);
			players->chooseAccount(seat, account);
			if(!QTest::qWaitFor([&] { return f.link->seat_requests().size() >= asked + 2; }, wait_ms))
				return false;
			f.link->then([number = *controllers::SeatNumber::create(static_cast<uint8_t>(seat))](ScriptedLink &link) { link.feed_back({number, controllers::SeatConfirmed{{0xff, 0, 0}}}); });
			return QTest::qWaitFor([&] { return state() == "ready"; }, wait_ms);
		}

		static bool Holds(StreamSession &session, const VirtualPad &pad) { return session.controllers[pad.Id()]->GetState().state().buttons != 0; }

		// All at the same time
		static bool Tap(StreamSession &session, std::initializer_list<VirtualPad *> pads, int button)
		{
			for(const bool down : {true, false})
			{
				for(VirtualPad *pad : pads)
					pad->SetButton(button, down);
				if(!QTest::qWaitFor([&] { return std::ranges::all_of(pads, [&](VirtualPad *pad) { return Holds(session, *pad) == down; }); }, wait_ms))
					return false;
			}
			return true;
		}

		// How often the game got it from player one
		static int Presses(Fixture &f, uint32_t button)
		{
			int count = 0;
			bool down = false;
			for(const auto &sample : f.link->controller_samples(controllers::SeatNumber::first()))
			{
				const bool now = sample.buttons & button;
				count += now && !down;
				down = now;
			}
			return count;
		}

	private slots:
		void initTestCase()
		{
			QSettings::setDefaultFormat(QSettings::IniFormat);
			QStandardPaths::setTestModeEnabled(true);
			VirtualPad::KeepRealOnesOut();
			QVERIFY(SDL_Init(SDL_INIT_AUDIO));
		}

		void cleanupTestCase()
		{
			// Session logs go here, as the app has no way to put them elsewhere
			QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).removeRecursively();
		}

		void ConnectsAndEndsWhenTheConsoleQuits()
		{
			Fixture f;
			f.link->then([](ScriptedLink &link) { link.connect(); });
			f.link->then([](ScriptedLink &link) { link.quit(play::ConsoleQuit{play::ConsoleQuit::Reason::console_in_use, "busy"}); });
			{
				StreamSession session(f.info);
				QSignalSpy quit(&session, &StreamSession::SessionQuit);
				session.Start();

				QVERIFY(quit.wait(wait_ms));
				QCOMPARE(quit[0][0].value<ChiakiQuitReason>(), CHIAKI_QUIT_REASON_SESSION_REQUEST_RP_IN_USE);
				QCOMPARE(quit[0][1].toString(), QString("busy"));
				QVERIFY(session.GetFailureText().contains("already using"));
			}
		}

		void TakesMediaAndFeedbackWithoutBlockingAndStops()
		{
			Fixture f;
			f.link->then([](ScriptedLink &link) {
				link.connect();
				link.describe(Description());
			});
			f.link->then([](ScriptedLink &link) {
				for(std::uint16_t i = 0; i < 200; i++)
					link.show(Frame(i));
				link.lose_video();
				link.feed_back({controllers::SeatNumber::first(), controllers::Rumble{10, 20}});
				link.feed_back({controllers::SeatNumber::first(), controllers::HapticIntensity{controllers::FeedbackIntensity::weak}});
				link.block_picture(true);
			});
			{
				StreamSession session(f.info);
				QSignalSpy connected(&session, &StreamSession::ConnectedChanged);
				QSignalSpy gap(&session, &StreamSession::FecFailure);
				QSignalSpy blocked(&session, &StreamSession::CantDisplayChanged);
				QSignalSpy intensity(&session, &StreamSession::DualSenseIntensityChanged);
				QSignalSpy quit(&session, &StreamSession::SessionQuit);
				session.Start();

				QVERIFY(connected.wait(wait_ms));
				QVERIFY(session.GetConnected());
				QTRY_VERIFY_WITH_TIMEOUT(gap.size() > 0 && blocked.size() > 0 && intensity.size() > 0, wait_ms);
				QCOMPARE(intensity[0][0].toUInt(), 0x03u);

				session.Stop();
				QVERIFY(quit.wait(wait_ms));
				QCOMPARE(quit[0][0].value<ChiakiQuitReason>(), CHIAKI_QUIT_REASON_STOPPED);
				QVERIFY(!session.GetConnected());
			}
		}

		void HapticsAndRumbleReachAControllerWithoutHaptics()
		{
			struct Motors { std::atomic<uint16_t> left = 0, right = 0, most_left = 0; } motors;
			SDL_VirtualJoystickDesc desc;
			SDL_INIT_INTERFACE(&desc);
			desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
			desc.vendor_id = 0x045e;
			desc.product_id = 0x028e;
			desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
			desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
			desc.name = "Pretend controller";
			desc.userdata = &motors;
			desc.Rumble = [](void *userdata, Uint16 left, Uint16 right) {
				auto *motors = static_cast<Motors *>(userdata);
				motors->left = left;
				motors->most_left = std::max(motors->most_left.load(), left);
				motors->right = right;
				return true;
			};
			auto *manager = ControllerManager::GetInstance();
			const auto id = SDL_AttachVirtualJoystick(&desc);
			QVERIFY2(id, SDL_GetError());
			QTRY_VERIFY(manager->GetAvailableControllers().contains(static_cast<int>(id)));

			Fixture f;
			f.info.enable_dualsense = true;
			f.info.rumble_haptics_intensity = RumbleHapticsIntensity::Normal;
			f.link->then([](ScriptedLink &link) {
				link.connect();
				link.feed_back({controllers::SeatNumber::first(), controllers::Rumble{0, 200}});
				std::array<int16_t, 64> haptics = {};
				for(size_t i = 0; i < haptics.size(); i += 2)
					haptics[i] = i % 4 ? 16000 : -16000;
				for(int piece = 0; piece < 2; piece++)
					link.feed_back({controllers::SeatNumber::first(), controllers::HapticAudio{std::as_bytes(std::span(haptics))}});
			});
			{
				StreamSession session(f.info);
				session.Start();
				QTRY_VERIFY_WITH_TIMEOUT(motors.most_left > 1000 && motors.right == 51400, wait_ms);
				QTRY_COMPARE(motors.left.load(), uint16_t(0));
				QCOMPARE(motors.right.load(), uint16_t(51400));
				// The motors stop at once, without waiting for the session to end
				session.Stop();
				QCOMPARE(motors.right.load(), uint16_t(0));
				QTest::qWait(100);
				QCOMPARE(motors.right.load(), uint16_t(0));
			}
			SDL_DetachVirtualJoystick(id);
		}

		void BluetoothHapticsStepAsideForRumble()
		{
			// The modes, the last waveform report and the motors of a DualSense on a patched SDL
			struct Pad { std::mutex mutex; std::vector<uint8_t> modes; std::vector<uint8_t> report; int motors = 0; } pad;
			SDL_VirtualJoystickDesc desc;
			SDL_INIT_INTERFACE(&desc);
			desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
			desc.vendor_id = 0x054c;
			desc.product_id = 0x0ce6;
			desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
			desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
			desc.name = "Pretend DualSense";
			desc.userdata = &pad;
			desc.SendEffect = [](void *userdata, const void *data, int size) {
				auto *pad = static_cast<Pad *>(userdata);
				const auto *bytes = static_cast<const uint8_t *>(data);
				std::lock_guard lock(pad->mutex);
				const auto command = DualSenseWave::Command(0);
				if(size == static_cast<int>(command.size()) && !memcmp(data, command.data(), 4))
					pad->modes.push_back(bytes[4]);
				else if(size == static_cast<int>(std::tuple_size_v<DualSenseWave::Report>))
					pad->report.assign(bytes, bytes + size);
				else if(size > 4)
					pad->motors = bytes[2] | bytes[3];
				return true;
			};
			auto *manager = ControllerManager::GetInstance();
			const auto id = SDL_AttachVirtualJoystick(&desc);
			QVERIFY2(id, SDL_GetError());
			QTRY_VERIFY(manager->GetAvailableControllers().contains(static_cast<int>(id)));
			const auto modes = [&] { std::lock_guard lock(pad.mutex); return pad.modes; };
			const auto motors = [&] { std::lock_guard lock(pad.mutex); return pad.motors; };
			// A sample of the last report
			const auto sample = [&] { std::lock_guard lock(pad.mutex); return pad.report.empty() ? 0 : int(int8_t(pad.report[12])); };
			std::atomic<int> step = 0;
			const auto wait_for = [&step](int wanted) { while(step.load() < wanted) std::this_thread::sleep_for(std::chrono::milliseconds(5)); };

			Fixture f;
			f.info.enable_dualsense = true;
			f.info.haptic_override = 1.0f;
			const auto play_haptics = [](ScriptedLink &link) {
				std::array<int16_t, 64> haptics;
				haptics.fill(20000);
				for(int piece = 0; piece < 8; piece++)
					link.feed_back({controllers::SeatNumber::first(), controllers::HapticAudio{std::as_bytes(std::span(haptics))}});
			};
			f.link->then([&](ScriptedLink &link) {
				link.connect();
				wait_for(1);
				play_haptics(link);
				wait_for(2);
				link.feed_back({controllers::SeatNumber::first(), controllers::HapticIntensity{controllers::FeedbackIntensity::medium}});
				play_haptics(link);
				wait_for(3);
				link.feed_back({controllers::SeatNumber::first(), controllers::Rumble{100, 100}});
				wait_for(4);
				link.feed_back({controllers::SeatNumber::first(), controllers::Rumble{0, 0}});
			});
			{
				StreamSession session(f.info);
				session.Start();
				// Asked whether it can, then told to
				QTRY_COMPARE_WITH_TIMEOUT(modes(), (std::vector<uint8_t>{0, 1}), wait_ms);
				step = 1;
				QTRY_COMPARE_WITH_TIMEOUT(sample(), 20000 / 256, wait_ms);
				step = 2;
				// The console's weaker setting makes the same haptics weaker
				QTRY_COMPARE_WITH_TIMEOUT(sample(), 10000 / 256, wait_ms);
				step = 3;
				QTRY_COMPARE_WITH_TIMEOUT(modes(), (std::vector<uint8_t>{0, 1, 2}), wait_ms);
				QTRY_VERIFY_WITH_TIMEOUT(motors() != 0, wait_ms);
				step = 4;
				QTRY_COMPARE_WITH_TIMEOUT(modes(), (std::vector<uint8_t>{0, 1, 2, 0, 1}), wait_ms);
				QCOMPARE(motors(), 0);
				session.Stop();
				QCOMPARE(modes(), (std::vector<uint8_t>{0, 1, 2, 0, 1, 2}));
			}
			SDL_DetachVirtualJoystick(id);
		}

		void DeletingARunningSessionEndsIt()
		{
			// What quitting the app while streaming does
			Fixture f;
			f.link->then([](ScriptedLink &link) { link.connect(); });
			{
				StreamSession session(f.info);
				QSignalSpy connected(&session, &StreamSession::ConnectedChanged);
				session.Start();
				QVERIFY(connected.wait(wait_ms));
			}
		}

		void InputReachesTheConsole()
		{
			Fixture f;
			f.link->then([](ScriptedLink &link) { link.connect(); });
			{
				StreamSession session(f.info);
				QSignalSpy connected(&session, &StreamSession::ConnectedChanged);
				session.Start();
				QVERIFY(connected.wait(wait_ms));

				session.BlockInput(true);
				session.BlockInput(false);
				QTRY_VERIFY_WITH_TIMEOUT(!f.link->controller_samples(controllers::SeatNumber::first()).empty(), wait_ms);
			}
		}

		void ReconnectingFollowsTheSetting()
		{
			Fixture f;
			QVERIFY(f.info.reconnect_after_drop);
			std::atomic<bool> reconnects = false;
			f.link->then([](ScriptedLink &link) { link.connect(); });
			f.info.starter = [&reconnects, starter = f.info.starter](media::MediaSink &sink, play::SessionEvents &events, const play::Preferences &preferences) {
				reconnects = preferences.reconnect_after_drop;
				events.on_connection_waiting(true);
				return starter(sink, events, preferences);
			};
			{
				StreamSession session(f.info);
				QStringList notices;
				connect(&session, &StreamSession::ConnectionNoticeChanged, this, [&] { notices.append(session.GetConnectionNotice()); });
				QSignalSpy connected(&session, &StreamSession::ConnectedChanged);
				session.Start();
				QVERIFY(connected.wait(wait_ms));
				QVERIFY(reconnects);
				// Shown while nothing arrives and gone once the stream plays
				QTRY_COMPARE_WITH_TIMEOUT(notices.size(), 2, wait_ms);
				QVERIFY(!notices[0].isEmpty());
				QVERIFY(notices[1].isEmpty());
				QTRY_VERIFY_WITH_TIMEOUT(!session.GetConnectionDetails().isEmpty(), wait_ms);
			}
		}

		void StreamingAgainSaysThisAppJustLeft()
		{
			for(const bool just_left : {false, true})
			{
				Fixture f;
				std::optional<play::ConsoleHandover> handover;
				f.info.starter = [&handover, start = f.info.starter](media::MediaSink &sink, play::SessionEvents &events, const play::Preferences &preferences) {
					handover = preferences.handover;
					return start(sink, events, preferences);
				};
				f.info.just_left = just_left;
				f.link->then([](ScriptedLink &link) { link.connect(); });
				{
					StreamSession session(f.info);
					session.Start();
					QTRY_VERIFY_WITH_TIMEOUT(session.WasConnected(), wait_ms);
				}
				QVERIFY(handover == (just_left ? play::ConsoleHandover::just_left : play::ConsoleHandover::fresh));
			}
		}

		void OnlyStreamsFromOutsideUseTheRemoteSettings()
		{
			Fixture f;
			QVERIFY(!f.info.remote);
			const StreamSessionConnectInfo away(&*f.settings, CHIAKI_TARGET_PS5_1, "203.0.113.9", "Test", {}, {}, {}, {}, false, false, false, false);
			QVERIFY(away.remote);
			const StreamSessionConnectInfo internet(&*f.settings, CHIAKI_TARGET_PS5_1, "192.168.1.20", "Test", {}, {}, {}, "an id", false, false, false, false);
			QVERIFY(internet.remote);
		}

		void TheStatisticsNameWhatTheConsoleGranted()
		{
			Fixture f;
			f.link->then([](ScriptedLink &link) {
				link.connect();
				auto description = Description();
				description.picture = media::GrantedPicture{.codec = media::VideoCodec::h265, .width = 1920, .height = 1080, .max_fps = 60, .bitrate_kbps = 30000};
				link.describe(description);
			});
			{
				StreamSession session(f.info);
				session.Start();
				const auto value = [&](const QString &name) {
					for(const QVariant &row : session.GetConnectionDetails())
						if(row.toMap()["name"] == name)
							return row.toMap()["value"].toString();
					return QString();
				};
				QTRY_COMPARE_WITH_TIMEOUT(value("stream"), QString("1920×1080, 60 fps, HEVC"), wait_ms);
				QCOMPARE(value("bitrate limit"), QString("30.0 Mbps"));
				QVERIFY(!value("audio buffer").isEmpty());
				QTRY_VERIFY_WITH_TIMEOUT(session.GetHistory().Samples().size() >= 2, wait_ms);
				QCOMPARE(session.GetPacketLossWarning(), -1.0);
			}
		}

		void TheStartIsShownStepByStep()
		{
			Fixture f;
			f.link->then([](ScriptedLink &link) {
				link.progress(play::ConnectStep::requesting_session);
				link.progress(play::ConnectStep::opening_control);
				link.progress(play::ConnectStep::starting_stream);
				link.connect();
			});
			{
				StreamSession session(f.info);
				QStringList steps;
				QList<int> stages;
				connect(&session, &StreamSession::ConnectStepChanged, this, [&] {
					steps.append(session.GetConnectStep());
					stages.append(session.GetConnectStage());
				});
				QSignalSpy connected(&session, &StreamSession::ConnectedChanged);
				session.Start();
				QVERIFY(connected.wait(wait_ms));
				QVERIFY(steps.contains("Requesting the session"));
				QVERIFY(steps.contains("Starting the stream"));
				QVERIFY(std::ranges::is_sorted(stages));
				QCOMPARE(stages.last(), 3);
				QVERIFY(session.WasConnected());
			}
		}

		void TheConsoleIsAskedToRestBeforeTheStreamCloses()
		{
			Fixture f;
			f.link->then([](ScriptedLink &link) { link.connect(); });
			{
				StreamSession session(f.info);
				QSignalSpy connected(&session, &StreamSession::ConnectedChanged);
				QSignalSpy quit(&session, &StreamSession::SessionQuit);
				QSignalSpy refused(&session, &StreamSession::RestRefused);
				session.Start();
				QVERIFY(connected.wait(wait_ms));

				// The connection has to stay open a moment for the request to get through
				QElapsedTimer open;
				open.start();
				session.GoToBed();
				session.Stop();
				QVERIFY(quit.wait(wait_ms));
				QVERIFY2(open.elapsed() >= 300, qPrintable(QString::number(open.elapsed())));
				QCOMPARE(quit[0][0].value<ChiakiQuitReason>(), CHIAKI_QUIT_REASON_STOPPED);
				QCOMPARE(f.link->count("rest"), size_t(1));
				QCOMPARE(refused.size(), 0);
			}
		}

		void ARefusedRestRequestIsReported()
		{
			Fixture f;
			QSemaphore reached, go;
			f.link->then([](ScriptedLink &link) { link.connect(); });
			f.link->then([&](ScriptedLink &) {
				reached.release();
				go.acquire();
			});
			{
				StreamSession session(f.info);
				QSignalSpy refused(&session, &StreamSession::RestRefused);
				QSignalSpy quit(&session, &StreamSession::SessionQuit);
				session.Start();
				QVERIFY(reached.tryAcquire(1, wait_ms));
				// The computer is going to sleep first, so it's too late to ask
				session.StopForSleep(false);
				session.GoToBed();
				go.release();
				QVERIFY(quit.wait(wait_ms));
				QCOMPARE(refused.size(), 1);
			}
		}

		void TheSessionEndsBeforeTheComputerSleeps()
		{
			for(const bool rest : {true, false})
			{
				Fixture f;
				f.link->then([](ScriptedLink &link) { link.connect(); });
				{
					StreamSession session(f.info);
					QSignalSpy connected(&session, &StreamSession::ConnectedChanged);
					QSignalSpy refused(&session, &StreamSession::RestRefused);
					QSignalSpy quit(&session, &StreamSession::SessionQuit);
					session.Start();
					QVERIFY(connected.wait(wait_ms));
					session.StopForSleep(rest);
					QVERIFY(quit.wait(wait_ms));
					QCOMPARE(f.link->count("rest"), size_t(rest));
					QCOMPARE(f.link->count("stop_for_sleep"), size_t(1));
					QCOMPARE(refused.size(), 0);
				}
			}
		}

		void OneHeldKeyKeepsItsStickWhenTheOppositeOneIsLetGo()
		{
			Fixture f;
			f.info.keyboard_controller_enabled = true;
			f.link->then([](ScriptedLink &link) { link.connect(); });
			const auto keys = f.info.key_map;
			const auto left = keys.key(static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_DOWN));
			const auto right = keys.key(static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_UP));
			{
				StreamSession session(f.info);
				QSignalSpy connected(&session, &StreamSession::ConnectedChanged);
				session.Start();
				QVERIFY(connected.wait(wait_ms));
				const auto press = [&](Qt::Key key, bool down) {
					QKeyEvent event(down ? QEvent::KeyPress : QEvent::KeyRelease, key, Qt::NoModifier);
					session.HandleKeyboardEvent(&event);
				};
				const auto stick = [&] {
					const auto samples = f.link->controller_samples(controllers::SeatNumber::first());
					return samples.empty() ? 0 : int(samples.back().left_x);
				};
				press(left, true);
				QTRY_COMPARE_WITH_TIMEOUT(stick(), -0x7fff, wait_ms);
				press(right, true);
				QTRY_COMPARE_WITH_TIMEOUT(stick(), 0x7fff, wait_ms);
				press(right, false);
				QTRY_COMPARE_WITH_TIMEOUT(stick(), -0x7fff, wait_ms);
				press(left, false);
				QTRY_COMPARE_WITH_TIMEOUT(stick(), 0, wait_ms);
			}
		}

		void AMouseButtonPressesTheButtonChosenForIt()
		{
			Fixture f;
			f.info.mouse_touch_enabled = true;
			f.info.mouse_map = {{Settings::MouseButtonIndex(Qt::RightButton), int(CHIAKI_CONTROLLER_BUTTON_CROSS)}};
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			QSignalSpy connected(&session, &StreamSession::ConnectedChanged);
			session.Start();
			QVERIFY(connected.wait(wait_ms));
			const auto click = [&](Qt::MouseButton button, bool down) {
				QMouseEvent event(down ? QEvent::MouseButtonPress : QEvent::MouseButtonRelease, QPointF(10, 10), QPointF(10, 10),
					button, down ? button : Qt::NoButton, Qt::NoModifier);
				down ? session.HandleMousePressEvent(&event) : session.HandleMouseReleaseEvent(&event);
			};
			const auto pressed = [&] {
				const auto samples = f.link->controller_samples(controllers::SeatNumber::first());
				return samples.empty() ? 0u : unsigned(samples.back().buttons);
			};
			// The right button presses Cross, not the touchpad
			click(Qt::RightButton, true);
			QTRY_COMPARE_WITH_TIMEOUT(pressed(), unsigned(CHIAKI_CONTROLLER_BUTTON_CROSS), wait_ms);
			click(Qt::RightButton, false);
			QTRY_COMPARE_WITH_TIMEOUT(pressed(), 0u, wait_ms);
			// Held by a key as well, it stays pressed until both let go
			const Qt::Key cross_key = f.info.key_map.key(int(CHIAKI_CONTROLLER_BUTTON_CROSS));
			QVERIFY(cross_key);
			session.keyboard_controller_enabled = true;
			const auto key = [&](bool down) {
				QKeyEvent event(down ? QEvent::KeyPress : QEvent::KeyRelease, cross_key, Qt::NoModifier);
				session.HandleKeyboardEvent(&event);
			};
			key(true);
			click(Qt::RightButton, true);
			click(Qt::RightButton, false);
			QTest::qWait(100);
			QCOMPARE(pressed(), unsigned(CHIAKI_CONTROLLER_BUTTON_CROSS));
			key(false);
			QTRY_COMPARE_WITH_TIMEOUT(pressed(), 0u, wait_ms);
			QVERIFY(session.PressesWithMouse(Qt::RightButton));
			QVERIFY(!session.PressesWithMouse(Qt::LeftButton));
			// The middle button, which has nothing chosen, still clicks the touchpad
			click(Qt::MiddleButton, true);
			QTRY_COMPARE_WITH_TIMEOUT(pressed(), unsigned(CHIAKI_CONTROLLER_BUTTON_TOUCHPAD), wait_ms);
			click(Qt::MiddleButton, false);
			QTRY_COMPARE_WITH_TIMEOUT(pressed(), 0u, wait_ms);
		}

		void TypedKeysAreLetGoOfWhenInputIsBlocked()
		{
			Fixture f;
			f.link->then([](ScriptedLink &link) { link.connect(); });
			f.info.keyboard_types = true;
			{
				StreamSession session(f.info);
				QSignalSpy connected(&session, &StreamSession::ConnectedChanged);
				session.Start();
				QVERIFY(connected.wait(wait_ms));

				// The A key as each system numbers it
#if defined(Q_OS_MACOS)
				QKeyEvent press(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, 0, 0, 0);
#else
				QKeyEvent press(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, 30 + (QSysInfo::kernelType() == "winnt" ? 0 : 8), 0, 0);
#endif
				session.HandleKeyboardEvent(&press);
				QTRY_COMPARE_WITH_TIMEOUT(f.link->count("keyboard"), size_t(1), wait_ms);
				session.BlockInput(true);
				QTRY_COMPARE_WITH_TIMEOUT(f.link->count("keyboard"), size_t(2), wait_ms);
				session.ReleaseTypedKeys();
			}
		}

		void AStickHeldByAKeyIsLetGoOfWithTheFocus()
		{
			Fixture f;
			f.info.keyboard_controller_enabled = true;
			f.link->then([](ScriptedLink &link) { link.connect(); });
			const auto right = f.info.key_map.key(static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_UP));
			{
				StreamSession session(f.info);
				QSignalSpy connected(&session, &StreamSession::ConnectedChanged);
				session.Start();
				QVERIFY(connected.wait(wait_ms));
				const auto stick = [&] {
					const auto samples = f.link->controller_samples(controllers::SeatNumber::first());
					return samples.empty() ? 0 : int(samples.back().left_x);
				};
				QKeyEvent event(QEvent::KeyPress, right, Qt::NoModifier);
				session.HandleKeyboardEvent(&event);
				QTRY_COMPARE_WITH_TIMEOUT(stick(), 0x7fff, wait_ms);
				// The release goes to the window that has the focus by then
				session.ReleaseKeys();
				QTRY_COMPARE_WITH_TIMEOUT(stick(), 0, wait_ms);
			}
		}

		// Touchpad click only holds back every touch but a click's, the screen's too
		void ClickOnlySendsTheScreensTouchesOnlyOnAClick()
		{
			Fixture f;
			f.info.mouse_touch_enabled = true;
			f.info.drop_touches_unless_clicked = true;
			f.link->then([](ScriptedLink &link) { link.connect(); });
			const std::unique_ptr<QPointingDevice> screen(QTest::createTouchDevice());
			StreamSession session(f.info);
			QSignalSpy connected(&session, &StreamSession::ConnectedChanged);
			session.Start();
			QVERIFY(connected.wait(wait_ms));
			const auto touch = [&](QEventPoint::State state, QPointF at) {
				const QEventPoint point(1, state, at, at);
				QTouchEvent event(state == QEventPoint::Pressed ? QEvent::TouchBegin : state == QEventPoint::Released ? QEvent::TouchEnd : QEvent::TouchUpdate, screen.get(), Qt::NoModifier, {point});
				session.HandleTouchEvent(&event, 100, 100);
			};
			touch(QEventPoint::Pressed, {50, 50});
			QVERIFY(session.touch_state.state().touches[0].id >= 0);
			QTest::qWait(100);
			QVERIFY(Last(f, 0).touches[0].id < 0);
			touch(QEventPoint::Released, {50, 50});

			// A tap is a click, which says where it was
			QTest::qWait(250);
			touch(QEventPoint::Pressed, {20, 50});
			touch(QEventPoint::Released, {20, 50});
			QTRY_VERIFY_WITH_TIMEOUT(Last(f, 0).buttons & CHIAKI_CONTROLLER_BUTTON_TOUCHPAD, wait_ms);
			QVERIFY(Last(f, 0).touches[0].id >= 0);
			QTRY_VERIFY_WITH_TIMEOUT(!(Last(f, 0).buttons & CHIAKI_CONTROLLER_BUTTON_TOUCHPAD), wait_ms);

			session.SetDropTouchesUnlessClicked(false);
			touch(QEventPoint::Pressed, {50, 50});
			QTRY_VERIFY_WITH_TIMEOUT(Last(f, 0).touches[0].id >= 0, wait_ms);
		}

		// As in the macOS app: a tap clicks for a moment, a long press holds the click, and a finger that moves only touches
		void TheScreenTapsHoldsAndDrags()
		{
			Fixture f;
			f.link->then([](ScriptedLink &link) { link.connect(); });
			const std::unique_ptr<QPointingDevice> screen(QTest::createTouchDevice());
			StreamSession session(f.info);
			QSignalSpy connected(&session, &StreamSession::ConnectedChanged);
			session.Start();
			QVERIFY(connected.wait(wait_ms));
			const auto touch = [&](QEventPoint::State state, QPointF at, int id = 1) {
				const QEventPoint point(id, state, at, at);
				QTouchEvent event(state == QEventPoint::Pressed ? QEvent::TouchBegin : state == QEventPoint::Released ? QEvent::TouchEnd : QEvent::TouchUpdate, screen.get(), Qt::NoModifier, {point});
				session.HandleTouchEvent(&event, 1000, 1000);
			};
			const auto clicked = [&] { return bool(session.touch_state.state().buttons & CHIAKI_CONTROLLER_BUTTON_TOUCHPAD); };

			// A tap: the finger stays down while the click lasts
			touch(QEventPoint::Pressed, {500, 500});
			QVERIFY(!clicked());
			touch(QEventPoint::Released, {500, 500});
			QVERIFY(clicked());
			QVERIFY(session.touch_state.state().touches[0].id >= 0);
			QTRY_VERIFY(!clicked());
			QVERIFY(session.touch_state.state().touches[0].id < 0);

			// A long press holds the click, also once it moves, until it lifts
			touch(QEventPoint::Pressed, {500, 500});
			QTRY_VERIFY_WITH_TIMEOUT(clicked(), 1000);
			touch(QEventPoint::Updated, {800, 500});
			QVERIFY(clicked());
			touch(QEventPoint::Released, {800, 500});
			QVERIFY(!clicked());

			// A finger that moves first only touches
			touch(QEventPoint::Pressed, {500, 500});
			touch(QEventPoint::Updated, {600, 500});
			QTest::qWait(StreamSession::tap_hold_ms + 100);
			QVERIFY(!clicked());
			touch(QEventPoint::Released, {600, 500});
			QVERIFY(!clicked());

			// Two fingers are never a tap
			touch(QEventPoint::Pressed, {500, 500});
			touch(QEventPoint::Pressed, {300, 300}, 2);
			touch(QEventPoint::Released, {500, 500});
			QVERIFY(!clicked());
			touch(QEventPoint::Released, {300, 300}, 2);

			// Off, the screen only touches
			session.SetTouchpadTapClicks(TapClicks::Off);
			touch(QEventPoint::Pressed, {500, 500});
			touch(QEventPoint::Released, {500, 500});
			QVERIFY(!clicked());
			QVERIFY(session.touch_state.state().touches[0].id < 0);
		}

		// Automatic: the screen clicks only while player one's controller can't, so a resting finger doesn't click
		void ScreenTapsClickOnlyWithoutAControllerThatClicks()
		{
			Fixture f;
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			QSignalSpy connected(&session, &StreamSession::ConnectedChanged);
			session.Start();
			QVERIFY(connected.wait(wait_ms));
			QVERIFY(session.ScreenTapsClick());
			// Its Back is the touchpad
			VirtualPad xbox(0x045e, 0x0b13);
			if(!xbox.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY_WITH_TIMEOUT(session.Plays(xbox.Id()), wait_ms);
			QVERIFY(!session.ScreenTapsClick());
			session.SetTouchpadTapClicks(TapClicks::Always);
			QVERIFY(session.ScreenTapsClick());
		}

		// What closed a menu is kept from the console until it's let go, and only that: one that never reads
		// released can't keep everything else from it
		void OnlyWhatWasHeldIsKeptBackAfterAMenu()
		{
			Fixture f;
			f.info.key_map = {{Qt::Key_Z, CHIAKI_CONTROLLER_BUTTON_CROSS}, {Qt::Key_Up, static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y_UP)}};
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			QSignalSpy connected(&session, &StreamSession::ConnectedChanged);
			session.Start();
			QVERIFY(connected.wait(wait_ms));
			session.BlockInput(true);
			// Stuck down, as a click whose release went elsewhere
			session.touch_state.state().buttons = CHIAKI_CONTROLLER_BUTTON_TOUCHPAD;
			session.touch_state.state().l2 = 0xff;
			session.BlockInput(false);
			QCOMPARE(int(session.input_block), 2);
			QTRY_COMPARE_WITH_TIMEOUT(Last(f, 0).buttons, 0u, wait_ms);

			QKeyEvent down(QEvent::KeyPress, Qt::Key_Z, Qt::NoModifier), up(QEvent::KeyRelease, Qt::Key_Z, Qt::NoModifier);
			QKeyEvent stick(QEvent::KeyPress, Qt::Key_Up, Qt::NoModifier);
			session.HandleKeyboardEvent(&down);
			session.HandleKeyboardEvent(&stick);
			// Each key sends a state of its own: the cross can arrive before the stick does
			QTRY_VERIFY_WITH_TIMEOUT(Last(f, 0).buttons == CHIAKI_CONTROLLER_BUTTON_CROSS && Last(f, 0).left_y < 0, wait_ms);
			QCOMPARE(Last(f, 0).l2, uint8_t(0));
			session.HandleKeyboardEvent(&up);
			QTRY_COMPARE_WITH_TIMEOUT(Last(f, 0).buttons, 0u, wait_ms);
			QCOMPARE(int(session.input_block), 2);

			// Once let go, pressing it again goes through
			session.touch_state.state().buttons = 0;
			session.touch_state.state().l2 = 0;
			session.SendFeedbackState();
			QCOMPARE(int(session.input_block), 0);
			session.touch_state.state().buttons = CHIAKI_CONTROLLER_BUTTON_TOUCHPAD;
			session.SendFeedbackState();
			QTRY_COMPARE_WITH_TIMEOUT(Last(f, 0).buttons, uint32_t(CHIAKI_CONTROLLER_BUTTON_TOUCHPAD), wait_ms);
			session.touch_state.state().buttons = 0;
			session.SendFeedbackState();
		}

		// A finger lifted over a menu isn't seen, nor is a mouse button let go of there
		void FingersAreLetGoOfWhenInputIsBlocked()
		{
			Fixture f;
			f.info.mouse_touch_enabled = true;
			f.link->then([](ScriptedLink &link) { link.connect(); });
			const std::unique_ptr<QPointingDevice> screen(QTest::createTouchDevice());
			StreamSession session(f.info);
			QSignalSpy connected(&session, &StreamSession::ConnectedChanged);
			session.Start();
			QVERIFY(connected.wait(wait_ms));
			const auto touch = [&](QEventPoint::State state, QPointF at) {
				const QEventPoint point(1, state, at, at);
				QTouchEvent event(state == QEventPoint::Pressed ? QEvent::TouchBegin : QEvent::TouchUpdate, screen.get(), Qt::NoModifier, {point});
				session.HandleTouchEvent(&event, 100, 100);
			};
			// Held still it is a press of the touchpad, which would keep everything blocked
			touch(QEventPoint::Pressed, {50, 50});
			QTRY_VERIFY(session.touch_state.state().buttons);
			session.BlockInput(true);
			QVERIFY(session.touch_tracker.isEmpty());
			QCOMPARE(session.touch_state.state().buttons, 0u);
			session.BlockInput(false);
			QCOMPARE(int(session.input_block), 0);

			touch(QEventPoint::Pressed, {50, 50});
			QCOMPARE(session.touch_tracker.size(), 1);
			session.ReleaseTouches();
			QVERIFY(session.touch_tracker.isEmpty());

			const auto drag = [&](QPointF at) {
				QMouseEvent event(QEvent::MouseMove, at, at, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
				session.HandleMouseMoveEvent(&event, 100, 100);
			};
			drag({40, 40});
			QVERIFY(session.mouse_touch_id >= 0);
			session.BlockInput(true);
			QVERIFY(session.mouse_touch_id < 0);
			session.BlockInput(false);
			drag({50, 50});
			QVERIFY(session.mouse_touch_id >= 0);
			session.ReleaseKeys();
			QVERIFY(session.mouse_touch_id < 0);
		}

		void SoundStartsWithTheFirstDeviceWhenThereWasNone()
		{
			Fixture f;
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			QSignalSpy connected(&session, &StreamSession::ConnectedChanged);
			session.Start();
			QVERIFY(connected.wait(wait_ms));
			// No device takes this rate
			session.InitAudio(2, 0);
			QVERIFY(!session.audio_out.IsOpen());
			session.audio_out_options.spec.freq = 48000;
			SDL_Event event = {};
			event.type = SDL_EVENT_AUDIO_DEVICE_ADDED;
			SDL_PushEvent(&event);
			QTRY_VERIFY_WITH_TIMEOUT(session.audio_out.IsOpen(), wait_ms);
			QVERIFY(!session.audio_out_ring_buf.isEmpty());
		}

		// A finger or a drag that leaves the window stays at the touchpad's edge
		void TouchesStayOnTheTouchpad()
		{
			Fixture f;
			f.info.mouse_touch_enabled = true;
			f.link->then([](ScriptedLink &link) { link.connect(); });
			const std::unique_ptr<QPointingDevice> screen(QTest::createTouchDevice());
			StreamSession session(f.info);
			QSignalSpy connected(&session, &StreamSession::ConnectedChanged);
			session.Start();
			QVERIFY(connected.wait(wait_ms));
			const auto drag = [&](QPointF at) {
				QMouseEvent event(QEvent::MouseMove, at, at, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
				session.HandleMouseMoveEvent(&event, 100, 100);
				const auto touch = session.keyboard_state.state().touches[0];
				return QPoint(touch.x, touch.y);
			};
			const QPoint corner = drag({100, 100});
			QVERIFY(corner.x() > 0 && corner.y() > 0);
			QCOMPARE(drag({250, 300}), corner);
			QCOMPARE(drag({-50, -50}), QPoint(0, 0));

			const QPointF outside(250, 300);
			QTouchEvent event(QEvent::TouchBegin, screen.get(), Qt::NoModifier, {QEventPoint(1, QEventPoint::Pressed, outside, outside)});
			session.HandleTouchEvent(&event, 100, 100);
			const auto touch = session.touch_state.state().touches[0];
			QCOMPARE(QPoint(touch.x, touch.y), corner);
		}

		// The silent driver's one device stands in for the one chosen in the settings
		void ADeviceThatLeavesIsReplacedAndComesBack()
		{
			Fixture f;
			const QString speaker = AudioDevice::Names(false).value(0), mic = AudioDevice::Names(true).value(0);
			QVERIFY(!speaker.isEmpty() && !mic.isEmpty());
			f.info.audio_out_device = speaker;
			f.info.audio_in_device = mic;
			f.link->then([](ScriptedLink &link) {
				link.connect();
				link.describe(Description());
			});
			StreamSession session(f.info);
			session.Start();
			QTRY_VERIFY_WITH_TIMEOUT(session.audio_out.IsOpen(), wait_ms);
			QCOMPARE(session.audio_out_options.name, speaker);
			session.InitMic(2, 48000);
			QVERIFY(session.audio_in.IsOpen());

			const auto gone = [](const AudioDevice &device) {
				SDL_Event event = {};
				event.type = SDL_EVENT_AUDIO_DEVICE_REMOVED;
				event.adevice.which = SDL_GetAudioStreamDevice(device.stream);
				SDL_PushEvent(&event);
			};
			const auto came = [](bool recording) {
				SDL_Event event = {};
				event.type = SDL_EVENT_AUDIO_DEVICE_ADDED;
				event.adevice.recording = recording;
				SDL_PushEvent(&event);
			};
			// Still listed, so it is another name that is missing from here on
			session.audio_out_options.name = session.audio_out_device_name = "Unplugged speaker";
			session.audio_in_device_name = "Unplugged microphone";
			gone(session.audio_out);
			gone(session.audio_in);
			QTRY_COMPARE(session.audio_out_options.name, QString());
			QVERIFY(session.audio_out.IsOpen());
			QTRY_COMPARE(session.audio_in_options.name, QString());
			QVERIFY(session.audio_in.IsOpen());

			// Another one is none of its business
			came(false);
			came(true);
			QTest::qWait(50);
			QCOMPARE(session.audio_out_options.name, QString());
			QCOMPARE(session.audio_in_options.name, QString());
			session.audio_out_device_name = speaker;
			session.audio_in_device_name = mic;
			came(false);
			came(true);
			QTRY_COMPARE(session.audio_out_options.name, speaker);
			QTRY_COMPARE(session.audio_in_options.name, mic);
			QVERIFY(session.audio_out.IsOpen() && session.audio_in.IsOpen());
		}

		void ADualSenseThatLeavesKeepsTheHapticsOfAnother()
		{
			Fixture f;
			ControllerManager *manager = ControllerManager::GetInstance();
			auto stays = std::make_unique<VirtualPad>(0x054c, 0x0ce6);
			auto leaves = std::make_unique<VirtualPad>(0x054c, 0x0df2);
			if(!stays->IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(manager->GetAvailableControllers().contains(stays->Id()) && manager->GetAvailableControllers().contains(leaves->Id()));
			manager->SetDualSenseIntensity(0x33);
			StreamSession session(f.info);
			// The last session's
			QCOMPARE(int(manager->GetDualSenseIntensity()), 0);
			QCOMPARE(session.controllers.size(), 2);
			AudioDevice::Options options;
			options.spec = {SDL_AUDIO_S16, 2, 48000};
			QVERIFY(session.haptics_output.Open(options));
			session.haptics_name = "DualSense Wireless Controller";
			session.StopWaveform();
			leaves.reset();
			QTRY_COMPARE(session.controllers.size(), 1);
			QVERIFY(session.haptics_output.IsOpen());

			// This time the one that leaves had them, and the other may open its own
			leaves = std::make_unique<VirtualPad>(0x054c, 0x0df2);
			QTRY_COMPARE(session.controllers.size(), 2);
			stays.reset();
			QTRY_COMPARE(session.controllers.size(), 1);
			QCoreApplication::processEvents();
			const auto tried = session.haptics_retry_generation;
			SDL_Event event = {};
			event.type = SDL_EVENT_AUDIO_DEVICE_REMOVED;
			event.adevice.which = SDL_GetAudioStreamDevice(session.haptics_output.stream);
			SDL_PushEvent(&event);
			QTRY_VERIFY(!session.haptics_output.IsOpen());
			QVERIFY(session.haptics_retry_generation > tried + 1);

			// Without any left there is nothing to play them
			QVERIFY(session.haptics_output.Open(options));
			leaves.reset();
			QTRY_VERIFY(!session.haptics_output.IsOpen());
		}

		void ATimeLimitIsExplainedWithoutBeingAnError()
		{
			using Reason = play::ConsoleQuit::Reason;
			for(const Reason reason : {Reason::time_limit_reached, Reason::trial_ended, Reason::stopped})
			{
				Fixture f;
				f.link->then([](ScriptedLink &link) { link.connect(); });
				f.link->then([reason](ScriptedLink &link) { link.quit(play::ConsoleQuit{reason}); });
				{
					StreamSession session(f.info);
					QSignalSpy quit(&session, &StreamSession::SessionQuit);
					session.Start();
					QVERIFY(quit.wait(wait_ms));
					QVERIFY(!chiaki_quit_reason_is_error(quit[0][0].value<ChiakiQuitReason>()));
					QCOMPARE(session.GetFailureText().isEmpty(), reason == Reason::stopped);
				}
			}
		}

		void ASessionThatNeverStartedStillEndsOnce()
		{
			for(const bool sleep : {false, true})
			{
				Fixture f;
				StreamSession session(f.info);
				QSignalSpy quit(&session, &StreamSession::SessionQuit);
				if(sleep)
					session.StopForSleep(true);
				else
					session.Stop();
				session.Stop();
				session.Start();
				QTRY_COMPARE_WITH_TIMEOUT(quit.size(), 1, wait_ms);
				QTest::qWait(100);
				QCOMPARE(quit.size(), 1);
				QCOMPARE(quit[0][0].value<ChiakiQuitReason>(), CHIAKI_QUIT_REASON_STOPPED);
			}
		}

		void SleepingWhileConnectingCancelsTheStart()
		{
			Fixture f;
			QSemaphore started;
			f.link->then([&](ScriptedLink &) { started.release(); });
			{
				StreamSession session(f.info);
				QSignalSpy quit(&session, &StreamSession::SessionQuit);
				session.Start();
				QVERIFY(started.tryAcquire(1, wait_ms));
				session.StopForSleep(true);
				QVERIFY(quit.wait(wait_ms));
				QCOMPARE(f.link->count("rest"), size_t(0));
				QCOMPARE(f.link->count("stop_for_sleep"), size_t(0));
			}
		}

		void ARefusedMicrophoneCanBeTriedAgain()
		{
			Fixture f;
			f.link->then([](ScriptedLink &link) {
				link.connect();
				link.describe(Description());
			});
			{
				StreamSession session(f.info);
				QSignalSpy connected(&session, &StreamSession::ConnectedChanged);
				session.Start();
				QVERIFY(connected.wait(wait_ms));
				const auto unmute = [&] {
#ifdef Q_OS_MACOS
					// As if the system had allowed it, without asking it
					session.mic_asking = true;
					MacMicRequestCb(AUTHORIZED, NewMacMicRequest(&session));
					QCoreApplication::processEvents();
#else
					session.SetMuted(false);
#endif
				};
				// Refused until the console has described its sound. Not in a QTRY, which would ask twice.
				for(int i = 0; i < wait_ms / 10 && session.GetMuted(); i++)
				{
					QTest::qWait(10);
					unmute();
				}
				QVERIFY(!session.GetMuted());
				QVERIFY(session.GetMicProblem().isEmpty());
				// The core only remembers the last few requests and counts older ones as refused
				for(int i = 0; i < 64; i++)
					static_cast<void>(f.core->Chiaki().play().live()->microphone().connect());
				QSignalSpy muted(&session, &StreamSession::MutedChanged);
				QTRY_VERIFY_WITH_TIMEOUT(!session.GetMicProblem().isEmpty(), wait_ms);
				QVERIFY(session.GetMuted());
				QCOMPARE(muted.size(), 1);

				const size_t asked = f.link->count("microphone_connect");
				session.SetMuted(false);
				QVERIFY(!session.GetMuted());
				QTRY_VERIFY_WITH_TIMEOUT(f.link->count("microphone_connect") > asked, wait_ms);
				QVERIFY(session.GetMicProblem().isEmpty());
			}
		}

#ifdef Q_OS_MACOS
		void TheMicrophoneAnswerCanComeAfterTheStream()
		{
			Fixture f;
			std::optional<StreamSession> session;
			session.emplace(f.info);
			void *request = NewMacMicRequest(&*session);
			session.reset();
			// The next stream, in the same place, must not get the answer meant for the last
			session.emplace(f.info);
			std::thread answer(MacMicRequestCb, DENIED, request);
			answer.join();
			QCoreApplication::processEvents();
			QVERIFY(session->GetMicProblem().isEmpty());

			MacMicRequestCb(DENIED, NewMacMicRequest(&*session));
			QTRY_VERIFY_WITH_TIMEOUT(!session->GetMicProblem().isEmpty(), wait_ms);
		}
#endif

#ifdef Q_OS_MACOS
		void AskingTwiceForTheMicrophoneTurnsItOnOnce()
		{
			Fixture f;
			f.link->then([](ScriptedLink &link) {
				link.connect();
				link.describe(Description());
			});
			StreamSession session(f.info);
			session.Start();
			for(int i = 0; i < wait_ms / 10 && session.GetMuted(); i++)
			{
				QTest::qWait(10);
				session.mic_asking = true;
				MacMicRequestCb(AUTHORIZED, NewMacMicRequest(&session));
				MacMicRequestCb(AUTHORIZED, NewMacMicRequest(&session));
				QCoreApplication::processEvents();
			}
			QVERIFY(!session.GetMuted());
		}
#endif

		void TheConsolesKeyboardIsAnswered()
		{
			Fixture f;
			f.link->then([](ScriptedLink &link) {
				link.connect();
				link.open_keyboard("old");
			});
			{
				StreamSession session(f.info);
				QSignalSpy opened(&session, &StreamSession::consoleKeyboardOpened);
				session.Start();
				QVERIFY(opened.wait(wait_ms));
				QCOMPARE(opened[0][0].toString(), QString("old"));

				session.finishConsoleKeyboard("new", true);
				QTRY_COMPARE_WITH_TIMEOUT(f.link->count("keyboard_accept"), size_t(1), wait_ms);
				QCOMPARE(f.link->count("keyboard_text"), size_t(1));
			}
		}

		// A handler whose name matches no signal is only a warning, and then nothing happens
		void TheStreamScreensHandlersHearTheSession()
		{
			Fixture f;
			f.link->then([](ScriptedLink &link) {
				link.connect();
				link.open_keyboard("old");
			});
			{
				StreamSession session(f.info);
				QQmlEngine engine;
				QQmlComponent component(&engine);
				const QByteArray handlers = SessionHandlers();
				QVERIFY(handlers.contains("onConsoleKeyboardOpened"));
				QVERIFY(handlers.contains("onConnectedChanged"));
				// The app's own handlers, with what they reach for written down instead of shown
				component.setData("import QtQml\n"
					"QtObject {\n"
					"	id: screen\n"
					"	required property QtObject session\n"
					"	property string opened: consoleKeyboardDialog.initialText\n"
					"	property string typed: consoleKeyboardDialog.item.value\n"
					"	property alias closes: consoleKeyboardDialog.closes\n"
					"	property bool sessionLoading: true\n"
					"	property int micNotices: 0\n"
					"	property QtObject chiaki: QtObject { id: chiaki; property QtObject session: screen.session; property QtObject settings: QtObject { property int audioVideoDisabled: 2 } }\n"
					"	property QtObject menu: QtObject { id: menuController; function close() {} }\n"
					"	property QtObject timer: QtObject { id: micNoticeTimer; function restart() { screen.micNotices++ } }\n"
					"	property QtObject keyboard: QtObject {\n"
					"		id: consoleKeyboardDialog\n"
					"		property string initialText\n"
					"		property bool asking: false\n"
					"		property bool shown: false\n"
					"		property int closes: 0\n"
					"		property QtObject item: QtObject { property string value; property bool editing: false }\n"
					"		function open() { shown = true }\n"
					"		function close() { shown = false; closes++ }\n"
					"	}\n"
					"	property list<QtObject> handlers: [\n" + handlers + "\n	]\n"
					"}\n", QUrl());
				const std::unique_ptr<QObject> screen(component.createWithInitialProperties({{"session", QVariant::fromValue<QObject *>(&session)}}));
				QVERIFY2(screen, qPrintable(component.errorString()));
				session.Start();
				QTRY_COMPARE_WITH_TIMEOUT(screen->property("opened").toString(), QString("old"), wait_ms);
				QTRY_COMPARE_WITH_TIMEOUT(screen->property("sessionLoading").toBool(), false, wait_ms);
				emit session.consoleKeyboardTextChanged("older");
				QCOMPARE(screen->property("typed").toString(), QString("older"));
				emit session.consoleKeyboardClosed();
				QCOMPARE(screen->property("closes").toInt(), 1);
			}
		}

		void AskingForAKeyframeAndSendingThePinReachTheCore()
		{
			Fixture f;
			f.link->then([](ScriptedLink &link) {
				link.connect();
				link.ask_for_login_pin(false);
			});
			{
				StreamSession session(f.info);
				QSignalSpy pin(&session, &StreamSession::LoginPINRequested);
				session.Start();
				QVERIFY(pin.wait(wait_ms));
				QCOMPARE(pin[0][0].toBool(), false);

				session.SetLoginPIN("1234");
				QTRY_VERIFY_WITH_TIMEOUT(f.link->login_pin().view() == "1234", wait_ms);
				QVERIFY(session.RequestIDR());
				QTRY_VERIFY_WITH_TIMEOUT(f.link->keyframe_requests() > 0, wait_ms);
			}
		}

		void AHandheldThatLeavesStopsCounting()
		{
			using H = StreamSession::HandheldCount;
			const H handheld{true, false}, pad{false, false}, steam{false, true};
			QCOMPARE(StreamSession::HandheldHaptics(false, {}), 0);
			QVERIFY(StreamSession::HandheldHaptics(false, {handheld}) > 0);
			// Another controller takes the rumble over, and gives it back when it goes
			QVERIFY(StreamSession::HandheldHaptics(false, {handheld, pad}) < 1);
			QVERIFY(StreamSession::HandheldHaptics(false, {handheld}) > 0);
			// Steam's virtual pad is the handheld itself
			QVERIFY(StreamSession::HandheldHaptics(false, {handheld, steam}) > 0);
			// Once the handheld is gone, a pad that comes back doesn't play the handheld's rumble
			QVERIFY(StreamSession::HandheldHaptics(false, {pad}) < 1);
			QVERIFY(StreamSession::HandheldHaptics(false, {}) < 1);
			// A handheld whose halves show as two pads is still one handheld, which one other controller takes over from
			QVERIFY(StreamSession::HandheldHaptics(false, {handheld, handheld}) > 0);
			QVERIFY(StreamSession::HandheldHaptics(false, {handheld, handheld, pad}) < 1);
			// A native Steam Deck counts once, whatever SDL shows of it
			QVERIFY(StreamSession::HandheldHaptics(true, {}) > 0);
			QVERIFY(StreamSession::HandheldHaptics(true, {handheld}) > 0);
			QVERIFY(StreamSession::HandheldHaptics(true, {handheld, pad}) < 1);
		}

		void OnlyFourDigitsAreALoginPin()
		{
			QVERIFY(StreamSession::IsLoginPin("1234"));
			QVERIFY(StreamSession::IsLoginPin("0000"));
			QVERIFY(!StreamSession::IsLoginPin("7"));
			QVERIFY(!StreamSession::IsLoginPin(""));
			QVERIFY(!StreamSession::IsLoginPin("12345"));
			QVERIFY(!StreamSession::IsLoginPin("12a4"));
		}

		void APinThatIsntFourDigitsIsntSent()
		{
			Fixture f;
			f.link->then([](ScriptedLink &link) {
				link.connect();
				link.ask_for_login_pin(false);
			});
			{
				StreamSession session(f.info);
				QSignalSpy pin(&session, &StreamSession::LoginPINRequested);
				session.Start();
				QVERIFY(pin.wait(wait_ms));
				session.SetLoginPIN("7");
				// The console goes on waiting, so the right one can still be sent
				QTest::qWait(200);
				QVERIFY(f.link->login_pin().view().empty());
				session.SetLoginPIN("1234");
				QTRY_VERIFY_WITH_TIMEOUT(f.link->login_pin().view() == "1234", wait_ms);
			}
		}

		void AStartThatIsRefusedOverPsnIsReported()
		{
			Fixture f;
			// Only home sessions are retried, so this one has to end at the first refusal
			f.info.duid = QString(64, '0');
			f.info.starter = [](media::MediaSink &, play::SessionEvents &, const play::Preferences &) {
				return libchiaking::Expected<std::shared_ptr<play::Session>, play::StartRefusal>(
					libchiaking::unexpected(play::StartRefusal::console_unreachable(libchiaking::consoles::Unreachable::timed_out)));
			};
			{
				StreamSession session(f.info);
				QSignalSpy failed(&session, &StreamSession::PsnConnectFailed);
				QSignalSpy quit(&session, &StreamSession::SessionQuit);
				session.Start();

				QVERIFY(quit.wait(wait_ms));
				QCOMPARE(failed.size(), 1);
				QCOMPARE(failed[0][0].value<PsnFailure>(), PsnFailure::ConsoleUnreachable);
				// With its own reason, or nobody would be told
				QCOMPARE(quit[0][0].value<ChiakiQuitReason>(), CHIAKI_QUIT_REASON_CTRL_CONNECT_FAILED);
				QCOMPARE(quit[0][1].toString(), QString("The console could not be reached"));
				QVERIFY(session.GetFailureText().contains("over the internet"));
			}
		}

		void AudioFromTheConsoleIsDecoded()
		{
			Fixture f;
			auto encoder = media::MicrophoneEncoder::create();
			QVERIFY(encoder.has_value());
			const std::array<std::int16_t, media::MicrophoneEncoder::samples_per_frame * media::MicrophoneEncoder::channels> silence{};
			const auto packet = encoder->encode(silence);
			QVERIFY(packet.has_value());
			media::AudioUnit unit;
			unit.bytes.assign(packet->begin(), packet->end());
			f.link->then([unit](ScriptedLink &link) {
				link.connect();
				link.describe(Description());
				for(int i = 0; i < 20; i++)
					link.sound(unit);
				link.quit(play::ConsoleQuit{play::ConsoleQuit::Reason::stopped});
			});
			{
				StreamSession session(f.info);
				QSignalSpy quit(&session, &StreamSession::SessionQuit);
				session.Start();

				QVERIFY(quit.wait(wait_ms));
				// A decoder failure would be counted against the session rather than end it
				QCOMPARE(quit[0][0].value<ChiakiQuitReason>(), CHIAKI_QUIT_REASON_STOPPED);
			}
		}

		void AHostAddedToSettingsReachesTheCoreAndLeavesWithIt()
		{
			Fixture f;
			const uint8_t bytes[6] = {1, 2, 3, 4, 5, 6};
			const HostMAC mac(bytes);
			QVERIFY(!f.core->FindConsole(mac));

			f.settings->AddRegisteredHost(RegisteredHost(CHIAKI_TARGET_PS5_1, mac, "Den", QByteArray(16, 'a'), QByteArray(16, 'b'), 2, 0, QString(), QString()));
			QTRY_VERIFY_WITH_TIMEOUT(f.core->FindConsole(mac) != nullptr, wait_ms);
			const auto console = f.core->FindConsole(mac);
			QCOMPARE(CoreLibrary::MacOf(*console).ToString(), mac.ToString());
			QVERIFY(f.core->PlayerOf(*console) != nullptr);
			QCOMPARE(f.core->FindConsoleByKey(QByteArray(16, 'a')), console);

			f.settings->RemoveRegisteredHost(mac);
			QTRY_VERIFY_WITH_TIMEOUT(f.core->FindConsole(mac) == nullptr, wait_ms);
		}

		void KeysFromTheCommandLineGetAConsoleThatIsNeverSaved()
		{
			Fixture f;
			const auto console = f.core->ConsoleWithKeys(QByteArray(16, 'c'), QByteArray(16, 'd'), CHIAKI_TARGET_PS4_10, "Keys", "192.168.1.30");
			QVERIFY(console != nullptr);
			QVERIFY(console->generation() == libchiaking::consoles::Generation::ps4);
			QVERIFY(f.core->PlayerOf(*console) != nullptr);
			QVERIFY(f.settings->GetRegisteredHosts().isEmpty());

			// Something else changing the hosts must not take this console away
			const uint8_t bytes[6] = {6, 5, 4, 3, 2, 1};
			f.settings->AddRegisteredHost(RegisteredHost(CHIAKI_TARGET_PS5_1, HostMAC(bytes), "Den", QByteArray(16, 'a'), QByteArray(16, 'b'), 2, 0, QString(), QString()));
			QTRY_VERIFY_WITH_TIMEOUT(f.core->FindConsole(HostMAC(bytes)) != nullptr, wait_ms);
			QVERIFY(!console->is_forgotten());
		}

		void TheCoreFollowsTheLoginInSettings()
		{
			Fixture f;
			QVERIFY(f.core->PsnUser() == nullptr);

			f.settings->SignedIn({.id = 9, .token = "access", .token_expiry = QDateTime::currentDateTime().addSecs(3600).toString(f.settings->GetExpiryFormat()),
				.refresh_token = "refresh"});
			QTRY_VERIFY_WITH_TIMEOUT(f.core->PsnUser() != nullptr, wait_ms);
			QCOMPARE(f.core->PsnUser()->account_id().value(), 9u);

			f.settings->RemoveAccount(9);
			QTRY_VERIFY_WITH_TIMEOUT(f.core->PsnUser() == nullptr, wait_ms);
		}

		void KeysWithoutARemotePlayKeyCanStillWake()
		{
			// What `chiaki wakeup -r` gives the core
			Fixture f;
			QByteArray key("1a2b3c4d");
			key.append(8, '\0');
			const auto console = f.core->ConsoleWithKeys(key, QByteArray(16, '\x01'), CHIAKI_TARGET_PS5_1, QString(), "192.168.1.40");
			QVERIFY(console != nullptr);
			QVERIFY(f.core->PlayerOf(*console) != nullptr);
		}

		void AStoppedSessionIsNotStartedAgain()
		{
			Fixture f;
			int starts = 0;
			f.info.starter = [&starts](media::MediaSink &, play::SessionEvents &, const play::Preferences &) {
				starts++;
				return libchiaking::Expected<std::shared_ptr<play::Session>, play::StartRefusal>(libchiaking::unexpected(play::StartRefusal::busy()));
			};
			{
				StreamSession session(f.info);
				session.Stop();
				session.Start();
				QTest::qWait(200);
			}
			QCOMPARE(starts, 0);
		}

		// As in the macOS app, the touchpad button held moves a finger with the stick
		void TheStickTurnsTheConsoleAndTouchesWithTheTouchpadButton()
		{
			Fixture f;
			QCOMPARE(f.info.stick_gyro_mode, StickGyroMode::Automatic);
			QCOMPARE(f.info.stick_gyro_button, uint32_t(CHIAKI_CONTROLLER_BUTTON_R3));
			QCOMPARE(f.info.stick_touch_button, uint32_t(CHIAKI_CONTROLLER_BUTTON_TOUCHPAD));
		}

		void StoppingBetweenTwoAttemptsEndsTheSession()
		{
			Fixture f;
			std::atomic<int> starts = 0;
			f.info.starter = [&starts, start = f.info.starter](media::MediaSink &sink, play::SessionEvents &events, const play::Preferences &preferences) {
				starts++;
				return start(sink, events, preferences);
			};
			f.link->then([](ScriptedLink &link) { link.quit(play::ConsoleQuit{play::ConsoleQuit::Reason::console_in_use, "busy"}); });
			{
				StreamSession session(f.info);
				QSignalSpy quit(&session, &StreamSession::SessionQuit);
				const auto *retry = session.findChild<QTimer *>("retry");
				QVERIFY(retry);
				session.Start();
				QTRY_VERIFY_WITH_TIMEOUT(retry->isActive(), wait_ms);
				QCOMPARE(quit.size(), 0);

				session.Stop();
				QTRY_COMPARE_WITH_TIMEOUT(quit.size(), 1, wait_ms);
				QCOMPARE(quit[0][0].value<ChiakiQuitReason>(), CHIAKI_QUIT_REASON_STOPPED);
				QVERIFY(!retry->isActive());
			}
			QCOMPARE(starts.load(), 1);
		}

		void AControllersMicrophoneIsFreeForTheParty()
		{
			Fixture f;
			ControllerManager *manager = ControllerManager::GetInstance();
			VirtualPad dualsense(0x054c, 0x0ce6);
			if(!dualsense.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(manager->GetAvailableControllers().contains(dualsense.Id()));
			{
				StreamSession session(f.info);
				session.UpdateGamepads();
				// As ever: the lamp is on and the controller keeps its microphone silent
				QCOMPARE(dualsense.microphone_lamp, 1);
				QVERIFY(dualsense.microphone_silent > 0);
				session.SetVoiceChannel(VoiceChannel::Party, false);
				QCOMPARE(dualsense.microphone_lamp, 0);
				QCOMPARE(dualsense.microphone_silent, 0);
				session.SetVoiceChannel(VoiceChannel::Party, true);
				QCOMPARE(dualsense.microphone_lamp, 1);
				QCOMPARE(dualsense.microphone_silent, 0);
				{
					// Plugged in meanwhile
					VirtualPad another(0x054c, 0x0ce6);
					QTRY_VERIFY(manager->GetAvailableControllers().contains(another.Id()));
					session.UpdateGamepads();
					QCOMPARE(another.microphone_lamp, 1);
					QCOMPARE(another.microphone_silent, 0);
				}
				session.SetVoiceChannel(std::nullopt);
				QCOMPARE(dualsense.microphone_lamp, 1);
				QVERIFY(dualsense.microphone_silent > 0);
			}
			{
				// A stream that starts during the voice chat
				dualsense.microphone_silent = -1;
				StreamSession session(f.info);
				session.SetVoiceChannel(VoiceChannel::Party, false);
				session.UpdateGamepads();
				QCOMPARE(dualsense.microphone_lamp, 0);
				QCOMPARE(dualsense.microphone_silent, 0);
			}
		}

		void AClaimFromBeforeTheSoundIsThereHolds()
		{
			Fixture f;
			f.info.start_mic_unmuted = true;
			f.link->then([](ScriptedLink &link) {
				link.connect();
				link.describe(Description());
			});
			StreamSession session(f.info);
#ifdef Q_OS_MACOS
			// As if the system had allowed it before
			session.mic_authorization = true;
#endif
			session.SetVoiceChannel(VoiceChannel::Party);
			session.Start();
			QTRY_VERIFY_WITH_TIMEOUT(session.audio_ready, wait_ms);
			QCoreApplication::processEvents();
			QVERIFY(session.GetMuted());
			QCOMPARE(f.link->count("microphone_connect"), size_t(0));
			QCOMPARE(session.GetMutedAfterVoice(), "on");
			session.SetVoiceChannel(std::nullopt);
			QVERIFY(!session.GetMuted());
		}

		void AVoiceChatThatEndsByItselfLeavesTheMicrophoneMuted()
		{
			Fixture f;
			f.info.start_mic_unmuted = true;
			f.link->then([](ScriptedLink &link) {
				link.connect();
				link.describe(Description());
			});
			StreamSession session(f.info);
#ifdef Q_OS_MACOS
			session.mic_authorization = true;
#endif
			session.Start();
			QTRY_VERIFY_WITH_TIMEOUT(session.audio_ready, wait_ms);
			QTRY_VERIFY(!session.GetMuted());
			session.SetVoiceChannel(VoiceChannel::Party);
			QVERIFY(session.GetMuted());
			QCOMPARE(session.GetMutedAfterVoice(), "on");
			session.SetVoiceChannel(std::nullopt, false, AfterVoice::Mute);
			QVERIFY(session.GetMuted());
			session.ToggleMute();
			QVERIFY(!session.GetMuted());

			session.SetVoiceChannel(VoiceChannel::Party);
			session.SetVoiceChannel(VoiceChannel::Game);
			session.SetVoiceChannel(std::nullopt, false, AfterVoice::Stay);
			QVERIFY(!session.GetMuted());

			// Left by the user it comes back as it was
			session.SetVoiceChannel(VoiceChannel::Party);
			session.SetVoiceChannel(std::nullopt);
			QVERIFY(!session.GetMuted());

			// The console has the voice chat only then, and the user was muted in it
			session.SetVoiceChannel(std::nullopt, true, AfterVoice::Mute);
			QVERIFY(session.GetMuted());
		}

		void AStreamThatStartsAgainAfterItStaysMuted()
		{
			Fixture f;
			f.info.start_mic_unmuted = true;
			f.link->then([](ScriptedLink &link) {
				link.connect();
				link.describe(Description());
			});
			StreamSession session(f.info);
#ifdef Q_OS_MACOS
			session.mic_authorization = true;
#endif
			session.SetVoiceChannel(std::nullopt, false, AfterVoice::Mute);
			session.Start();
			QTRY_VERIFY_WITH_TIMEOUT(session.audio_ready, wait_ms);
			QCoreApplication::processEvents();
			QVERIFY(session.GetMuted());
			QCOMPARE(f.link->count("microphone_connect"), size_t(0));
			session.ToggleMute();
			QVERIFY(!session.GetMuted());
		}

		void StreamsFollowTheVoiceChatAndHowItEnded()
		{
			Voice voice;
			// What a stream that starts with the microphone does with it
			const auto stream = [&voice](auto &&during) {
				Fixture f;
				f.info.start_mic_unmuted = true;
				f.link->then([](ScriptedLink &link) {
					link.connect();
					link.describe(Description());
				});
				StreamSession session(f.info);
#ifdef Q_OS_MACOS
				session.mic_authorization = true;
#endif
				FollowPartyVoice(&session, &voice.chat);
				session.Start();
				QTRY_VERIFY_WITH_TIMEOUT(session.audio_ready, wait_ms);
				QCoreApplication::processEvents();
				during(session, f.link->count("microphone_connect"));
			};
			const auto muted = [](StreamSession &session, size_t opened) {
				QVERIFY(session.GetMuted());
				QCOMPARE(opened, size_t(0));
			};
			const auto on = [](StreamSession &session, size_t) { QVERIFY(!session.GetMuted()); };

			stream([&voice](StreamSession &session, size_t) {
				QVERIFY(!session.GetMuted());
				voice.GoLive();
				QVERIFY(session.GetMuted());
				// Its mute button is the party's
				session.ToggleMute();
				QVERIFY(voice.chat.Muted() && session.party_muted);
				session.ToggleMute();
				QTRY_VERIFY(!voice.chat.Muted() && !session.party_muted);
				voice.Lose();
				QVERIFY(session.GetMuted());
			});
			// It starts again by itself, then the user starts one, and neither has shown it for its time
			stream(muted);
			voice.chat.NewStream();
			stream(muted);
			voice.chat.NewStream();
			stream([](StreamSession &session, size_t) {
				QVERIFY(session.GetMuted());
				QSignalSpy told(&session, &StreamSession::MutedChanged);
				session.ToggleMute();
				QVERIFY(!session.GetMuted());
				QCOMPARE(told.size(), 1);
			});
			QVERIFY(!voice.chat.KeepsStreamMuted());
			stream(on);

			// The account ends without anybody asking
			stream([&voice](StreamSession &session, size_t) {
				QVERIFY(!session.GetMuted());
				voice.GoLive();
				bool finished = false;
				voice.chat.Finish([&voice, &finished] {
					voice.chat.AccountLeaves("a", false);
					finished = true;
				}, false);
				QVERIFY(session.GetMuted());
				QTRY_VERIFY(finished);
				QVERIFY(session.GetMuted() && session.GetVoiceChannel().isEmpty());
			});
			voice.chat.NewStream();
			stream(muted);

			// Without a stream, and once it was seen
			voice.GoLive();
			voice.Lose();
			voice.chat.NewStream();
			stream(muted);
			voice.chat.streamNoticeRead();
			stream(muted);
			voice.chat.NewStream();
			stream(on);
			voice.GoLive();
			voice.Lose();
			voice.chat.reasonSeen();
			voice.chat.NewStream();
			stream(on);
		}

#ifdef Q_OS_MACOS
		void AClaimWhileTheSystemAsksKeepsTheMicrophoneOff()
		{
			Fixture f;
			f.link->then([](ScriptedLink &link) {
				link.connect();
				link.describe(Description());
			});
			StreamSession session(f.info);
			session.Start();
			QTRY_VERIFY_WITH_TIMEOUT(session.audio_ready, wait_ms);
			QCoreApplication::processEvents();
			// Turned on, and the system asks
			session.mic_asking = true;
			session.SetVoiceChannel(VoiceChannel::Party);
			MacMicRequestCb(AUTHORIZED, NewMacMicRequest(&session));
			QCoreApplication::processEvents();
			QVERIFY(session.GetMuted());
			QCOMPARE(session.GetMutedAfterVoice(), "on");
			session.SetVoiceChannel(std::nullopt);
			QVERIFY(!session.GetMuted());
		}
#endif

		void TheStreamAndThePartyHearWhatTheOtherPlays()
		{
			Fixture f;
#if CHIAKI_GUI_ENABLE_SPEEX
			f.info.speech_processing_enabled = true;
#endif
			f.info.audio_volume = AUDIO_VOLUME_MAX;
			f.link->then([](ScriptedLink &link) {
				link.connect();
				link.describe(Description());
			});
			StreamSession session(f.info);
			auto shared = std::make_shared<SharedSound>();
			session.SetSharedSound(shared);
#ifdef Q_OS_MACOS
			session.mic_authorization = true;
#endif
			session.Start();
			QTRY_VERIFY_WITH_TIMEOUT(session.audio_ready, wait_ms);
			QCoreApplication::processEvents();

			// The game, for the party's microphone
			shared->game.SetWanted(true);
			std::vector<int16_t> stereo(960);
			for(size_t i = 0; i < stereo.size(); i += 2)
			{
				stereo[i] = 100;
				stereo[i + 1] = 300;
			}
			session.PushAudioFrame(stereo.data(), 480);
			std::vector<int16_t> heard(480);
			shared->game.MixInto(heard);
			QCOMPARE(heard.front(), int16_t(200));
			QCOMPARE(heard.back(), int16_t(200));

#if CHIAKI_GUI_ENABLE_SPEEX
			// The party, for the stream's microphone, which wants it only while it is on during a voice chat
			session.SetMuted(false);
			QVERIFY(!session.GetMuted());
			QVERIFY(!shared->party.IsWanted());
			session.SetVoiceChannel(VoiceChannel::Party);
			QVERIFY(!shared->party.IsWanted());
			session.SetVoiceChannel(VoiceChannel::Game);
			QVERIFY(!session.GetMuted() && shared->party.IsWanted());
			session.audio_in.SetPaused(true);
			const std::vector<int16_t> voices(480, 500);
			shared->party.Put(voices);
			session.mic_buf.current_byte = 0;
			session.ReadMic(QByteArray(static_cast<qsizetype>(session.mic_buf.size_bytes), 0));
			heard.assign(480, 0);
			shared->party.MixInto(heard);
			QCOMPARE(heard.front(), int16_t(0));
			// The echo is looked for longer, and longer still for a device that takes much at a time
			const auto tail_ms = [&session] {
				int32_t size = 0;
				speex_echo_ctl(session.echo_state, SPEEX_ECHO_GET_IMPULSE_RESPONSE_SIZE, &size);
				return size / 48;
			};
			QCOMPARE(tail_ms(), 200);
			shared->party_buffer_ms = 100;
			session.mic_buf.current_byte = 0;
			session.ReadMic(QByteArray(static_cast<qsizetype>(session.mic_buf.size_bytes), 0));
			QCOMPARE(tail_ms(), 380);
			session.SetVoiceChannel(std::nullopt);
			QVERIFY(!shared->party.IsWanted());
			// Which costs nobody anything without a voice chat
			QCOMPARE(tail_ms(), 100);
#endif
		}

		void AHostWithNoAccountFollowsTheProfileOntoPsn()
		{
			Fixture f;
			const uint8_t bytes[6] = {9, 9, 9, 9, 9, 9};
			const HostMAC mac(bytes);
			f.settings->AddRegisteredHost(RegisteredHost(CHIAKI_TARGET_PS5_1, mac, "Den", QByteArray(16, 'a'), QByteArray(16, 'b'), 2, 0, QString(), QString()));
			QTRY_VERIFY_WITH_TIMEOUT(f.core->FindConsole(mac) != nullptr, wait_ms);

			f.settings->SignedIn({.id = 9, .refresh_token = "refresh"});
			QTRY_VERIFY_WITH_TIMEOUT(f.core->PsnUser() != nullptr, wait_ms);

			QTRY_VERIFY_WITH_TIMEOUT(f.core->FindConsole(mac)->is_paired_with(*f.core->PsnUser()), wait_ms);
		}

		void TheFirstSignInIsKeptAndALateOneAfterSigningOutIsNot()
		{
			Fixture f;
			libchiaking::users::SavedSignIn sign_in{AccountId{9}, "someone", libchiaking::users::Npsso{"n"}};
			const libchiaking::users::SavedSignIn::Time expiry{std::chrono::milliseconds{4102444800000}};
			sign_in.remote_play.emplace(libchiaking::users::BearerToken{"token"}, expiry);
			sign_in.remote_play_refresh.emplace(libchiaking::users::RemotePlayRefreshToken{"refresh"});

			f.core->SignIn([&] { QVERIFY(f.core->credential_store.save(sign_in)); });
			QCOMPARE(f.settings->GetPsnRefreshToken(), QString("refresh"));
			QCOMPARE(f.settings->GetPsnAuthToken(), QString("token"));
			QCOMPARE(f.settings->GetPsnAccountId(), QString(QByteArray::fromHex("0900000000000000").toBase64()));
			QCOMPARE(f.settings->GetPsnOnlineId(), QString("someone"));

			f.core->SignOut();
			QVERIFY(f.settings->GetPsnRefreshToken().isEmpty() && f.settings->GetPsnAccountId().isEmpty());
			QVERIFY(f.core->credential_store.save(sign_in));
			QVERIFY(f.settings->GetPsnRefreshToken().isEmpty() && f.settings->GetPsnAccountId().isEmpty());

			f.core->SignIn([&] { QVERIFY(f.core->credential_store.save(sign_in)); });
			QCOMPARE(f.settings->GetPsnRefreshToken(), QString("refresh"));
		}

		static SavedAccount Account(const Fixture &f, quint64 id, const QString &name)
		{
			return {id, name, name + "-token", QDateTime::currentDateTime().addSecs(3600).toString(f.settings->GetExpiryFormat()), name + "-refresh",
				name + "-device", name + "-app", QDateTime::currentMSecsSinceEpoch() + 3600000, name + "-app-refresh"};
		}

		static libchiaking::users::SavedSignIn CoreSignIn(quint64 id, const std::string &name, const std::string &token)
		{
			libchiaking::users::SavedSignIn sign_in{AccountId{id}, name, libchiaking::users::Npsso{"n"}};
			const libchiaking::users::SavedSignIn::Time expiry{std::chrono::milliseconds{4102444800000}};
			sign_in.remote_play.emplace(libchiaking::users::BearerToken{token}, expiry);
			sign_in.remote_play_refresh.emplace(libchiaking::users::RemotePlayRefreshToken{token + "-refresh"});
			return sign_in;
		}

		// Saves as one of the core's own threads does
		static void SaveElsewhere(Fixture &f, const libchiaking::users::SavedSignIn &sign_in, bool signs_in = false)
		{
			std::thread([&] {
				const auto save = [&] { QVERIFY(f.core->credential_store.save(sign_in)); };
				if(signs_in)
					f.core->SignIn(save);
				else
					save();
			}).join();
		}

		void TheCoreHoldsEveryAccountAndGivesTheOneInUse()
		{
			Fixture f;
			f.settings->SignedIn(Account(f, 9, "nine"));
			f.settings->SignedIn(Account(f, 10, "ten"));
			QTRY_VERIFY_WITH_TIMEOUT(f.core->PsnUser() && f.core->Chiaki().users().find(AccountId{9}), wait_ms);
			QCOMPARE(f.core->PsnUser()->account_id().value(), 10u);
			const auto nine = f.core->Chiaki().users().find(AccountId{9});
			quint64 seen = 0;
			connect(&*f.settings, &Settings::AccountInUseChanged, f.core.operator->(), [&] {
				const auto user = f.core->PsnUser();
				seen = user ? user->account_id().value() : 0;
			});

			// At once, as the others wait for nothing before they ask again
			f.settings->UseAccount(9);
			QCOMPARE(seen, 9u);
			QCOMPARE(f.core->PsnUser(), nine);
			QCOMPARE(f.core->PsnAppUser(), nine);
			f.core->ReloadSignIn();
			// Nothing was signed in again for it, which would lose a renewal on its way
			QCOMPARE(f.core->PsnUser(), nine);

			f.core->SignOut();
			QCOMPARE(f.core->PsnUser()->account_id().value(), 10u);
			QVERIFY(!f.core->Chiaki().users().find(AccountId{9}) || !f.core->Chiaki().users().find(AccountId{9})->has_psn_account());
			f.core->SignOut(10);
			QVERIFY(!f.core->PsnUser());
			QCOMPARE(seen, 0u);
		}

		void WhatTheCoreSavesGoesToItsOwnAccount()
		{
			Fixture f;
			f.settings->SignedIn(Account(f, 9, "nine"));
			f.settings->SignedIn(Account(f, 10, "ten"));
			f.core->ReloadSignIn();

			// A renewal of 10 that comes as 9 has taken its place
			SaveElsewhere(f, CoreSignIn(10, "ten", "renewed"));
			f.settings->UseAccount(9);
			QTRY_COMPARE_WITH_TIMEOUT(f.settings->Accounts().Find(10)->token, QString("renewed"), wait_ms);
			QCOMPARE(f.settings->GetPsnAuthToken(), QString("nine-token"));
			QCOMPARE(f.settings->GetPsnAccountId(), SavedAccounts::Base64Of(9));

			// One that comes after its account was signed out, even as somebody else signs in
			SaveElsewhere(f, CoreSignIn(10, "ten", "late"));
			f.core->SignOut(10);
			SaveElsewhere(f, CoreSignIn(11, "eleven", "eleven"), true);
			SaveElsewhere(f, CoreSignIn(10, "ten", "later"));
			QTest::qWait(50);
			QVERIFY(!f.settings->Accounts().Holds(10));
			QVERIFY(f.settings->Accounts().Holds(9) && f.settings->Accounts().Holds(11));
		}

		void ANewAccountComesOnlyFromTheSignInThatRuns()
		{
			Fixture f;
			f.settings->SignedIn(Account(f, 9, "nine"));
			f.core->ReloadSignIn();
			SaveElsewhere(f, CoreSignIn(10, "ten", "ten"));
			QTest::qWait(50);
			QVERIFY(!f.settings->Accounts().Holds(10));

			// Cancelled before it got here
			SaveElsewhere(f, CoreSignIn(10, "ten", "ten"), true);
			f.core->CancelSignIn();
			QTest::qWait(50);
			QVERIFY(!f.settings->Accounts().Holds(10));

			SaveElsewhere(f, CoreSignIn(10, "ten", "ten"), true);
			QTRY_VERIFY_WITH_TIMEOUT(f.settings->Accounts().Holds(10), wait_ms);
			// It waits beside until the app takes it, so nothing changes under the one in use
			QCOMPARE(f.settings->Accounts().InUse(), 9u);
			QCOMPARE(f.settings->GetPsnAuthToken(), QString("nine-token"));
		}

		void AConsoleIsPlayedWithThePairingOfTheAccountInUse()
		{
			Fixture f;
			const uint8_t bytes[6] = {1, 2, 3, 4, 5, 6};
			const HostMAC mac(bytes);
			f.settings->SignedIn(Account(f, 9, "nine"));
			f.settings->AddRegisteredHost(RegisteredHost(CHIAKI_TARGET_PS5_1, mac, "Den", QByteArray(16, 'a'), QByteArray(16, 'b'), 2, 9, QString(), QString()));
			f.settings->SignedIn(Account(f, 10, "ten"));
			f.settings->AddRegisteredHost(RegisteredHost(CHIAKI_TARGET_PS5_1, mac, "Den", QByteArray(16, 'c'), QByteArray(16, 'd'), 2, 10, QString(), QString()));
			QTRY_VERIFY_WITH_TIMEOUT(f.core->FindConsole(mac) && f.core->FindConsole(mac)->paired_accounts().size() == 2, wait_ms);
			const auto console = f.core->FindConsole(mac);
			QCOMPARE(f.core->PlayerOf(*console)->account_id().value(), 10u);
			QCOMPARE(f.core->FindConsoleByKey(QByteArray(16, 'a')), console);
			f.settings->UseAccount(9);
			QCOMPARE(f.core->PlayerOf(*console)->account_id().value(), 9u);

			// Hidden from an account that isn't paired with it, and still there for the other
			const uint8_t other_bytes[6] = {1, 2, 3, 4, 5, 7};
			const HostMAC other(other_bytes);
			f.settings->AddRegisteredHost(RegisteredHost(CHIAKI_TARGET_PS5_1, other, "Attic", QByteArray(16, 'e'), QByteArray(16, 'f'), 2, 10, QString(), QString()));
			QTRY_VERIFY_WITH_TIMEOUT(f.core->FindConsole(other) != nullptr, wait_ms);
			QVERIFY(!f.settings->GetRegisteredHostRegistered(other));
			f.settings->RemoveRegisteredHost(mac);
			QTRY_VERIFY_WITH_TIMEOUT(f.core->FindConsole(mac) == nullptr, wait_ms);
			QVERIFY(f.core->FindConsole(other) != nullptr);
		}

		void ACancelledOrEmptySaveChangesNothing()
		{
			Fixture f;
			f.settings->SignedIn(Account(f, 10, "ten"));
			f.settings->SignedIn(Account(f, 9, "nine"));
			f.settings->ExpireAccount(9, f.settings->Accounts().Find(9)->refresh_token);
			f.core->ReloadSignIn();
			// An account that is held, whose sign-in expired
			SaveElsewhere(f, CoreSignIn(9, "nine", "again"), true);
			f.core->CancelSignIn();
			QTest::qWait(50);
			QCOMPARE(f.settings->Accounts().KindOf(9), AccountKind::Expired);

			// Without tokens, as when the core forgets who was signed in
			f.settings->UseAccount(10);
			f.core->ReloadSignIn();
			QVERIFY(f.core->credential_store.save({AccountId{10}, "ten", libchiaking::users::Npsso{"n"}}));
			QTest::qWait(50);
			QCOMPARE(f.settings->GetPsnAppRefreshToken(), QString("ten-app-refresh"));
			QCOMPARE(f.settings->GetPsnRefreshToken(), QString("ten-refresh"));
		}

		void SigningInAgainIsTold()
		{
			Fixture f;
			f.settings->SignedIn(Account(f, 10, "ten"));
			f.settings->SignedIn(Account(f, 9, "nine"));
			f.settings->ExpireAccount(9, f.settings->Accounts().Find(9)->refresh_token);
			QTRY_VERIFY_WITH_TIMEOUT(f.core->Chiaki().users().find(AccountId{10}) && !f.core->PsnUser(), wait_ms);
			f.core->ReloadSignIn();
			QSignalSpy told(&*f.core, &CoreLibrary::PsnUserChanged);
			// As the core does after a QR code: it saves the sign-in and has its user from then on
			f.core->SignIn([&] {
				auto again = CoreSignIn(9, "nine", "again");
				again.device.emplace(*libchiaking::users::DeviceId::generate(f.core->Platform().random()));
				QVERIFY(f.core->credential_store.save(again));
				QVERIFY(f.core->Chiaki().users().sign_out(AccountId{9}));
				QVERIFY(f.core->Chiaki().users().welcome_back());
			});
			f.settings->UseAccount(9);
			f.core->ReloadSignIn();
			QTRY_COMPARE_WITH_TIMEOUT(told.size(), 1, wait_ms);
			QVERIFY(f.core->PsnUser());
			f.core->ReloadSignIn();
			QCOMPARE(told.size(), 1);
		}

		void AStreamIsPlayedByTheAccountOfItsKeys()
		{
			Fixture f;
			const uint8_t bytes[6] = {1, 2, 3, 4, 5, 6};
			const HostMAC mac(bytes);
			f.settings->SignedIn(Account(f, 9, "nine"));
			f.settings->AddRegisteredHost(RegisteredHost(CHIAKI_TARGET_PS5_1, mac, "Den", QByteArray(16, 'a'), QByteArray(16, 'b'), 2, 9, QString(), QString()));
			f.settings->SignedIn(Account(f, 10, "ten"));
			f.settings->AddRegisteredHost(RegisteredHost(CHIAKI_TARGET_PS5_1, mac, "Den", QByteArray(16, 'c'), QByteArray(16, 'd'), 2, 10, QString(), QString()));
			QTRY_VERIFY_WITH_TIMEOUT(f.core->FindConsole(mac) && f.core->FindConsole(mac)->paired_accounts().size() == 2, wait_ms);
			const auto info = [&](const QByteArray &key, const QString &duid = QString()) {
				return StreamSessionConnectInfo(&*f.settings, CHIAKI_TARGET_PS5_1, "192.168.1.20", "Den", key, QByteArray(16, 'x'), QString(), duid, false, false, false, false);
			};
			const auto first = info(QByteArray(16, 'a'));
			QCOMPARE(first.account, 9u);
			QCOMPARE(info(QByteArray(16, 'c')).account, 10u);
			QCOMPARE(info(QByteArray(), "duid").account, 10u);
			QCOMPARE(info(QByteArray(16, 'a'), "duid").account, 9u);
			// Also while another account is in use
			QCOMPARE(f.core->PlayerOf(*f.core->FindConsoleByKey(QByteArray(16, 'a')), first.account)->account_id().value(), 9u);
			QCOMPARE(f.core->PsnUserOf(9)->account_id().value(), 9u);
			QCOMPARE(f.core->PlayerOf(*f.core->FindConsoleByKey(QByteArray(16, 'a')))->account_id().value(), 10u);
		}

		void OnlyPlayerOnePlaysWithItsOwnValues()
		{
			Fixture f;
			ControllerManager *manager = ControllerManager::GetInstance();
			VirtualPad dualsense(0x054c, 0x0ce6), edge(0x054c, 0x0df2), xbox(0x045e, 0x0b13);
			if(!dualsense.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(manager->GetAvailableControllers().contains(xbox.Id()));
			QVERIFY(manager->GetAvailableControllers().contains(dualsense.Id()) && manager->GetAvailableControllers().contains(edge.Id()));

			f.settings->SetPlayerOneController("0x045e:0x0b13");
			f.settings->SetControllerPreference("0x045e:0x0b13", "rumble_strength", 50);
			f.info.player_one_controller = f.settings->GetPlayerOneController();
			f.info.controller_preferences = f.settings->GetAllControllerPreferences();
			{
				StreamSession session(f.info);
				session.UpdateGamepads();
				QCOMPARE(session.controllers.size(), 3);
				QCOMPARE(session.playing, QSet<int>{xbox.Id()});
				QCOMPARE(session.tunings[xbox.Id()].rumble, 0.5f);
				QCOMPARE(session.tunings[edge.Id()].rumble, 1.0f);
				// Neither DualSense plays, so the audio device of one isn't for the haptics
				QVERIFY(!session.DualSensePlays());
				QCOMPARE(session.HapticPads().size(), 2);
				QVERIFY(!HapticRoute::OverUsb(session.HapticPads()));

				dualsense.effects = xbox.rumble = 0;
				session.rumble_player->SetConsoleRumble(200, 200);
				QTRY_COMPARE(xbox.rumble, 200 * 257 / 2);
				QCOMPARE(dualsense.effects, 0);

				// What the others press doesn't reach the console
				dualsense.SetButton(0, true);
				QTRY_VERIFY(session.controllers[dualsense.Id()]->GetState().state().buttons);
				QCOMPARE(session.ControllersState().state().buttons, 0u);
				xbox.SetButton(0, true);
				QTRY_VERIFY(session.ControllersState().state().buttons);
			}
			{
				f.info.player_one_controller = "0x054c:0x0ce6";
				f.settings->SetControllerPreference("0x054c:0x0ce6", "rumble_strength", 0);
				f.info.controller_preferences = f.settings->GetAllControllerPreferences();
				f.link->then([](ScriptedLink &link) { link.connect(); });
				StreamSession session(f.info);
				QSignalSpy connected(&session, &StreamSession::ConnectedChanged);
				session.Start();
				QVERIFY(connected.wait(wait_ms));
				QVERIFY(session.DualSensePlays());
				// With its rumble off, nothing is sent that could disturb its haptics
				dualsense.effects = 0;
				session.rumble_player->SetConsoleRumble(200, 200);
				QTest::qWait(100);
				session.rumble_player->SetConsoleRumble(0, 0);
				QTest::qWait(100);
				QCOMPARE(dualsense.effects, 0);

				// Only its own Mute button counts
				session.allow_unmute = session.mic_connected = true;
				const bool muted = session.GetMuted();
				emit session.controllers[edge.Id()]->MicButtonPush();
				QCOMPARE(session.GetMuted(), muted);
				emit session.controllers[dualsense.Id()]->MicButtonPush();
				QCOMPARE(session.GetMuted(), !muted);

				// The button is the party's while a voice chat on this computer has the microphone
				if(session.GetMuted())
					emit session.controllers[dualsense.Id()]->MicButtonPush();
				QVERIFY(!session.GetMuted());
				QSignalSpy party_mutes(&session, &StreamSession::PartyMutePressed);
				session.SetVoiceChannel(VoiceChannel::Party);
				QVERIFY(session.GetMuted());
				QCOMPARE(session.GetVoiceChannel(), "party");
				emit session.controllers[edge.Id()]->MicButtonPush();
				QCOMPARE(party_mutes.size(), 0);
				emit session.controllers[dualsense.Id()]->MicButtonPush();
				QCOMPARE(party_mutes.size(), 1);
				// The shortcut and the stream menu, also while the stream itself can't have the microphone
				session.allow_unmute = false;
				session.ToggleMute();
				session.SetMuted(false);
				session.allow_unmute = true;
				QCOMPARE(party_mutes.size(), 3);
				QVERIFY(session.GetMuted());
				QCOMPARE(session.GetMutedAfterVoice(), "on");
				session.SetVoiceChannel(VoiceChannel::Game);
				QVERIFY(!session.GetMuted());
				emit session.controllers[dualsense.Id()]->MicButtonPush();
				QCOMPARE(party_mutes.size(), 3);
				QVERIFY(session.GetMuted());
				emit session.controllers[dualsense.Id()]->MicButtonPush();
				session.SetVoiceChannel(VoiceChannel::Party);
				session.SetVoiceChannel(std::nullopt);
				QVERIFY(!session.GetMuted());
				QVERIFY(session.GetVoiceChannel().isEmpty());
			}
		}

		// A PS5 with two players: the second one's account, passcode, input and everything the console sends for them
		void ASecondPlayerHasTheirOwnSeat()
		{
			Fixture f;
			ControllerManager *manager = ControllerManager::GetInstance();
			VirtualPad one(0x045e, 0x0b13), two(0x054c, 0x0ce6);
			if(!two.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(manager->GetAvailableControllers().contains(one.Id()) && manager->GetAvailableControllers().contains(two.Id()));
			f.settings->SetControllerPreference("0x054c:0x0ce6", "dead_zone", 50);
			f.info.controller_preferences = f.settings->GetAllControllerPreferences();
			f.info.player_accounts = {{"7", "tester"}, {"9", "Rin"}};
			const auto first = controllers::SeatNumber::first(), seat = *controllers::SeatNumber::create(1);
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			StreamPlayers *players = session.GetPlayers();
			QVERIFY(!players->IsAvailable());
			session.Start();
			QTRY_VERIFY_WITH_TIMEOUT(players->IsAvailable(), wait_ms);
			QCOMPARE(session.playing, QSet<int>({one.Id(), two.Id()}));
			QVERIFY(!players->InUse());

			// Cross is still held from choosing the account, which isn't for the game
			two.SetButton(0, true);
			QTRY_VERIFY(session.controllers[two.Id()]->GetState().state().buttons);
			players->chooseController(1, two.Id());
			QCOMPARE(players->GetChoosingSeat(), 1);
			QCOMPARE(session.playing, QSet<int>({one.Id()}));
			QVERIFY(!players->MayNavigate(one.Id()) && players->MayNavigate(two.Id()));
			const QVariantList accounts = players->accountOptions(1);
			QCOMPARE(accounts.size(), 2);
			QCOMPARE(accounts[0].toMap()["state"].toString(), "host");
			QCOMPARE(accounts[1].toMap()["state"].toString(), "available");

			players->chooseAccount(1, "9");
			QTRY_VERIFY_WITH_TIMEOUT(!f.link->seat_requests().empty(), wait_ms);
			f.link->then([seat](ScriptedLink &link) { link.ask_for_passcode(seat, false); });
			QTRY_COMPARE_WITH_TIMEOUT(players->GetPasscodeSeat(), 1, wait_ms);
			using Request = ScriptedLink::SeatRequest;
			auto requests = f.link->seat_requests();
			QCOMPARE(requests.size(), 2u);
			QCOMPARE(requests[0].kind, Request::Kind::choose_account);
			QVERIFY(requests[0].account == AccountId{9});
			QCOMPARE(requests[1].kind, Request::Kind::join);
			QVERIFY(requests[1].controller == controllers::ControllerKind::dualsense);

			players->enterPasscode(1, "12");
			QCOMPARE(players->GetPasscodeSeat(), 1);
			players->enterPasscode(1, "1234");
			QTRY_COMPARE_WITH_TIMEOUT(f.link->seat_requests().back().kind, Request::Kind::passcode, wait_ms);
			f.link->then([seat](ScriptedLink &link) { link.feed_back({seat, controllers::SeatConfirmed{{0xff, 0, 0}}}); });
			QTRY_COMPARE_WITH_TIMEOUT(players->GetSeats()[1].toMap()["state"].toString(), "ready", wait_ms);
			QCOMPARE(f.link->seat_requests().back().kind, Request::Kind::passcode);
			QCOMPARE(players->GetNotices().size(), 1);
			QCOMPARE(players->GetNotices()[0].toMap()["text"].toString(), "Rin joined as Player 2");
			QCOMPARE(players->GetNotices()[0].toMap()["hiddenText"].toString(), "Player 2 joined");
			QTRY_COMPARE(two.led, 0xff0000);
			QCOMPARE(two.player, 1);
			QVERIFY(players->MayNavigate(one.Id()) && !players->MayNavigate(two.Id()));

			const auto last = [&f](controllers::SeatNumber from) {
				const auto samples = f.link->controller_samples(from);
				return samples.empty() ? controllers::ControllerState{} : samples.back();
			};
			const auto pressed = [&last](controllers::SeatNumber from) { return last(from).buttons; };
			QTRY_VERIFY(!f.link->controller_samples(seat).empty());
			QCOMPARE(pressed(seat), 0u);
			two.SetButton(0, false);
			QTRY_VERIFY(!session.controllers[two.Id()]->GetState().state().buttons);
			two.SetButton(1, true);
			QTRY_VERIFY_WITH_TIMEOUT(pressed(seat), wait_ms);
			QCOMPARE(pressed(first), 0u);
			const uint32_t circle = pressed(seat);
			one.SetButton(0, true);
			QTRY_VERIFY_WITH_TIMEOUT(pressed(first), wait_ms);
			QCOMPARE(pressed(seat), circle);
			one.SetButton(0, false);
			// Its own dead zone
			two.SetAxis(0, 12000);
			QTRY_VERIFY(session.controllers[two.Id()]->GetState().state().left_x > 8000);
			two.SetButton(3, true);
			QTRY_VERIFY_WITH_TIMEOUT(pressed(seat) & ~circle, wait_ms);
			QCOMPARE(last(seat).left_x, 0);
			two.SetButton(3, false);

			// Feedback for one seat stays there
			one.rumble = two.effects = 0;
			f.link->then([first](ScriptedLink &link) { link.feed_back({first, controllers::Rumble{200, 200}}); });
			two.SetButton(2, true);
			QTRY_VERIFY_WITH_TIMEOUT(one.rumble, wait_ms);
			QCOMPARE(two.effects, 0);
			f.link->then([first](ScriptedLink &link) { link.feed_back({first, controllers::Rumble{0, 0}}); });
			two.SetButton(2, false);
			QTRY_COMPARE_WITH_TIMEOUT(one.rumble, 0, wait_ms);
			f.link->then([seat](ScriptedLink &link) {
				link.feed_back({seat, controllers::Rumble{90, 90}});
				link.feed_back({seat, controllers::Lightbar{{0, 0xff, 0}}});
				link.feed_back({seat, controllers::PlayerLeds{3}});
			});
			two.SetButton(2, true);
			QTRY_COMPARE_WITH_TIMEOUT(two.led, 0x00ff00, wait_ms);
			QTRY_VERIFY(two.effects > 0);
			QTRY_COMPARE(two.player, 3);
			QCOMPARE(one.rumble, 0);
			two.SetButton(2, false);

			// Mute stays with player one, also after the menu was open
			session.allow_unmute = session.mic_connected = true;
			const bool muted = session.GetMuted();
			emit session.controllers[two.Id()]->MicButtonPush();
			QCOMPARE(session.GetMuted(), muted);
			session.BlockInput(true);
			QTRY_COMPARE_WITH_TIMEOUT(pressed(seat), 0u, wait_ms);
			session.BlockInput(false);
			one.SetButton(0, true);
			QTRY_VERIFY_WITH_TIMEOUT(pressed(first), wait_ms);
			QCOMPARE(pressed(seat), 0u);
			one.SetButton(0, false);
			two.SetButton(1, false);
			QTRY_VERIFY(!session.controllers[two.Id()]->GetState().state().buttons);
			two.SetButton(3, true);
			QTRY_VERIFY_WITH_TIMEOUT(pressed(seat), wait_ms);

			// Leaving lets go of it, and what is still held isn't player one's
			players->leave(1);
			QCOMPARE(session.playing, QSet<int>({one.Id(), two.Id()}));
			QTRY_COMPARE_WITH_TIMEOUT(f.link->seat_requests().back().kind, Request::Kind::remove, wait_ms);
			one.SetButton(1, true);
			QTRY_VERIFY_WITH_TIMEOUT(pressed(first), wait_ms);
			QCOMPARE(pressed(first), circle);
			QCOMPARE(two.player, 0);
		}

		void APs4PicksTheUserOnTheTv()
		{
			Fixture f;
			ControllerManager *manager = ControllerManager::GetInstance();
			VirtualPad one(0x045e, 0x0b13), two(0x054c, 0x09cc);
			if(!two.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(manager->GetAvailableControllers().contains(one.Id()) && manager->GetAvailableControllers().contains(two.Id()));
			f.info.target = CHIAKI_TARGET_PS4_10;
			const auto seat = *controllers::SeatNumber::create(1);
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			StreamPlayers *players = session.GetPlayers();
			session.Start();
			QTRY_VERIFY_WITH_TIMEOUT(players->IsAvailable(), wait_ms);
			players->chooseController(1, two.Id());
			QTRY_VERIFY_WITH_TIMEOUT(!f.link->seat_requests().empty(), wait_ms);
			f.link->then([seat](ScriptedLink &link) { link.join(seat, {0, 0, 0xff}); });
			QTRY_COMPARE_WITH_TIMEOUT(players->GetSeats()[1].toMap()["state"].toString(), "tv", wait_ms);
			QTRY_COMPARE(two.led, 0x0000ff);
			const auto requests = f.link->seat_requests();
			QCOMPARE(requests.size(), 1u);
			QVERIFY(requests[0].controller == controllers::ControllerKind::dualshock4);
			// They need it to pick
			two.SetButton(0, true);
			QTRY_VERIFY_WITH_TIMEOUT(!f.link->controller_samples(seat).empty() && f.link->controller_samples(seat).back().buttons, wait_ms);
			// Backing out there frees the seat
			f.link->then([seat](ScriptedLink &link) { link.drop(seat); });
			two.SetButton(0, false);
			QTRY_COMPARE_WITH_TIMEOUT(players->GetSeats()[1].toMap()["state"].toString(), "open", wait_ms);
			QCOMPARE(session.playing, QSet<int>({one.Id(), two.Id()}));
		}

		void TheConsoleRefusesASeat()
		{
			Fixture f;
			ControllerManager *manager = ControllerManager::GetInstance();
			VirtualPad one(0x045e, 0x0b13), two(0x054c, 0x0ce6);
			if(!two.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(manager->GetAvailableControllers().contains(one.Id()) && manager->GetAvailableControllers().contains(two.Id()));
			f.info.player_accounts = {{"9", "Rin"}};
			const auto seat = *controllers::SeatNumber::create(1);
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			StreamPlayers *players = session.GetPlayers();
			session.Start();
			QTRY_VERIFY_WITH_TIMEOUT(players->IsAvailable(), wait_ms);
			players->chooseController(1, two.Id());
			players->chooseAccount(1, "9");
			QTRY_VERIFY_WITH_TIMEOUT(!f.link->seat_requests().empty(), wait_ms);
			f.link->then([seat](ScriptedLink &link) { link.refuse(play::SeatRefusal::account_not_on_console(seat)); });
			QTRY_COMPARE_WITH_TIMEOUT(players->GetNotices().size(), 1, wait_ms);
			QVERIFY(players->GetNotices()[0].toMap()["text"].toString().contains("doesn't recognise"));
			QCOMPARE(players->GetSeats()[1].toMap()["state"].toString(), "open");
			QCOMPARE(players->accountOptions(1)[0].toMap()["state"].toString(), "unrecognised");
			QCOMPARE(session.playing, QSet<int>({one.Id(), two.Id()}));
			players->dismissNotice(players->GetNotices()[0].toMap()["id"].toInt());
			QVERIFY(players->GetNotices().isEmpty());
		}

		void AnotherPlayersControllerIsUnpluggedAndBack()
		{
			Fixture f;
			ControllerManager *manager = ControllerManager::GetInstance();
			VirtualPad one(0x045e, 0x0b13);
			std::optional<VirtualPad> two(std::in_place, 0x054c, 0x0ce6);
			if(!two->IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(manager->GetAvailableControllers().contains(one.Id()) && manager->GetAvailableControllers().contains(two->Id()));
			f.info.player_accounts = {{"9", "Rin"}};
			const auto seat = *controllers::SeatNumber::create(1);
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			StreamPlayers *players = session.GetPlayers();
			session.Start();
			QTRY_VERIFY_WITH_TIMEOUT(players->IsAvailable(), wait_ms);
			players->chooseController(1, two->Id());
			players->chooseAccount(1, "9");
			QTRY_VERIFY_WITH_TIMEOUT(!f.link->seat_requests().empty(), wait_ms);
			f.link->then([seat](ScriptedLink &link) { link.feed_back({seat, controllers::SeatConfirmed{{0xff, 0, 0}}}); });
			QTRY_COMPARE_WITH_TIMEOUT(players->GetSeats()[1].toMap()["state"].toString(), "ready", wait_ms);

			two.reset();
			QTRY_COMPARE_WITH_TIMEOUT(players->GetSeats()[1].toMap()["state"].toString(), "open", wait_ms);
			QTRY_COMPARE_WITH_TIMEOUT(f.link->seat_requests().back().kind, ScriptedLink::SeatRequest::Kind::remove, wait_ms);
			QCOMPARE(session.playing, QSet<int>({one.Id()}));

			two.emplace(0x054c, 0x0ce6);
			QTRY_COMPARE_WITH_TIMEOUT(players->GetNewController(), two->Id(), wait_ms);
			QCOMPARE(players->GetNextSeat(), 1);
			// Player one's controller answers nothing while the question is there
			players->SetQuestionOpen(true);
			QVERIFY(players->MayNavigate(two->Id()) && !players->MayNavigate(one.Id()));
			QVERIFY(!session.playing.contains(two->Id()));
			players->newControllerIsNewPlayer();
			players->SetQuestionOpen(false);
			QCOMPARE(players->GetChoosingSeat(), 1);
			QCOMPARE(players->GetNewController(), -1);
		}

		void TheKeyboardPlaysForAnotherPlayer()
		{
			Fixture f;
			ControllerManager *manager = ControllerManager::GetInstance();
			VirtualPad one(0x045e, 0x0b13);
			if(!one.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(manager->GetAvailableControllers().contains(one.Id()));
			f.info.keyboard_controller_enabled = true;
			f.info.key_map = {{Qt::Key_Z, CHIAKI_CONTROLLER_BUTTON_CROSS}};
			f.info.player_accounts = {{"9", "Rin"}};
			const auto first = controllers::SeatNumber::first(), seat = *controllers::SeatNumber::create(1);
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			StreamPlayers *players = session.GetPlayers();
			session.Start();
			QTRY_VERIFY_WITH_TIMEOUT(players->IsAvailable(), wait_ms);
			const auto pressed = [&f](controllers::SeatNumber from) {
				const auto samples = f.link->controller_samples(from);
				return samples.empty() ? 0u : samples.back().buttons;
			};
			QKeyEvent down(QEvent::KeyPress, Qt::Key_Z, Qt::NoModifier), up(QEvent::KeyRelease, Qt::Key_Z, Qt::NoModifier);
			session.HandleKeyboardEvent(&down);
			QTRY_VERIFY_WITH_TIMEOUT(pressed(first), wait_ms);

			players->chooseController(1, CouchSeats::keyboard);
			// It goes with nothing held
			QTRY_COMPARE_WITH_TIMEOUT(pressed(first), 0u, wait_ms);
			players->chooseAccount(1, "9");
			QTRY_VERIFY_WITH_TIMEOUT(!f.link->seat_requests().empty(), wait_ms);
			f.link->then([seat](ScriptedLink &link) { link.feed_back({seat, controllers::SeatConfirmed{{0xff, 0, 0}}}); });
			QTRY_COMPARE_WITH_TIMEOUT(players->GetSeats()[1].toMap()["state"].toString(), "ready", wait_ms);
			QVERIFY(players->GetSeats()[1].toMap()["keyboard"].toBool());
			session.HandleKeyboardEvent(&up);
			session.HandleKeyboardEvent(&down);
			QTRY_VERIFY_WITH_TIMEOUT(pressed(seat), wait_ms);
			QCOMPARE(pressed(first), 0u);
			// The window loses the focus, and with it the release
			session.ReleaseKeys();
			QTRY_COMPARE_WITH_TIMEOUT(pressed(seat), 0u, wait_ms);
			session.HandleKeyboardEvent(&down);
			QTRY_VERIFY_WITH_TIMEOUT(pressed(seat), wait_ms);
			players->leave(1);
			QTRY_COMPARE_WITH_TIMEOUT(pressed(seat), 0u, wait_ms);
			session.HandleKeyboardEvent(&up);
			session.HandleKeyboardEvent(&down);
			QTRY_VERIFY_WITH_TIMEOUT(pressed(first), wait_ms);
		}

		// Their keys are theirs while player one still holds the button that closed the menu
		void TheMenuLeavesTheKeyboardPlayersKeysAlone()
		{
			Fixture f;
			VirtualPad one(0x045e, 0x0b13);
			if(!one.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(Here({&one}));
			f.info.keyboard_controller_enabled = true;
			f.info.key_map = {{Qt::Key_Z, CHIAKI_CONTROLLER_BUTTON_CROSS}};
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			session.Start();
			QVERIFY(Join(f, session, 1, CouchSeats::keyboard, "9"));
			QKeyEvent down(QEvent::KeyPress, Qt::Key_Z, Qt::NoModifier), up(QEvent::KeyRelease, Qt::Key_Z, Qt::NoModifier);
			session.HandleKeyboardEvent(&down);
			QTRY_VERIFY_WITH_TIMEOUT(Last(f, 1).buttons, wait_ms);
			session.BlockInput(true);
			QTRY_VERIFY_WITH_TIMEOUT(!Last(f, 1).buttons, wait_ms);
			one.SetButton(0, true);
			QTRY_VERIFY(session.controllers[one.Id()]->GetState().state().buttons);
			session.BlockInput(false);
			// The one from before the menu is forgotten
			QVERIFY(!session.KeyboardState().state().buttons);
			session.HandleKeyboardEvent(&up);
			session.HandleKeyboardEvent(&down);
			session.SendFeedbackState();
			QVERIFY(session.KeyboardState().state().buttons);
			QTRY_VERIFY_WITH_TIMEOUT(Last(f, 1).buttons, wait_ms);
			QCOMPARE(Last(f, 0).buttons, 0u);
		}

		void KeysThatTypeOnTheConsoleAreNoPlayer()
		{
			Fixture f;
			VirtualPad one(0x045e, 0x0b13);
			if(!one.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(Here({&one}));
			f.info.keyboard_controller_enabled = f.info.keyboard_types = true;
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			session.Start();
			QTRY_VERIFY_WITH_TIMEOUT(session.GetPlayers()->IsAvailable(), wait_ms);
			const QVariantList options = session.GetPlayers()->controllerOptions(1);
			QCOMPARE(options.size(), 1);
			QCOMPARE(options[0].toMap()["id"].toInt(), one.Id());
		}

		void AControllerThatIsKeptForAPlayer_data()
		{
			QTest::addColumn<int>("place");
			QTest::newRow("first") << 0;
			QTest::newRow("between") << 1;
			QTest::newRow("last") << 2;
		}

		void AControllerThatIsKeptForAPlayer()
		{
			QFETCH(int, place);
			Fixture f;
			std::unique_ptr<VirtualPad> pads[3];
			for(int i = 0; i < 3; i++)
				pads[i] = i == place ? std::make_unique<VirtualPad>(0x054c, 0x0ce6) : std::make_unique<VirtualPad>(0x045e, 0x0b13);
			if(!pads[0]->IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(Here({pads[0].get(), pads[1].get(), pads[2].get()}));
			f.info.player_controllers = {{1, "0x054c:0x0ce6"}};
			StreamSession session(f.info);
			QSet<int> others;
			for(int i = 0; i < 3; i++)
				if(i != place)
					others.insert(pads[i]->Id());
			QCOMPARE(session.playing, others);
			QCOMPARE(session.GetPlayers()->couch.Asking(), -1);
		}

		// SDL can list one controller twice, as with Steam or by cable and Bluetooth
		void ACopyOfAPlayersControllerStaysOut()
		{
			Fixture f;
			VirtualPad one(0x045e, 0x0b13), two(0x054c, 0x09cc), copy(0x054c, 0x09cc);
			if(!two.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(Here({&one, &two, &copy}));
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			session.Start();
			QVERIFY(Join(f, session, 1, two.Id(), "9"));
			const auto both = [&](int button, bool down) { two.SetButton(button, down); copy.SetButton(button, down); };
			for(int i = 0; i < 3; i++)
			{
				QCOMPARE(session.playing, QSet<int>({one.Id(), copy.Id()}));
				both(0, true);
				QTRY_VERIFY_WITH_TIMEOUT(Last(f, 1).buttons, wait_ms);
				both(0, false);
				QTRY_VERIFY_WITH_TIMEOUT(!Last(f, 1).buttons, wait_ms);
			}
			QCOMPARE(session.playing, QSet<int>({one.Id()}));
			both(1, true);
			QTRY_VERIFY_WITH_TIMEOUT(Last(f, 1).buttons, wait_ms);
			QCOMPARE(Last(f, 0).buttons, 0u);
			both(1, false);
			// It is the other player's light too
			copy.led = -1;
			const auto light = [&f](int blue) {
				f.link->then([blue](ScriptedLink &link) { link.feed_back({controllers::SeatNumber::first(), controllers::Lightbar{{0, 0, static_cast<uint8_t>(blue)}}}); });
			};
			light(0x11);
			QTRY_COMPARE_WITH_TIMEOUT(session.led_color[2], 0x11, wait_ms);
			QCoreApplication::processEvents();
			QCOMPARE(copy.led, -1);
			for(const QVariant &option : session.GetPlayers()->controllerOptions(2))
				QVERIFY(option.toMap()["id"].toInt() != copy.Id());

			// It isn't one after all
			copy.SetButton(2, true);
			QTRY_COMPARE_WITH_TIMEOUT(session.playing, QSet<int>({one.Id(), copy.Id()}), wait_ms);
			QCOMPARE(copy.led, 0x000011);
			copy.SetButton(2, false);
			QTRY_VERIFY(!session.controllers[copy.Id()]->GetState().state().buttons);
			both(3, true);
			QTRY_VERIFY_WITH_TIMEOUT(Last(f, 0).buttons && Last(f, 1).buttons, wait_ms);
		}

		// Pulling the cable leaves the one over Bluetooth
		void APlayerGoesOnWithTheCopy()
		{
			Fixture f;
			VirtualPad one(0x045e, 0x0b13);
			auto two = std::make_unique<VirtualPad>(0x054c, 0x09cc);
			VirtualPad copy(0x054c, 0x09cc, "Other test pad");
			if(!two->IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(Here({&one, two.get(), &copy}));
			// Only one connection reports the last button
			char *mapping = SDL_GetGamepadMappingForID(copy.Id());
			const QByteArray fewer = QByteArray(mapping).replace("dpright:b14,", "");
			SDL_free(mapping);
			QVERIFY(SDL_SetGamepadMapping(copy.Id(), fewer.constData()));
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			StreamPlayers *players = session.GetPlayers();
			session.Start();
			QVERIFY(Join(f, session, 1, two->Id(), "9"));
			const uint32_t more = session.controllers[two->Id()]->GetButtons() & ~session.controllers[copy.Id()]->GetButtons();
			QCOMPARE(more, uint32_t(CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT));
			for(int i = 0; i < 3; i++)
			{
				for(VirtualPad *pad : {two.get(), &copy})
					pad->SetButton(0, true);
				QTRY_VERIFY_WITH_TIMEOUT(Last(f, 1).buttons, wait_ms);
				for(VirtualPad *pad : {two.get(), &copy})
					pad->SetButton(0, false);
				QTRY_VERIFY_WITH_TIMEOUT(!Last(f, 1).buttons, wait_ms);
			}
			QCOMPARE(session.playing, QSet<int>({one.Id()}));
			two->SetButton(14, true);
			QTRY_COMPARE_WITH_TIMEOUT(Last(f, 1).buttons, more, wait_ms);
			QVERIFY(!players->twins.Waiting());
			two->SetButton(14, false);

			const size_t asked = f.link->seat_requests().size();
			two.reset();
			QTRY_COMPARE(session.controllers.size(), 2);
			QCOMPARE(players->GetSeats()[1].toMap()["state"].toString(), "ready");
			QCOMPARE(session.playing, QSet<int>({one.Id()}));
			copy.SetButton(1, true);
			QTRY_VERIFY_WITH_TIMEOUT(Last(f, 1).buttons & CHIAKI_CONTROLLER_BUTTON_MOON, wait_ms);
			QCOMPARE(Last(f, 0).buttons, 0u);
			QCOMPARE(f.link->seat_requests().size(), asked);
			QCOMPARE(copy.player, 1);
		}

		// Options on it, as long as the list is open, but not on the one that opened it
		void OptionsChoosesFromTheList()
		{
			Fixture f;
			VirtualPad one(0x045e, 0x0b13), two(0x054c, 0x09cc), three(0x054c, 0x0ce6);
			if(!three.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(Here({&one, &two, &three}));
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			StreamPlayers *players = session.GetPlayers();
			session.Start();
			QTRY_VERIFY_WITH_TIMEOUT(players->IsAvailable(), wait_ms);
			session.BlockInput(true);
			const auto holds = [&](const VirtualPad &pad) { return session.controllers[pad.Id()]->GetState().state().buttons != 0; };
			one.SetButton(0, true);
			QTRY_VERIFY(holds(one));
			players->SetPicking(1);
			one.SetButton(0, false);
			QTRY_VERIFY(!holds(one));
			one.SetButton(6, true);
			QTRY_VERIFY(holds(one));
			QVERIFY(!players->claims.Waiting());
			one.SetButton(6, false);
			QTRY_VERIFY(!holds(one));
			QCOMPARE(players->GetPicking(), 1);

			// Sooner it would count as the same press
			QTest::qWait(MirroredClaims::window_us / 1000 + 20);
			two.SetButton(6, true);
			QTRY_COMPARE_WITH_TIMEOUT(players->GetChoosingSeat(), 1, wait_ms);
			QCOMPARE(players->GetPicking(), -1);
			QCOMPARE(session.playing, QSet<int>({one.Id(), three.Id()}));
			players->chooseAccount(1, "9");
			QCOMPARE(players->GetPicking(), -1);
			// Another player's stays theirs
			players->SetPicking(2);
			QCOMPARE(players->GetPicking(), 2);
			two.SetButton(6, false);
			QTRY_VERIFY(!holds(two));
			players->SetPicking(-1);
			players->SetPicking(2);
			two.SetButton(6, true);
			QTRY_VERIFY(holds(two));
			QTRY_VERIFY(!players->claims.Waiting());
			QCOMPARE(players->GetPicking(), 2);
			players->leave(1);

			// Nor from the list of someone who plays and could trade
			QVERIFY(Join(f, session, 1, two.Id(), "9") && Join(f, session, 2, three.Id(), "8"));
			two.SetButton(6, false);
			QTRY_VERIFY(!holds(two));
			players->SetPicking(2);
			QCOMPARE(players->GetPicking(), 2);
			QTest::qWait(MirroredClaims::window_us / 1000 + 20);
			two.SetButton(6, true);
			QTRY_VERIFY(holds(two));
			QTRY_VERIFY(!players->claims.Waiting());
			QCOMPARE(players->GetPicking(), 2);
			QCOMPARE(players->couch.Routed(1), two.Id());
		}

		// Two of a kind that press the same at the same time, until one of them doesn't
		void PlayerOnesOnlyControllerIsHardlyACopy_data()
		{
			QTest::addColumn<bool>("held");
			QTest::newRow("tapped") << false;
			QTest::newRow("held") << true;
		}

		void PlayerOnesOnlyControllerIsHardlyACopy()
		{
			QFETCH(bool, held);
			Fixture f;
			VirtualPad one(0x054c, 0x09cc), two(0x054c, 0x09cc);
			if(!two.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(Here({&one, &two}));
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			StreamPlayers *players = session.GetPlayers();
			session.Start();
			QVERIFY(Join(f, session, 1, two.Id(), "9"));
			const auto tap = [&](std::initializer_list<VirtualPad *> pads, int button) { return Tap(session, pads, button); };
			const auto presses = [&](uint32_t button) { return Presses(f, button); };
			for(int i = 0; i < ControllerTwins::needed_for_only; i++)
			{
				QCOMPARE(session.playing, QSet<int>({one.Id()}));
				QVERIFY(tap({&one, &two}, 0));
			}
			QCOMPARE(session.playing, QSet<int>());
			// It is player one's again, and the press isn't lost
			if(held)
				one.SetButton(1, true);
			else
				QVERIFY(tap({&one}, 1));
			QTRY_COMPARE_WITH_TIMEOUT(session.playing, QSet<int>({one.Id()}), wait_ms);
			QTRY_COMPARE_WITH_TIMEOUT(presses(CHIAKI_CONTROLLER_BUTTON_MOON), 1, wait_ms);
			QTRY_COMPARE_WITH_TIMEOUT(session.late_buttons, 0u, wait_ms);
			if(held)
			{
				// What is sent next still has it
				one.SetAxis(0, 20000);
				QTRY_VERIFY_WITH_TIMEOUT(Last(f, 0).left_x > 8000, wait_ms);
				QCOMPARE(Last(f, 0).buttons, uint32_t(CHIAKI_CONTROLLER_BUTTON_MOON));
				QCOMPARE(presses(CHIAKI_CONTROLLER_BUTTON_MOON), 1);
				one.SetButton(1, false);
			}
			QTRY_COMPARE_WITH_TIMEOUT(Last(f, 0).buttons, 0u, wait_ms);
			QVERIFY(tap({&one}, 1));
			QTRY_COMPARE_WITH_TIMEOUT(presses(CHIAKI_CONTROLLER_BUTTON_MOON), 2, wait_ms);
			QCOMPARE(Last(f, 1).buttons, 0u);

			// A new one like a player's, until they are told apart
			VirtualPad three(0x054c, 0x09cc);
			QTRY_COMPARE_WITH_TIMEOUT(players->GetNewController(), three.Id(), wait_ms);
			QVERIFY(players->IsNewControllerUnsure());
			players->SetQuestionOpen(true);
			QVERIFY(tap({&three}, 14));
			QTRY_VERIFY_WITH_TIMEOUT(!players->IsNewControllerUnsure(), wait_ms);
			players->newControllerNotNow();
			VirtualPad other(0x045e, 0x0b13);
			QTRY_COMPARE_WITH_TIMEOUT(players->GetNewController(), other.Id(), wait_ms);
			QVERIFY(!players->IsNewControllerUnsure());
		}

		// Both of player one's are like the other player's: the last one stays longer
		void PlayerOnesTwoControllersDontGoTogether()
		{
			Fixture f;
			VirtualPad one(0x054c, 0x09cc), more(0x054c, 0x09cc), two(0x054c, 0x09cc);
			if(!two.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(Here({&one, &more, &two}));
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			session.Start();
			QVERIFY(Join(f, session, 1, two.Id(), "9"));
			for(int i = 0; i < ControllerTwins::needed_for_only; i++)
			{
				QCOMPARE(session.playing.size(), i < ControllerTwins::needed ? 2 : 1);
				QVERIFY(Tap(session, {&one, &more, &two}, 0));
			}
			QCOMPARE(session.playing, QSet<int>());
		}

		// The same DualSense a second time: the microphone isn't that player's
		void ACopyHasNoMuteLight()
		{
			Fixture f;
			VirtualPad one(0x045e, 0x0b13), two(0x054c, 0x0ce6), copy(0x054c, 0x0ce6);
			if(!copy.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(Here({&one, &two, &copy}));
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			session.allow_unmute = session.mic_connected = true;
			session.Start();
			QVERIFY(Join(f, session, 1, two.Id(), "9"));
			if(!session.GetMuted())
				session.ToggleMute();
			QTRY_COMPARE(copy.mic_light, 1);
			for(int i = 0; i < ControllerTwins::needed; i++)
				QVERIFY(Tap(session, {&two, &copy}, 0));
			QVERIFY(session.GetPlayers()->IsSeated(copy.Id()));
			QCOMPARE(copy.mic_light, 0);
			session.ToggleMute();
			session.ToggleMute();
			QVERIFY(session.GetMuted());
			QCOMPARE(copy.mic_light, 0);
			QCOMPARE(two.mic_light, 0);
			// Player one's after all, with the microphone as it is now
			QVERIFY(Tap(session, {&copy}, 1));
			QTRY_VERIFY_WITH_TIMEOUT(session.playing.contains(copy.Id()), wait_ms);
			QCOMPARE(copy.mic_light, 1);

			// A question for another player lies under something else
			StreamPlayers *players = session.GetPlayers();
			players->chooseController(2, copy.Id());
			QVERIFY(players->MayNavigate(copy.Id()) && !players->MayNavigate(one.Id()));
			QSignalSpy changed(players, &StreamPlayers::NavigatorsChanged);
			players->SetCovered(true);
			QVERIFY(!players->MayNavigate(copy.Id()) && players->MayNavigate(one.Id()));
			players->SetCovered(false);
			QVERIFY(players->MayNavigate(copy.Id()) && !players->MayNavigate(one.Id()));
			QCOMPARE(changed.size(), 2);
		}

		// One that was taken while there was another is player one's only one now
		void ACopyIsPlayerOnesAgainWhenTheOtherLeaves()
		{
			Fixture f;
			auto xbox = std::make_unique<VirtualPad>(0x045e, 0x0b13);
			VirtualPad one(0x054c, 0x09cc), two(0x054c, 0x09cc);
			if(!two.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(Here({xbox.get(), &one, &two}));
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			session.Start();
			QVERIFY(Join(f, session, 1, two.Id(), "9"));
			for(int i = 0; i <= ControllerTwins::needed; i++)
				QVERIFY(Tap(session, {&one, &two}, 0));
			QCOMPARE(session.playing, QSet<int>({xbox->Id()}));
			xbox.reset();
			QTRY_COMPARE(session.controllers.size(), 2);
			QTRY_COMPARE(session.playing, QSet<int>({one.Id()}));
		}

		void ThePressThatClosesTheMenuStaysThere()
		{
			Fixture f;
			VirtualPad one(0x054c, 0x09cc), two(0x054c, 0x09cc);
			if(!two.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(Here({&one, &two}));
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			session.Start();
			QVERIFY(Join(f, session, 1, two.Id(), "9"));
			QCOMPARE(session.unblocked_at, 0u);
			for(int i = 0; i < ControllerTwins::needed_for_only; i++)
				QVERIFY(Tap(session, {&one, &two}, 0));
			QCOMPARE(session.playing, QSet<int>());
			session.BlockInput(true);
			one.SetButton(1, true);
			QTRY_VERIFY(Holds(session, one));
			session.BlockInput(false);
			QTRY_COMPARE_WITH_TIMEOUT(session.playing, QSet<int>({one.Id()}), wait_ms);
			one.SetButton(1, false);
			QTRY_VERIFY(!Holds(session, one));
			// The next ones arrive once each, after anything that was sent before
			QVERIFY(Tap(session, {&one}, 3));
			QTRY_COMPARE_WITH_TIMEOUT(Presses(f, CHIAKI_CONTROLLER_BUTTON_PYRAMID), 1, wait_ms);
			QCOMPARE(Presses(f, CHIAKI_CONTROLLER_BUTTON_MOON), 0);
			QVERIFY(Tap(session, {&one}, 1));
			QTRY_COMPARE_WITH_TIMEOUT(Presses(f, CHIAKI_CONTROLLER_BUTTON_MOON), 1, wait_ms);
			QTRY_COMPARE_WITH_TIMEOUT(Last(f, 0).buttons, 0u, wait_ms);
			QCOMPARE(Presses(f, CHIAKI_CONTROLLER_BUTTON_MOON), 1);
		}

		void ASecondLatePressLastsAsLong()
		{
			Fixture f;
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			session.Start();
			QTRY_VERIFY_WITH_TIMEOUT(session.GetPlayers()->IsAvailable(), wait_ms);
			// Long enough for a busy computer
			session.late_timer->setInterval(2000);
			session.PressLate(1, CHIAKI_CONTROLLER_BUTTON_MOON);
			QTRY_VERIFY(session.late_timer->remainingTime() < 1000);
			session.PressLate(1, CHIAKI_CONTROLLER_BUTTON_BOX);
			QVERIFY(session.late_timer->remainingTime() > 1000);
			QCOMPARE(session.late_buttons, uint32_t(CHIAKI_CONTROLLER_BUTTON_MOON | CHIAKI_CONTROLLER_BUTTON_BOX));
			session.late_timer->start(0);
			QTRY_COMPARE(session.late_buttons, 0u);
			QTRY_VERIFY_WITH_TIMEOUT(Presses(f, CHIAKI_CONTROLLER_BUTTON_BOX) == 1 && !Last(f, 0).buttons, wait_ms);
			QCOMPARE(Presses(f, CHIAKI_CONTROLLER_BUTTON_MOON), 1);
			// The stream ends while one is pressed
			session.PressLate(1, CHIAKI_CONTROLLER_BUTTON_MOON);
			session.Stop();
			QTRY_COMPARE(session.late_buttons, 0u);
			session.PressLate(1, CHIAKI_CONTROLLER_BUTTON_MOON);
		}

		// Nor the one that opened it a second time
		void ACopyOfTheOneThatOpenedTheListIsNotChosen()
		{
			Fixture f;
			VirtualPad one(0x054c, 0x09cc), copy(0x054c, 0x09cc);
			if(!copy.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(Here({&one, &copy}));
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			StreamPlayers *players = session.GetPlayers();
			session.Start();
			QTRY_VERIFY_WITH_TIMEOUT(players->IsAvailable(), wait_ms);
			session.BlockInput(true);
			const auto holds = [&](const VirtualPad &pad) { return session.controllers[pad.Id()]->GetState().state().buttons != 0; };
			one.SetButton(0, true);
			QTRY_VERIFY(holds(one));
			players->SetPicking(1);
			const auto both = [&](int button, bool down) {
				one.SetButton(button, down);
				copy.SetButton(button, down);
				return QTest::qWaitFor([&] { return holds(one) == down && holds(copy) == down; }, wait_ms);
			};
			QVERIFY(both(0, true) && both(0, false) && both(6, true));
			QTRY_VERIFY(!players->claims.Waiting());
			QCOMPARE(players->GetPicking(), 1);
		}

		void SettingsApplyDuringTheStream()
		{
			Fixture f;
			VirtualPad one(0x054c, 0x0ce6), two(0x054c, 0x0ce6), edge(0x054c, 0x0df2);
			if(!edge.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(Here({&one, &two, &edge}));
			const auto first = controllers::SeatNumber::first(), seat = *controllers::SeatNumber::create(1);
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			session.Start();
			QVERIFY(Join(f, session, 1, two.Id(), "9"));
			const auto save = [&](const char *key, const QVariant &value) {
				f.settings->SetControllerPreference("0x054c:0x0ce6", key, value);
				session.SetControllerPreferences(f.settings->GetAllControllerPreferences());
			};
			// With something after it that always arrives
			const auto effect = [&](int color) {
				f.link->then([=](ScriptedLink &link) {
					controllers::TriggerEffects effects;
					effects.left.mode = effects.right.mode = 0x21;
					link.feed_back({first, effects});
					link.feed_back({seat, effects});
					link.feed_back({seat, controllers::Lightbar{{0, 0, static_cast<uint8_t>(color)}}});
				});
				return QTest::qWaitFor([&] { return two.led == color; }, wait_ms);
			};
			QVERIFY(effect(1));
			QTRY_COMPARE(one.trigger, 0x21);
			QCOMPARE(two.trigger, 0x21);
			QCOMPARE(edge.trigger, 0x21);
			save("trigger_strength", static_cast<int>(TriggerStrength::Off));
			QCOMPARE(one.trigger, 0x05);
			QCOMPARE(two.trigger, 0x05);
			// Another kind has its own strength
			QCOMPARE(edge.trigger, 0x21);
			// Nothing is released again for another setting
			one.trigger = -1;
			save("nickname", "Blue");
			QCOMPARE(one.trigger, -1);
			QVERIFY(effect(2));
			QCOMPARE(two.trigger, 0x05);
			// The same as the console has it
			save("trigger_strength", static_cast<int>(TriggerStrength::Strong));
			session.GetPlayers()->SetTriggersOn(false);
			QVERIFY(effect(3));
			QCOMPARE(two.trigger, 0x05);

			two.SetAxis(0, 12000);
			QTRY_VERIFY_WITH_TIMEOUT(Last(f, 1).left_x > 8000, wait_ms);
			save("dead_zone", 50);
			two.SetButton(0, true);
			QTRY_VERIFY_WITH_TIMEOUT(Last(f, 1).buttons, wait_ms);
			QCOMPARE(Last(f, 1).left_x, 0);
		}

		void ASeatKeepsItsTiltWithAnotherController()
		{
			Fixture f;
			VirtualPad one(0x045e, 0x0b13), two(0x054c, 0x09cc), three(0x054c, 0x0ce6);
			if(!three.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(Here({&one, &two, &three}));
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			StreamPlayers *players = session.GetPlayers();
			session.Start();
			QVERIFY(Join(f, session, 1, two.Id(), "9"));
			Controller *before = session.controllers[two.Id()], *after = session.controllers[three.Id()];
			f.link->then([](ScriptedLink &link) { link.feed_back({*controllers::SeatNumber::create(1), controllers::MotionSettings{.tilt_correction = 0}}); });
			QTRY_VERIFY_WITH_TIMEOUT(!before->CorrectsTilt(), wait_ms);
			players->chooseController(1, three.Id());
			QCOMPARE(players->couch.Routed(1), three.Id());
			QVERIFY(!after->CorrectsTilt() && before->CorrectsTilt());
			// The next player starts anew
			players->leave(1);
			QVERIFY(Join(f, session, 1, two.Id(), "9"));
			QVERIFY(before->CorrectsTilt());
		}

		void OneControllerTwiceAsksForOneSeat_data()
		{
			QTest::addColumn<bool>("question");
			QTest::newRow("pressed at once") << false;
			QTest::newRow("while it is asked about") << true;
		}

		void OneControllerTwiceAsksForOneSeat()
		{
			QFETCH(const bool, question);
			Fixture f;
			VirtualPad one(0x045e, 0x0b13), two(0x054c, 0x0ce6);
			if(!two.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(Here({&one, &two}));
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			StreamPlayers *players = session.GetPlayers();
			session.Start();
			QVERIFY(Join(f, session, 1, two.Id(), "9"));
			VirtualPad three(0x054c, 0x09cc), copy(0x054c, 0x09cc);
			QTRY_COMPARE(session.controllers.size(), 4);
			if(question)
				QTRY_VERIFY(players->GetNewController() >= 0);
			// Options
			three.SetButton(6, true);
			copy.SetButton(6, true);
			QTRY_COMPARE_WITH_TIMEOUT(players->GetChoosingSeat(), 2, wait_ms);
			QCOMPARE(players->GetSeats()[3].toMap()["state"].toString(), "open");
			QCOMPARE(session.playing, QSet<int>({one.Id()}));
			// Nor is anyone asked about the second one a moment later
			QCOMPARE(players->couch.Asking(), -1);
			QVERIFY(!players->ask_timer.isActive());
		}

		// On a PS4 nobody is asked for an account, so nothing is in front after the first seat is taken
		void OneControllerTwiceTakesOneSeatOnAPs4()
		{
			Fixture f;
			VirtualPad one(0x045e, 0x0b13), two(0x054c, 0x0ce6);
			if(!two.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(Here({&one, &two}));
			f.info.target = CHIAKI_TARGET_PS4_10;
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			StreamPlayers *players = session.GetPlayers();
			session.Start();
			QTRY_VERIFY_WITH_TIMEOUT(players->IsAvailable(), wait_ms);
			const auto open = [&](int seat) { return players->GetSeats()[seat].toMap()["state"].toString() == "open"; };
			players->chooseController(1, two.Id());
			QVERIFY(!open(1));
			// Their presses come some milliseconds apart
			for(int round = 0; round < 10; round++)
			{
				{
					VirtualPad three(0x054c, 0x09cc), copy(0x054c, 0x09cc);
					QTRY_COMPARE(session.controllers.size(), 4);
					three.SetButton(6, true);
					QTest::qWait(8);
					copy.SetButton(6, true);
					QTRY_VERIFY_WITH_TIMEOUT(!open(2), wait_ms);
					QTest::qWait(250);
					QVERIFY2(open(3), qPrintable(QString("round %1").arg(round)));
					players->leave(2);
					QTRY_VERIFY_WITH_TIMEOUT(open(2), wait_ms);
				}
				QTRY_COMPARE(session.controllers.size(), 2);
			}
		}

		// The right stick stands in for a gyro and a touchpad for every player, also while it is held still
		void EveryPlayersStickTurnsAndTouches()
		{
			Fixture f;
			VirtualPad one(0x054c, 0x0ce6), two(0x045e, 0x0b13);
			if(!two.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(Here({&one, &two}));
			f.info.stick_touch_button = CHIAKI_CONTROLLER_BUTTON_CROSS;
			f.info.stick_gyro_button = CHIAKI_CONTROLLER_BUTTON_MOON;
			f.info.stick_gyro_mode = StickGyroMode::WhileHeld;
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			session.Start();
			QVERIFY(Join(f, session, 1, two.Id(), "9"));
			QVERIFY(!session.GetPlayers()->stick_timer.isActive());

			two.SetButton(0, true);
			two.SetAxis(2, 30000);
			QTRY_VERIFY_WITH_TIMEOUT(Last(f, 1).touches[0].id >= 0, wait_ms);
			QCOMPARE(Last(f, 1).right_x, 0);
			QVERIFY(Last(f, 0).touches[0].id < 0);
			two.SetButton(0, false);
			two.SetAxis(2, 0);
			QTRY_VERIFY_WITH_TIMEOUT(Last(f, 1).touches[0].id < 0, wait_ms);

			two.SetButton(1, true);
			two.SetAxis(2, 30000);
			QTRY_VERIFY_WITH_TIMEOUT(Last(f, 1).gyro_y != 0, wait_ms);
			const float before = Last(f, 1).orient_y;
			QTRY_VERIFY_WITH_TIMEOUT(Last(f, 1).orient_y != before, wait_ms);
			QCOMPARE(Last(f, 0).gyro_y, 0.0f);
			// Nothing turns while the menu is open
			session.BlockInput(true);
			QTRY_VERIFY(!session.GetPlayers()->stick_timer.isActive());
			session.BlockInput(false);
			two.SetButton(1, false);
			two.SetAxis(2, 0);
		}

		void EveryPlayerHasTheirOwnButtons()
		{
			Fixture f;
			VirtualPad one(0x054c, 0x0ce6), two(0x045e, 0x0b13);
			if(!two.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(Here({&one, &two}));
			ControllerInputs swapped = PlayerButtons::Standard();
			swapped["a"] = {"b"};
			swapped["b"] = {"a"};
			f.settings->SetPlayerButtons(0, PlayerButtons::Saved(swapped));
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			session.Start();
			QVERIFY(Join(f, session, 1, two.Id(), "9"));
			constexpr uint32_t cross = CHIAKI_CONTROLLER_BUTTON_CROSS, circle = CHIAKI_CONTROLLER_BUTTON_MOON;

			// Player one's Cross is Circle for them
			one.SetButton(0, true);
			QTRY_COMPARE_WITH_TIMEOUT(Last(f, 0).buttons, circle, wait_ms);
			one.SetButton(0, false);
			QTRY_COMPARE_WITH_TIMEOUT(Last(f, 0).buttons, 0u, wait_ms);
			one.SetButton(1, true);
			QTRY_COMPARE_WITH_TIMEOUT(Last(f, 0).buttons, cross, wait_ms);
			one.SetButton(1, false);
			QTRY_COMPARE_WITH_TIMEOUT(Last(f, 0).buttons, 0u, wait_ms);

			// Player two plays with the controller's
			two.SetButton(0, true);
			QTRY_COMPARE_WITH_TIMEOUT(Last(f, 1).buttons, cross, wait_ms);
			two.SetButton(0, false);
			QTRY_COMPARE_WITH_TIMEOUT(Last(f, 1).buttons, 0u, wait_ms);

			// and is given buttons of their own during the stream: Cross pulls R2 and nothing else
			ControllerInputs trigger = PlayerButtons::Standard();
			trigger.remove("a");
			trigger["righttrigger"] = {"a"};
			f.settings->SetPlayerButtons(1, PlayerButtons::Saved(trigger));
			two.SetButton(0, true);
			QTRY_COMPARE_WITH_TIMEOUT(Last(f, 1).r2, uint8_t(255), wait_ms);
			QCOMPARE(Last(f, 1).buttons, 0u);
			QCOMPARE(Last(f, 0).r2, uint8_t(0));
			two.SetButton(0, false);
			QTRY_COMPARE_WITH_TIMEOUT(Last(f, 1).r2, uint8_t(0), wait_ms);

			// Back to the controller's
			f.settings->SetPlayerButtons(1, {});
			two.SetButton(0, true);
			QTRY_COMPARE_WITH_TIMEOUT(Last(f, 1).buttons, cross, wait_ms);
			QCOMPARE(Last(f, 1).r2, uint8_t(0));
			two.SetButton(0, false);
		}

		void OptionsClaimsASeatWhateverItsButtonDoes()
		{
			Fixture f;
			VirtualPad one(0x054c, 0x0ce6), two(0x045e, 0x0b13);
			if(!two.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(Here({&one, &two}));
			// Options presses nothing for every player
			ControllerInputs without = PlayerButtons::Standard();
			without.remove("start");
			for(int seat = 0; seat < PlayerButtons::players; seat++)
				f.settings->SetPlayerButtons(seat, PlayerButtons::Saved(without));
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			session.Start();
			StreamPlayers *players = session.GetPlayers();
			QTRY_VERIFY_WITH_TIMEOUT(players->IsAvailable(), wait_ms);
			players->SetPicking(1);
			two.SetButton(6, true);
			QTRY_COMPARE_WITH_TIMEOUT(players->GetChoosingSeat(), 1, wait_ms);
			two.SetButton(6, false);
		}

		void EverySeatHasItsTiltAndLight()
		{
			Fixture f;
			VirtualPad one(0x045e, 0x0b13), two(0x054c, 0x09cc);
			if(!two.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(Here({&one, &two}));
			f.info.target = CHIAKI_TARGET_PS4_10;
			const auto first = controllers::SeatNumber::first(), seat = *controllers::SeatNumber::create(1);
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			StreamPlayers *players = session.GetPlayers();
			session.Start();
			QTRY_VERIFY_WITH_TIMEOUT(players->IsAvailable(), wait_ms);
			Controller *pad = session.controllers[two.Id()], *host = session.controllers[one.Id()];
			players->chooseController(1, two.Id());
			QTRY_VERIFY_WITH_TIMEOUT(!f.link->seat_requests().empty(), wait_ms);
			two.led = -1;
			f.link->then([seat](ScriptedLink &link) { link.join(seat, {}); });
			QTRY_COMPARE_WITH_TIMEOUT(players->GetSeats()[1].toMap()["state"].toString(), "tv", wait_ms);
			// No colour yet isn't black
			QCOMPARE(two.led, -1);

			f.link->then([first](ScriptedLink &link) { link.feed_back({first, controllers::MotionSettings{.tilt_correction = 0}}); });
			QTRY_VERIFY_WITH_TIMEOUT(!host->CorrectsTilt(), wait_ms);
			QVERIFY(pad->CorrectsTilt());
			players->leave(1);
			QVERIFY(!pad->CorrectsTilt());
			f.link->then([first](ScriptedLink &link) { link.feed_back({first, controllers::MotionSettings{.tilt_correction = 1}}); });
			QTRY_VERIFY_WITH_TIMEOUT(host->CorrectsTilt() && pad->CorrectsTilt(), wait_ms);
		}

		// A DualSense player one doesn't play with can take the audio device's haptics away, and give them back
		void AnotherDualSenseInASeatTakesTheHaptics()
		{
			Fixture f;
			VirtualPad one(0x054c, 0x0ce6), two(0x045e, 0x0b13);
			if(!two.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(Here({&one, &two}));
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			StreamPlayers *players = session.GetPlayers();
			session.Start();
			QVERIFY(Join(f, session, 1, two.Id(), "9"));
			VirtualPad other(0x054c, 0x0ce6);
			QTRY_COMPARE(session.controllers.size(), 3);
			session.StopWaveform();
			QCOMPARE(session.playing, QSet<int>({one.Id()}));
			AudioDevice::Options options;
			options.spec = {SDL_AUDIO_S16, 2, 48000};
			if(!session.haptics_output.IsOpen())
				QVERIFY(session.haptics_output.Open(options));
			session.haptics_name = "DualSense Wireless Controller";

			players->chooseController(2, other.Id());
			QCOMPARE(session.playing, QSet<int>({one.Id()}));
			QVERIFY(!session.haptics_output.IsOpen());
			QCoreApplication::processEvents();
			session.StopWaveform();
			const auto tried = session.haptics_retry_generation;
			players->leave(2);
			QCOMPARE(session.playing, QSet<int>({one.Id()}));
			// Right then, and not with what a controller that was just connected starts later
			QCoreApplication::processEvents();
			QCOMPARE(session.haptics_retry_generation, tried + 1);
		}

		// What one player's controller plays never goes on once it has another player, or none
		void NothingPlaysOnWhenAControllerChangesHands()
		{
			Fixture f;
			VirtualPad one(0x045e, 0x0b13), two(0x045e, 0x0b12), dualsense(0x054c, 0x0ce6);
			if(!dualsense.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(Here({&one, &two, &dualsense}));
			f.info.rumble_haptics_intensity = RumbleHapticsIntensity::Normal;
			const auto first = controllers::SeatNumber::first(), second = *controllers::SeatNumber::create(1), third = *controllers::SeatNumber::create(2);
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			StreamPlayers *players = session.GetPlayers();
			session.allow_unmute = session.mic_connected = true;
			session.Start();
			QTRY_VERIFY_WITH_TIMEOUT(players->IsAvailable(), wait_ms);
			f.link->then([first](ScriptedLink &link) { link.feed_back({first, controllers::Rumble{200, 200}}); });
			QTRY_VERIFY_WITH_TIMEOUT(one.rumble && two.rumble, wait_ms);
			// The first player's
			players->chooseController(1, two.Id());
			QCOMPARE(two.rumble, 0);
			QVERIFY(one.rumble);
			QVERIFY(Join(f, session, 1, two.Id(), "9"));
			if(!session.GetMuted())
				session.ToggleMute();
			QTRY_VERIFY(dualsense.mic_light == 1);
			QVERIFY(Join(f, session, 2, dualsense.Id(), "8"));
			QCOMPARE(dualsense.mic_light, 0);

			f.link->then([second, third](ScriptedLink &link) {
				link.feed_back({second, controllers::Rumble{90, 90}});
				controllers::TriggerEffects effects;
				effects.left.mode = effects.right.mode = 0x21;
				link.feed_back({third, effects});
			});
			QTRY_VERIFY_WITH_TIMEOUT(two.rumble, wait_ms);
			QTRY_COMPARE_WITH_TIMEOUT(dualsense.trigger, 0x21, wait_ms);
			players->leave(2);
			QCOMPARE(dualsense.trigger, 0x05);
			// Not to the one that is the first player's again
			players->leave(1);
			QCOMPARE(two.rumble, 0);

			// Their haptics play as rumble, and only there
			QVERIFY(Join(f, session, 1, two.Id(), "9"));
			f.link->then([first](ScriptedLink &link) { link.feed_back({first, controllers::Rumble{0, 0}}); });
			QTRY_COMPARE_WITH_TIMEOUT(one.rumble, 0, wait_ms);
			f.link->then([second](ScriptedLink &link) {
				std::vector<std::int16_t> wave(2 * 1000);
				for(size_t i = 0; i < wave.size(); i++)
					wave[i] = i / 2 % 30 < 15 ? 20000 : -20000;
				link.feed_back({second, controllers::HapticAudio{std::as_bytes(std::span(wave))}});
			});
			QTRY_VERIFY_WITH_TIMEOUT(two.rumble, wait_ms);
			QCOMPARE(one.rumble, 0);
			QTRY_COMPARE_WITH_TIMEOUT(two.rumble, 0, wait_ms);

			// The end of the stream
			f.link->then([second](ScriptedLink &link) { link.feed_back({second, controllers::Rumble{90, 90}}); });
			QTRY_VERIFY_WITH_TIMEOUT(two.rumble, wait_ms);
			players->SessionOver();
			QCOMPARE(two.rumble, 0);
		}

		// The core empties every seat when the stream is lost, and says so after it started to connect again
		void PlayersComeBackWithTheStream()
		{
			Fixture f;
			ControllerManager *manager = ControllerManager::GetInstance();
			VirtualPad one(0x045e, 0x0b13), two(0x054c, 0x0ce6);
			if(!two.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(manager->GetAvailableControllers().contains(one.Id()) && manager->GetAvailableControllers().contains(two.Id()));
			f.info.player_accounts = {{"9", "Rin"}};
			const auto seat = *controllers::SeatNumber::create(1);
			const auto confirm = [seat](ScriptedLink &link) { link.feed_back({seat, controllers::SeatConfirmed{{0xff, 0, 0}}}); };
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			StreamPlayers *players = session.GetPlayers();
			const auto state = [players] { return players->GetSeats()[1].toMap()["state"].toString(); };
			session.Start();
			QTRY_VERIFY_WITH_TIMEOUT(players->IsAvailable(), wait_ms);
			players->chooseController(1, two.Id());
			players->chooseAccount(1, "9");
			QTRY_COMPARE_WITH_TIMEOUT(f.link->seat_requests().size(), 2u, wait_ms);
			f.link->then(confirm);
			QTRY_COMPARE_WITH_TIMEOUT(state(), "ready", wait_ms);

			play::SessionEvents &events = session;
			events.on_state(play::SessionState::connecting);
			events.on_seat_left(seat);
			QTRY_COMPARE(state(), "rejoining");
			QVERIFY(!players->IsAvailable());
			// Nobody else gets the controller meanwhile, and the menus are everyone's
			QVERIFY(!session.playing.contains(two.Id()));
			QVERIFY(players->MayNavigate(two.Id()));
			QVERIFY(session.ActiveSession()->seats().remove_player(seat));
			events.on_state(play::SessionState::playing);
			QTRY_COMPARE(state(), "joining");
			QTRY_COMPARE_WITH_TIMEOUT(f.link->seat_requests().size(), 5u, wait_ms);
			const auto requests = f.link->seat_requests();
			QVERIFY(requests[3].account == AccountId{9});
			QCOMPARE(requests[4].kind, ScriptedLink::SeatRequest::Kind::join);
			f.link->then(confirm);
			QTRY_COMPARE_WITH_TIMEOUT(state(), "ready", wait_ms);
		}

		void APs4ThatNeverAnswersFreesTheSeat()
		{
			Fixture f;
			ControllerManager *manager = ControllerManager::GetInstance();
			VirtualPad one(0x045e, 0x0b13), two(0x054c, 0x09cc);
			if(!two.IsValid())
				QSKIP("This SDL can't make up controllers");
			QTRY_VERIFY(manager->GetAvailableControllers().contains(one.Id()) && manager->GetAvailableControllers().contains(two.Id()));
			f.info.target = CHIAKI_TARGET_PS4_10;
			f.link->then([](ScriptedLink &link) { link.connect(); });
			StreamSession session(f.info);
			StreamPlayers *players = session.GetPlayers();
			players->routes[1].patience->setInterval(50);
			session.Start();
			QTRY_VERIFY_WITH_TIMEOUT(players->IsAvailable(), wait_ms);
			players->chooseController(1, two.Id());
			QTRY_COMPARE_WITH_TIMEOUT(players->GetSeats()[1].toMap()["state"].toString(), "open", wait_ms);
			QVERIFY(players->GetNotices()[0].toMap()["text"].toString().contains("didn't answer in time"));
			QTRY_COMPARE_WITH_TIMEOUT(f.link->seat_requests().size(), 2u, wait_ms);
			QCOMPARE(f.link->seat_requests().back().kind, ScriptedLink::SeatRequest::Kind::remove);
		}
};

QTEST_MAIN(StreamSessionTest)
#include "streamsession_test.moc"
