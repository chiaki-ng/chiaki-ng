// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "streamlifecycle.h"

#include <QTest>

using Next = StreamLifecycle::Next;
using Close = StreamLifecycle::Close;
using OnClose = StreamLifecycle::OnClose;

class StreamLifecycleTest : public QObject
{
	Q_OBJECT

	private slots:
		void ARestartIsFollowedByAnotherStream()
		{
			StreamLifecycle stream;
			QVERIFY(stream.Restart());
			QVERIFY(!stream.Restart());
			QVERIFY(stream.KeepsWindow());
			QCOMPARE(stream.Ended(true, false, false), Next::Again);
			QVERIFY(stream.KeepsWindow());
			QVERIFY(stream.LastConnected());
			stream.Started();
			QVERIFY(!stream.StreamsAgain());
			QVERIFY(!stream.KeepsWindow());
			QCOMPARE(stream.Ended(true, false, false), Next::Nothing);
		}

		void ClosingTheWindowDuringARestartStopsWithoutAsking()
		{
			for(const OnClose setting : {OnClose::Ask, OnClose::Rest, OnClose::Stop})
			{
				StreamLifecycle stream;
				stream.Restart();
				QCOMPARE(stream.CloseRequested(true, true, setting), Close::Stop);
				QCOMPARE(stream.Ended(true, false, false), Next::Nothing);

				// Between the two streams there is nothing left to stop
				stream.Restart();
				stream.Ended(true, false, false);
				QCOMPARE(stream.CloseRequested(false, false, setting), Close::Window);
				QVERIFY(!stream.StreamsAgain());
			}
		}

		void ClosingTheWindowFollowsTheSettingWhileStreaming()
		{
			StreamLifecycle stream;
			QCOMPARE(stream.CloseRequested(true, true, OnClose::Ask), Close::Ask);
			QCOMPARE(stream.CloseRequested(true, true, OnClose::Rest), Close::Rest);
			QCOMPARE(stream.CloseRequested(true, true, OnClose::Stop), Close::Stop);
			// Nobody is asked about a stream that hasn't begun
			QCOMPARE(stream.CloseRequested(true, false, OnClose::Ask), Close::Stop);
			QCOMPARE(stream.CloseRequested(true, false, OnClose::Rest), Close::Stop);
		}

		void AStreamComesBackAfterSleepInEitherOrder()
		{
			StreamLifecycle stream;
			stream.Sleep(true);
			QCOMPARE(stream.Ended(true, false, false), Next::Nothing);
			QVERIFY(stream.Wake(false));
			stream.Started();
			QVERIFY(!stream.Wake(true));

			// Awake again before the old session had ended
			stream.Sleep(true);
			QVERIFY(!stream.Wake(true));
			QCOMPARE(stream.Ended(false, true, false), Next::Resume);
			// Said again before the next stream exists
			QVERIFY(!stream.Wake(false));
			QVERIFY(stream.StartsNow());
			stream.Started();

			// Nothing ran, so nothing comes back
			stream.Sleep(false);
			QVERIFY(!stream.Wake(false));

			// Asleep in the moment between the two streams of a restart
			stream.Restart();
			stream.Ended(true, false, false);
			stream.Sleep(false);
			QVERIFY(stream.Wake(false));

			stream.Stop();
			QVERIFY(!stream.Wake(false));
		}

		void NothingStartsRightBeforeSleeping()
		{
			StreamLifecycle stream;
			// The next stream is about to start when the computer goes to sleep
			stream.Restart();
			QCOMPARE(stream.Ended(true, false, false), Next::Again);
			QVERIFY(stream.StartsNow());
			stream.Sleep(false);
			QVERIFY(!stream.StartsNow());
			QVERIFY(stream.Wake(false));
			QVERIFY(stream.StartsNow());

			// And again while it waits for the network
			stream.Sleep(false);
			QVERIFY(!stream.StartsNow());
			QVERIFY(stream.Wake(false));
			stream.Started();
			QVERIFY(!stream.StartsNow());
		}

		void LeavingWaitsForTheStreamButAsksNothing()
		{
			StreamLifecycle stream;
			stream.Restart();
			stream.Leave();
			QVERIFY(!stream.StreamsAgain());
			QVERIFY(!stream.Restart());
			QCOMPARE(stream.CloseRequested(true, true, OnClose::Ask), Close::Stop);
			// Even with a failure to read
			QCOMPARE(stream.Ended(true, true, false), Next::Quit);
			QCOMPARE(stream.CloseRequested(false, false, OnClose::Ask), Close::Window);

			StreamLifecycle stuck;
			stuck.Leave();
			stuck.Leave(true);
			QCOMPARE(stuck.CloseRequested(true, true, OnClose::Ask), Close::Window);
		}

