// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "keyboardsticks.h"
#include "packetlosswarning.h"
#include "statspanel.h"
#include "streamhistory.h"

#include <QTest>

class StatsPanelTest : public QObject
{
	Q_OBJECT

	private slots:
		void PacketLossWarnsOnlyWhenItLasts()
		{
			PacketLossWarning warning;
			warning.Sample(8, 3);
			warning.Sample(8, 3);
			QVERIFY(!warning.Percent());
			// One good sample starts the count again
			warning.Sample(0, 3);
			warning.Sample(8, 3);
			warning.Sample(8, 3);
			QVERIFY(!warning.Percent());
			warning.Sample(9, 3);
			QCOMPARE(warning.Percent().value_or(0), 9.0);
			warning.Sample(5, 3);
			QCOMPARE(warning.Percent().value_or(0), 5.0);
			// Loss below the limit but not gone keeps it up
			for(int i = 0; i < 20; i++)
				warning.Sample(2, 3);
			QVERIFY(warning.Percent());
			for(int i = 0; i < PacketLossWarning::samples_to_clear - 1; i++)
				warning.Sample(0, 3);
			QVERIFY(warning.Percent());
			warning.Sample(0, 3);
			QVERIFY(!warning.Percent());
		}

		void ALimitOfZeroWarnsOnlyAboutRealLoss()
		{
			PacketLossWarning warning;
			for(int i = 0; i < 10; i++)
				warning.Sample(0, 0);
			QVERIFY(!warning.Percent());
			for(int i = 0; i < 3; i++)
				warning.Sample(0.1, 0);
			QVERIFY(warning.Percent());
			for(int i = 0; i < 6; i++)
				warning.Sample(0, 0);
			QVERIFY(!warning.Percent());
		}

		void TheLastKeyPressedMovesTheStick()
		{
			KeyboardAxis axis;
			QCOMPARE(axis.Press(false, true), int16_t(-KeyboardAxis::full));
			QCOMPARE(axis.Press(true, true), KeyboardAxis::full);
			QCOMPARE(axis.Press(false, false), KeyboardAxis::full);
			QCOMPARE(axis.Press(false, true), int16_t(-KeyboardAxis::full));
			QCOMPARE(axis.Press(false, false), KeyboardAxis::full);
			QCOMPARE(axis.Press(true, false), int16_t(0));
		}

		void HistoryKeepsTheLastMinute()
		{
			StreamHistory history;
			history.Add({.bitrate_mbps = 1});
			QVERIFY(history.Graphs().isEmpty());
			for(int i = 0; i < 100; i++)
				history.Add({.bitrate_mbps = double(i), .round_trip_ms = 4, .loss_percent = 0, .decode_ms = 2});
			QCOMPARE(history.Samples().size(), StreamHistory::capacity);
			const QVariantList graphs = history.Graphs();
			QCOMPARE(graphs.size(), 4);
			QCOMPARE(graphs[0].toMap()["points"].toList().first().toDouble(), 40.0);
			QCOMPARE(graphs[0].toMap()["top"].toDouble(), 99.0);
			// A steady line stays low instead of filling the graph
			QCOMPARE(graphs[1].toMap()["top"].toDouble(), 20.0);
		}

		void AnExplanationIsShownWhole()
		{
			const auto height = [](const char *value) {
				StatsData data;
				data.details = {QVariantMap{{"name", "brightness in nits"}, {"value", value}}};
				StatsPanel panel;
				panel.SetData(data);
				return panel.height();
			};
			const int line = height("203");
			const int wrapped = height("needs Vulkan (Settings > Video > Renderer Backend)");
			QVERIFY(wrapped > line);
			QVERIFY(height("needs Vulkan (Settings > Video > Renderer Backend), and a graphics card and a driver that can do it") > wrapped);
		}

		void EverythingFitsTheHeightThereIs()
		{
			StatsData data;
			data.bitrate = "24.6";
			const auto row = [](const char *name, const char *value, bool warn = false) { return QVariantMap{{"name", name}, {"value", value}, {"warn", warn}}; };
			data.rows = {row("Packet loss", "4.2%", true), row("Dropped frames", "2"), row("Lost frames", "3"), row("Queued frames", "1.2"), row("Frame age", "4 ms"), row("Render", "2.1 ms")};
			StatsPanel panel;
			panel.SetData(data);
			const int small = panel.height();
			data.details = {row("picture", "1920x1080, 60 fps, HEVC HDR"), row("granted bitrate", "30 Mbps"), row("decode", "3.2 ms"), row("audio buffer", "20 ms"),
				row("round trip", "4.2 ms"), row("round trip, slowest 1%", "9.8 ms"), row("jitter", "0.8 ms"), row("frame transfer", "3.1 ms"), row("repaired frames", "12"),
				row("late or dropped packets", "4"), row("keyframe requests", "1"), row("Takion version", "12"), row("peak", "203 nits"), row("average", "48 nits"),
				row("brighter than SDR", "0.0%"), row("highest peak (MaxCLL)", "203 nits"), row("highest average (MaxFALL)", "90 nits")};
			StreamHistory history;
			for(int i = 0; i < 60; i++)
				history.Add({.bitrate_mbps = 18 + i % 7 * 1.4, .round_trip_ms = 4 + i % 5 * 0.6, .loss_percent = i > 40 && i < 46 ? 4.0 : 0.1, .decode_ms = 3 + i % 3 * 0.4});
			data.graphs = history.Graphs();
			data.note = "Bright areas stop at SDR white. The PS5's TV may be off or in SDR, or the game may not use HDR.";
			panel.SetMaximumHeight(700);
			panel.SetData(data);
			QVERIFY(panel.height() > small);
			QVERIFY(panel.height() <= 700);
			const QImage image = panel.grab().toImage();
			QVERIFY(!image.isNull());
			// For looking at
			if(qEnvironmentVariableIsSet("CHIAKI_SHOT"))
				QVERIFY(image.save(qEnvironmentVariable("CHIAKI_SHOT")));
			panel.SetMaximumHeight(400);
			QVERIFY(panel.height() <= 400);
		}
};

QTEST_MAIN(StatsPanelTest)
#include "statspanel_test.moc"
