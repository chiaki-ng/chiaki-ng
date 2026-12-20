// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_VIDEODECODER_H
#define CHIAKI_VIDEODECODER_H

#include "chiakitypes.h"
#include "decodetimer.h"

#include <QByteArray>
#include <QMutex>
#include <QQueue>
#include <QString>
#include <QWaitCondition>

#include <cstdint>
#include <functional>
#include <span>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/rational.h>
}

class QThread;

struct VideoDecoderFrame
{
	AVFrame *frame;
	double pts;
	double duration;
	bool recovered;
};

// Decodes on its own thread, because the core's media callback must never wait for a decoder
class VideoDecoder
{
	public:
		using FrameAvailable = std::function<void()>;
		// A frame that had already been accepted turned out to be undecodable
		using FrameRejected = std::function<void(uint16_t frame_index, int cause)>;

		// Throws Exception with what went wrong when the codec can't be opened
		VideoDecoder(ChiakiLog *log, ChiakiCodec codec, unsigned int max_fps, const QString &hw_decoder_name,
				AVBufferRef *hw_device_ctx, FrameAvailable frame_available, FrameRejected frame_rejected);
		~VideoDecoder();
		VideoDecoder(const VideoDecoder &) = delete;
		VideoDecoder &operator=(const VideoDecoder &) = delete;

		// Takes a copy of a frame, padded as FFmpeg needs. Never blocks; false when the queue is full.
		// With force the frame is queued regardless: a codec header can't be skipped.
		bool Queue(std::span<const std::byte> padded_bytes, std::size_t size, uint16_t frame_index,
				int32_t frames_lost, bool recovered, bool force = false);
		VideoDecoderFrame PullFrame(int32_t *frames_lost);
		// From handing a frame to the decoder to having its picture, smoothed, or 0 before the first
		double DecodeMs() const { return timer.Ms(); }
		AVPixelFormat GetPixelFormat() const;

		// Exposed for tests. Fallbacks: time_base pkt_timebase, ctx_timebase, {1,1000000};
		// pts best_effort_timestamp, pts, 0; fps framerate, 60.
		static void FrameTiming(const AVFrame *frame, AVRational pkt_timebase, AVRational ctx_timebase,
				AVRational framerate, double *out_pts, double *out_duration);

	private:
		struct Packet
		{
			QByteArray bytes;
			std::size_t size;
			uint16_t frame_index;
			int32_t frames_lost;
			bool recovered;
			uint64_t arrival_us;
		};

		static constexpr qsizetype queue_limit = 8;

		void DecodeLoop();
		bool Decode(Packet &packet);
		void UpdateFrameDuration(const Packet &packet);

		ChiakiLog *log;
		FrameAvailable frame_available;
		FrameRejected frame_rejected;

		QMutex queue_mutex;
		QWaitCondition queue_wait;
		QQueue<Packet> queue;
		bool stopping = false;
		QThread *thread = nullptr;

		mutable QMutex mutex;
		const AVCodec *av_codec = nullptr;
		AVCodecContext *codec_context = nullptr;
		AVPixelFormat hw_pix_fmt = AV_PIX_FMT_NONE;
		AVBufferRef *hw_device_ctx = nullptr;
		bool hdr_enabled = false;
		int32_t frames_lost = 0;
		DecodeTimer timer;
		bool frame_recovered = false;
		int64_t synthetic_packet_pts = 0;
		AVRational synthetic_time_base = {1, 1000000};
		AVRational synthetic_framerate = {60, 1};
		double synthetic_frame_duration_us = 0;
		double synthetic_candidate_duration_us = 0;
		uint64_t synthetic_last_sample_time_us = 0;
		uint8_t synthetic_candidate_count = 0;
};

#endif // CHIAKI_VIDEODECODER_H
