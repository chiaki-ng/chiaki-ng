// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "dualsensewave.h"

#include <QTest>

#include <vector>

namespace
{
	// Stereo 16-bit frames, every sample the same value
	std::vector<std::uint8_t> Frames(std::size_t count, std::int16_t value)
	{
		std::vector<std::uint8_t> pcm;
		for(std::size_t i = 0; i < count * 2; i++)
		{
			pcm.push_back(static_cast<std::uint8_t>(value & 0xff));
			pcm.push_back(static_cast<std::uint8_t>((value >> 8) & 0xff));
		}
		return pcm;
	}
}

class DualSenseWaveTest : public QObject
{
	Q_OBJECT

	private slots:
		void BuildsAReportOnceAWholeOneIsHeld()
		{
			DualSenseWave wave;
			const auto pcm = Frames(30, 256 * 50);
			QVERIFY(wave.Push(pcm.data(), pcm.size(), 1.0f, 100));
			DualSenseWave::Report report;
			QVERIFY(!wave.Peek(report));
			const auto more = Frames(2, 256 * 50);
			QVERIFY(wave.Push(more.data(), more.size(), 1.0f, 101));
			QVERIFY(wave.Peek(report));
			QCOMPARE(report[0], std::uint8_t{0x31});
			QCOMPARE(report[10], std::uint8_t{0x92});
			QCOMPARE(report[11], std::uint8_t{62});
			QCOMPARE(static_cast<std::int8_t>(report[12]), std::int8_t{50});
			wave.Take();
			QCOMPARE(wave.Frames(), std::size_t{1});
		}

		void SkipsSilenceWhenNothingIsHeld()
		{
			DualSenseWave wave;
			const auto quiet = Frames(40, 256);
			QVERIFY(wave.Push(quiet.data(), quiet.size(), 1.0f, 0));
			QCOMPARE(wave.Frames(), std::size_t{0});
		}

		void DropsFramesThatWaitedTooLong()
		{
			DualSenseWave wave;
			const auto pcm = Frames(10, 256 * 60);
			QVERIFY(wave.Push(pcm.data(), pcm.size(), 1.0f, 0));
			wave.Expire(DualSenseWave::stale_ms + 1);
			QCOMPARE(wave.Frames(), std::size_t{0});
		}

		void KeepsTheLoudFramesWhenFull()
		{
			DualSenseWave wave;
			const auto loud = Frames(48, 256 * 100);
			const auto quiet = Frames(48, 256 * 10);
			const auto loud_again = Frames(48, 256 * 100);
			QVERIFY(wave.Push(loud.data(), loud.size(), 1.0f, 0));
			QVERIFY(wave.Push(quiet.data(), quiet.size(), 1.0f, 1));
			QVERIFY(wave.Push(loud_again.data(), loud_again.size(), 1.0f, 2));
			QCOMPARE(wave.Frames(), DualSenseWave::capacity);
			// The quiet run went, so every report still held is loud
			DualSenseWave::Report report;
			while(wave.Peek(report))
			{
				QCOMPARE(static_cast<std::int8_t>(report[12]), std::int8_t{100});
				wave.Take();
			}
		}

		void RefusesWhatItCannotUse()
		{
			DualSenseWave wave;
			const auto odd = Frames(4, 1000);
			QVERIFY(!wave.Push(odd.data(), odd.size() - 1, 1.0f, 0));
			QVERIFY(!wave.Push(odd.data(), odd.size(), DualSenseWave::largest_gain + 1, 0));
			QVERIFY(!wave.Push(nullptr, 0, 1.0f, 0));
		}

		void NamesTheControllerCommands()
		{
			const auto enable = DualSenseWave::Command(1);
			QCOMPARE(enable[0], std::uint8_t{'C'});
			QCOMPARE(enable[3], std::uint8_t{'1'});
			QCOMPARE(enable[4], std::uint8_t{1});
		}
};

QTEST_MAIN(DualSenseWaveTest)
#include "dualsensewave_test.moc"
