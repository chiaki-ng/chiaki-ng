// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "corelibrary.h"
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
			// At the edge it is a press of the touchpad, which would keep everything blocked
			touch(QEventPoint::Pressed, {1, 50});
			QVERIFY(session.touch_state.state().buttons);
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

		void TheFirstSignInIsKeptAndALateOneAfterSigningOutIsNot()
		{
			Fixture f;
			libchiaking::users::SavedSignIn sign_in{AccountId{9}, "someone", libchiaking::users::Npsso{"n"}};
			const libchiaking::users::SavedSignIn::Time expiry{std::chrono::milliseconds{4102444800000}};
			sign_in.remote_play.emplace(libchiaking::users::BearerToken{"token"}, expiry);
			sign_in.remote_play_refresh.emplace(libchiaking::users::RemotePlayRefreshToken{"refresh"});

			f.core->SignInStarts();
			QVERIFY(f.core->credential_store.save(sign_in));
			QCOMPARE(f.settings->GetPsnRefreshToken(), QString("refresh"));
			QCOMPARE(f.settings->GetPsnAuthToken(), QString("token"));
			QCOMPARE(f.settings->GetPsnAccountId(), QString(QByteArray::fromHex("0900000000000000").toBase64()));
			QCOMPARE(f.settings->GetPsnOnlineId(), QString("someone"));

			f.core->SignOut();
			QVERIFY(f.settings->GetPsnRefreshToken().isEmpty() && f.settings->GetPsnAccountId().isEmpty());
			QVERIFY(f.core->credential_store.save(sign_in));
			QVERIFY(f.settings->GetPsnRefreshToken().isEmpty() && f.settings->GetPsnAccountId().isEmpty());

			f.core->SignInStarts();
			QVERIFY(f.core->credential_store.save(sign_in));
			QCOMPARE(f.settings->GetPsnRefreshToken(), QString("refresh"));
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