		void TheAppQuitsOnlyWhenNothingIsLeftToRead()
		{
			StreamLifecycle stream;
			QCOMPARE(stream.Ended(true, false, false), Next::Nothing);
			stream.SetQuitsAfterStream(true);
			QCOMPARE(stream.Ended(true, false, false), Next::Quit);

			QCOMPARE(stream.Ended(false, true, false), Next::Nothing);
			QVERIFY(stream.QuitPending());
			QVERIFY(stream.Dismiss());
			QVERIFY(!stream.Dismiss());

			// Trying again is no reason to quit
			QCOMPARE(stream.Ended(false, true, false), Next::Nothing);
			stream.Restart();
			QVERIFY(!stream.QuitPending());
			QVERIFY(!stream.Dismiss());
			stream.Started();

			stream.NoticeShown();
			QCOMPARE(stream.Ended(true, false, false), Next::QuitAfterNotice);
			QVERIFY(!stream.KeepsWindow());
			QVERIFY(stream.Dismiss());
		}

		void TheAppStaysAfterRegisteringAConsole()
		{
			StreamLifecycle stream;
			stream.SetQuitsAfterStream(true);
			QCOMPARE(stream.Ended(false, false, true), Next::Nothing);
			QVERIFY(!stream.QuitPending());
			QCOMPARE(stream.Ended(false, true, true), Next::Nothing);
			QVERIFY(!stream.Dismiss());
		}

		void AFailureKeepsTheWindowUntilItIsDismissed()
		{
			StreamLifecycle stream;
			stream.Ended(true, true, false);
			QVERIFY(stream.KeepsWindow());
			QVERIFY(!stream.Dismiss());
			QVERIFY(!stream.KeepsWindow());
		}

		void ChosenSettingsAreSavedOnlyOnceTheyConnected()
		{
			const QVariantList changes{QVariantMap{{"setting", "codec"}, {"value", 2}}};
			StreamLifecycle stream;
			QObject settings;
			settings.setProperty("codec", 1);
			int used = 0;
			const auto use = [&] { used = settings.property("codec").toInt(); };

			stream.Restart(changes);
			stream.Ended(true, false, false);
			stream.WithChosen(&settings, use);
			stream.Started();
			QCOMPARE(used, 2);
			QCOMPARE(settings.property("codec").toInt(), 1);
			// The same again, as nobody chose otherwise
			stream.Ended(false, true, false);
			QVERIFY(stream.TriesNewSettings());
			stream.Restart();
			stream.WithChosen(&settings, use);
			stream.Started();
			QCOMPARE(used, 2);
			stream.Connected(&settings);
			QCOMPARE(settings.property("codec").toInt(), 2);
			QVERIFY(!stream.TriesNewSettings());
		}

		void WhatThePlayerEndedDoesNotComeBackAfterSleep()
		{
			for(const bool rest : {true, false})
			{
				StreamLifecycle stream;
				stream.SetQuitsAfterStream(true);
				stream.Started();
				if(rest)
					QVERIFY(stream.CloseRequested(true, true, StreamLifecycle::OnClose::Rest) == StreamLifecycle::Close::Rest);
				else
					stream.Stop();
				stream.Sleep(true);
				QVERIFY(!stream.StreamsAgain());
				QVERIFY(stream.Ended(true, false, false) == StreamLifecycle::Next::Quit);
				QVERIFY(!stream.Wake(false));
				// The next one does
				stream.Started();
				stream.Sleep(true);
				QVERIFY(stream.StreamsAgain());
			}
		}

		void ThePreviousSettingsComeBackWhenAskedForOrGivenUp()
		{
			const QVariantList changes{QVariantMap{{"setting", "codec"}, {"value", 2}}};
			QObject settings;
			settings.setProperty("codec", 1);
			for(const bool dismissed : {true, false})
			{
				StreamLifecycle stream;
				stream.Restart(changes);
				stream.Started();
				stream.Ended(false, true, false);
				if(dismissed)
					stream.Dismiss();
				else
					QVERIFY(stream.RestartWithSaved());
				QVERIFY(!stream.TriesNewSettings());
				int used = 0;
				stream.WithChosen(&settings, [&] { used = settings.property("codec").toInt(); });
				QCOMPARE(used, 1);
				stream.Connected(&settings);
				QCOMPARE(settings.property("codec").toInt(), 1);
			}
		}
};

QTEST_GUILESS_MAIN(StreamLifecycleTest)
#include "streamlifecycle_test.moc"
