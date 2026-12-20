// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "hapticroute.h"

#include <QtTest>

using HapticRoute::Pad;

static const QString dualsense = "Speakers (DualSense Wireless Controller)", edge = "DualSense Edge Wireless Controller";

class HapticRouteTest : public QObject
{
	Q_OBJECT

	private slots:
		void everyonePlays()
		{
			const QList<Pad> wired = {{.plays = true, .wired = true}}, wireless = {{.plays = true, .wired = false}};
			QVERIFY(HapticRoute::OverUsb(wired));
			QVERIFY(HapticRoute::TakesDevice(wired, dualsense));
			QVERIFY(!HapticRoute::TakesDevice(wired, "Built-in Output"));
#ifndef Q_OS_LINUX
			QVERIFY(HapticRoute::TakesDevice(wired, "Speakers (Wireless Controller)"));
			QVERIFY(!HapticRoute::TakesDevice({}, "Speakers (Wireless Controller)"));
#endif
			QVERIFY(!HapticRoute::OverUsb(wireless));
			QVERIFY(!HapticRoute::OverUsb({}));
		}

		// Player one is on an Edge without a cable, and a DualSense charges next to it
		void notOnOneThatDoesntPlay()
		{
			const QList<Pad> pads = {{.plays = true, .wired = false, .edge = true}, {.plays = false, .wired = true}};
			QVERIFY(!HapticRoute::OverUsb(pads));
			QVERIFY(!HapticRoute::TakesDevice(pads, dualsense));
		}

		void picksTheDeviceOfTheOneThatPlays()
		{
			const QList<Pad> pads = {{.plays = true, .wired = true, .edge = true}, {.plays = false, .wired = true}};
			QVERIFY(HapticRoute::TakesDevice(pads, edge));
			QVERIFY(!HapticRoute::TakesDevice(pads, dualsense));
			// An Edge whose device doesn't say that it is one
			const QList<Pad> alone = {{.plays = true, .wired = true, .edge = true}};
			QVERIFY(HapticRoute::TakesDevice(alone, dualsense));
		}

		// Two of the same can't be told apart, and player one's haptics aren't for the other player's hands
		void notWhenAnotherPlayerHasTheSame()
		{
			const QList<Pad> same = {{.plays = true, .wired = true}, {.wired = true, .seated = true}};
			QVERIFY(!HapticRoute::OverUsb(same));
			QVERIFY(!HapticRoute::TakesDevice(same, dualsense));
			const QList<Pad> other = {{.plays = true, .wired = true}, {.wired = true, .edge = true, .seated = true}};
			QVERIFY(HapticRoute::TakesDevice(other, dualsense));
			QVERIFY(!HapticRoute::TakesDevice(other, edge));
			const QList<Pad> edges = {{.plays = true, .wired = true, .edge = true}, {.wired = true, .seated = true}};
			QVERIFY(HapticRoute::TakesDevice(edges, edge));
			QVERIFY(!HapticRoute::TakesDevice(edges, dualsense));
			const QList<Pad> wireless = {{.plays = true, .wired = true}, {.wired = false, .seated = true}};
			QVERIFY(HapticRoute::TakesDevice(wireless, dualsense));
		}
};

QTEST_GUILESS_MAIN(HapticRouteTest)

#include "hapticroute_test.moc"
