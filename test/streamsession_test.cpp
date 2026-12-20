// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "corelibrary.h"
#include "settings.h"
#include "streamsession.h"
#include "virtualpad.h"

#include <libchiaking/testing/play/scripted_link.hpp>

#include <QDateTime>
#include <QDir>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QKeyEvent>
#include <QTest>

#include <array>
#include <mutex>
#include <span>
#include <thread>

#include <SDL3/SDL.h>

#include <array>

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

	// One session on a scripted link, as the backend would run it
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

class StreamSessionTest : public QObject
{
	Q_OBJECT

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

		void TheConsolesKeyboardIsAnswered()
		{
			Fixture f;
			f.link->then([](ScriptedLink &link) {
				link.connect();
				link.open_keyboard("old");
			});
			{
				StreamSession session(f.info);
				QSignalSpy opened(&session, &StreamSession::ConsoleKeyboardOpened);
				session.Start();
				QVERIFY(opened.wait(wait_ms));
				QCOMPARE(opened[0][0].toString(), QString("old"));

				session.finishConsoleKeyboard("new", true);
				QTRY_COMPARE_WITH_TIMEOUT(f.link->count("keyboard_accept"), size_t(1), wait_ms);
				QCOMPARE(f.link->count("keyboard_text"), size_t(1));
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
				QCOMPARE(quit[0][0].value<ChiakiQuitReason>(), CHIAKI_QUIT_REASON_STOPPED);
				QCOMPARE(quit[0][1].toString(), QString("The console could not be reached"));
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

			f.settings->SetPsnAccountId(QByteArray::fromHex("0900000000000000").toBase64());
			f.settings->SetPsnAuthToken("access");
			f.settings->SetPsnRefreshToken("refresh");
			f.settings->SetPsnAuthTokenExpiry(QDateTime::currentDateTime().addSecs(3600).toString(f.settings->GetTimeFormat()));
			QTRY_VERIFY_WITH_TIMEOUT(f.core->PsnUser() != nullptr, wait_ms);
			QCOMPARE(f.core->PsnUser()->account_id().value(), 9u);

			f.settings->SetPsnRefreshToken(QString());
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

		void TheStickTurnsTheConsoleButIsNoTouchpadUntilChosen()
		{
			Fixture f;
			QCOMPARE(f.info.stick_gyro_mode, StickGyroMode::Automatic);
			QCOMPARE(f.info.stick_gyro_button, uint32_t(CHIAKI_CONTROLLER_BUTTON_R3));
			QCOMPARE(f.info.stick_touch_button, 0u);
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

		void AHostWithNoAccountFollowsTheProfileOntoPsn()
		{
			Fixture f;
			const uint8_t bytes[6] = {9, 9, 9, 9, 9, 9};
			const HostMAC mac(bytes);
			f.settings->AddRegisteredHost(RegisteredHost(CHIAKI_TARGET_PS5_1, mac, "Den", QByteArray(16, 'a'), QByteArray(16, 'b'), 2, 0, QString(), QString()));
			QTRY_VERIFY_WITH_TIMEOUT(f.core->FindConsole(mac) != nullptr, wait_ms);

			f.settings->SetPsnAccountId(QByteArray::fromHex("0900000000000000").toBase64());
			f.settings->SetPsnRefreshToken("refresh");
			QTRY_VERIFY_WITH_TIMEOUT(f.core->PsnUser() != nullptr, wait_ms);

			QTRY_VERIFY_WITH_TIMEOUT(f.core->FindConsole(mac)->is_paired_with(*f.core->PsnUser()), wait_ms);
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
			}
		}
};

QTEST_MAIN(StreamSessionTest)
#include "streamsession_test.moc"
