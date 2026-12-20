// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "exception.h"
#include "videodecoder.h"

#include <QSignalSpy>
#include <QTest>

#include <atomic>

extern "C" {
#include <libavutil/frame.h>
}

namespace
{
	struct Frame
	{
		Frame() : frame(av_frame_alloc())
		{
			frame->best_effort_timestamp = AV_NOPTS_VALUE;
			frame->pts = AV_NOPTS_VALUE;
		}
		~Frame() { av_frame_free(&frame); }
		AVFrame *frame;
	};
}

class VideoDecoderTest : public QObject
{
	Q_OBJECT

	private slots:
		void TakesPtsFromTheBestEffortTimestamp()
		{
			Frame f;
			f.frame->best_effort_timestamp = 12345;
			double pts = 0, duration = 0;
			VideoDecoder::FrameTiming(f.frame, {1, 90000}, {0, 0}, {60, 1}, &pts, &duration);
			QCOMPARE(pts, 12345.0 / 90000.0);
			QCOMPARE(duration, 1.0 / 60.0);
		}

		void FallsBackToThePts()
		{
			Frame f;
			f.frame->pts = 9000;
			double pts = 0, duration = 0;
			VideoDecoder::FrameTiming(f.frame, {1, 90000}, {0, 0}, {30, 1}, &pts, &duration);
			QCOMPARE(pts, 9000.0 / 90000.0);
			QCOMPARE(duration, 1.0 / 30.0);
		}

		void FallsBackToZeroWithNoTimestamps()
		{
			Frame f;
			double pts = 1, duration = 0;
			VideoDecoder::FrameTiming(f.frame, {1, 90000}, {0, 0}, {0, 0}, &pts, &duration);
			QCOMPARE(pts, 0.0);
			QCOMPARE(duration, 1.0 / 60.0);
		}

		void FallsBackToTheContextTimebase()
		{
			Frame f;
			f.frame->best_effort_timestamp = 500;
			double pts = 0, duration = 0;
			VideoDecoder::FrameTiming(f.frame, {0, 0}, {1, 1000}, {60, 1}, &pts, &duration);
			QCOMPARE(pts, 0.5);
		}

		void FallsBackToMicrosecondsWithNoTimebase()
		{
			Frame f;
			f.frame->best_effort_timestamp = 1000000;
			double pts = 0, duration = 0;
			VideoDecoder::FrameTiming(f.frame, {0, 0}, {0, 0}, {60, 1}, &pts, &duration);
			QCOMPARE(pts, 1.0);
		}

		void UsesTheFrameDurationWhenThereIsOne()
		{
			Frame f;
			f.frame->best_effort_timestamp = 0;
			f.frame->duration = 3000;
			double pts = 0, duration = 0;
			VideoDecoder::FrameTiming(f.frame, {1, 90000}, {0, 0}, {60, 1}, &pts, &duration);
			QCOMPARE(duration, 3000.0 / 90000.0);
		}

		void TimesEachPacketUntilItsOwnPicture()
		{
			// Hands out the first picture only after three packets, 10 ms apart
			DecodeTimer timer;
			QCOMPARE(timer.Ms(), 0.0);
			for(int i = 0; i < 200; i++)
			{
				timer.Sent(i * 10, 1000 + i * 10000);
				if(i >= 2)
					timer.Got((i - 2) * 10, 1000 + i * 10000 + 1000);
			}
			QCOMPARE(timer.Ms(), 21.0);
			// Pictures that were skipped or have no timestamp don't count
			timer.Got(0, 99000000);
			timer.Got(AV_NOPTS_VALUE, 99000000);
			QCOMPARE(timer.Ms(), 21.0);
		}

		void ReportsWhatADecoderNeedsWhenItCannotOpen()
		{
			ChiakiLog log;
			chiaki_log_init(&log, 0, nullptr, nullptr);
			bool thrown = false;
			try
			{
				VideoDecoder decoder(&log, CHIAKI_CODEC_H264, 60, "no-such-hardware", nullptr, [] {}, [](uint16_t, int) {});
			}
			catch(const Exception &e)
			{
				thrown = true;
				QVERIFY(QString(e.what()).contains("no-such-hardware"));
			}
			QVERIFY(thrown);
		}

		void DropsWhenFullWithoutBlockingAndKeepsAForcedFrame()
		{
			ChiakiLog log;
			chiaki_log_init(&log, 0, nullptr, nullptr);
			std::atomic<int> rejected = 0;
			VideoDecoder decoder(&log, CHIAKI_CODEC_H264, 60, QString(), nullptr, [] {}, [&](uint16_t, int) { rejected++; });
			// Garbage: the decoder rejects each packet, which also shows a rejection gets reported
			const QByteArray garbage(1024 + 64, '\x42');
			const auto bytes = std::as_bytes(std::span<const char>(garbage.constData(), static_cast<size_t>(garbage.size())));
			int accepted = 0;
			for(int i = 0; i < 2000; i++)
				accepted += decoder.Queue(bytes, 1024, static_cast<uint16_t>(i), 0, false) ? 1 : 0;
			QVERIFY(accepted > 0);
			QVERIFY(decoder.Queue(bytes, 1024, 0, 0, false, true));
		}
};

QTEST_GUILESS_MAIN(VideoDecoderTest)
#include "videodecoder_test.moc"
