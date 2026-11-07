// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "corelibrary.h"
#include "settings.h"
#include "streamsession.h"

#include <libchiaking/testing/play/scripted_link.hpp>

#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <SDL.h>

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
			core.emplace(&*settings);
			link.emplace(core->Platform().threading(), core->Platform().clock());
			const auto user = core->Chiaki().users().add_home_user(AccountId{account}, "tester");
			info = StreamSessionConnectInfo(&*settings, CHIAKI_TARGET_PS5_1, "192.168.1.20", "Test",
				QByteArray(16, 'a'), QByteArray(16, 'b'), QString(), QString(), false, false, false, false);
			info.core = &*core;
			info.log_file = QString();
			info.hw_decoder = QString();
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
			QVERIFY(SDL_Init(SDL_INIT_AUDIO) == 0);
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
			StreamSession *observed = nullptr;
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
				observed = &session;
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
			Q_UNUSED(observed);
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
				QCOMPARE(failed[0][0].toBool(), true);
				QCOMPARE(quit[0][0].value<ChiakiQuitReason>(), CHIAKI_QUIT_REASON_CTRL_CONNECT_FAILED);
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
};

QTEST_MAIN(StreamSessionTest)
#include "streamsession_test.moc"
