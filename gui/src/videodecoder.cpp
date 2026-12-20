// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "videodecoder.h"
#include "exception.h"

#include <utility>
#include <QMutexLocker>
#include <QThread>

#include <cmath>

extern "C" {
#include <libavutil/pixdesc.h>
}

static double DefaultFrameDurationUs(unsigned int max_fps)
{
	return 1000000.0 / (max_fps > 0 ? static_cast<double>(max_fps) : 60.0);
}

VideoDecoder::VideoDecoder(ChiakiLog *log, ChiakiCodec codec, unsigned int max_fps, const QString &hw_decoder_name,
		AVBufferRef *hw_device_ctx, FrameAvailable frame_available, FrameRejected frame_rejected)
	: log(log),
	frame_available(std::move(frame_available)),
	frame_rejected(std::move(frame_rejected)),
	hw_device_ctx(hw_device_ctx ? av_buffer_ref(hw_device_ctx) : nullptr),
	hdr_enabled(codec == CHIAKI_CODEC_H265_HDR),
	synthetic_framerate{max_fps > 0 ? static_cast<int>(max_fps) : 60, 1},
	synthetic_frame_duration_us(DefaultFrameDurationUs(max_fps)),
	synthetic_candidate_duration_us(synthetic_frame_duration_us)
{
	const auto fail = [this](const QString &error) {
		CHIAKI_LOGE(this->log, "%s", qPrintable(error));
		if(this->hw_device_ctx)
			av_buffer_unref(&this->hw_device_ctx);
		avcodec_free_context(&codec_context);
		throw Exception(error);
	};

	av_codec = avcodec_find_decoder(codec == CHIAKI_CODEC_H264 ? AV_CODEC_ID_H264 : AV_CODEC_ID_H265);
	if(!av_codec)
		fail(QString("%1 Codec not available").arg(chiaki_codec_name(codec)));

	codec_context = avcodec_alloc_context3(av_codec);
	if(!codec_context)
		fail("Failed to alloc codec context");

	if(!hw_decoder_name.isEmpty())
	{
		const QByteArray name = hw_decoder_name.toUtf8();
		CHIAKI_LOGI(log, "Trying to use hardware decoder \"%s\"", name.constData());
		const AVHWDeviceType type = av_hwdevice_find_type_by_name(name.constData());
		if(type == AV_HWDEVICE_TYPE_NONE)
			fail(QString("Hardware decoder \"%1\" not found").arg(hw_decoder_name));

		for(int i = 0;; i++)
		{
			const AVCodecHWConfig *config = avcodec_get_hw_config(av_codec, i);
			if(!config)
				fail("avcodec_get_hw_config failed");
			if((config->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX) && config->device_type == type)
			{
				hw_pix_fmt = config->pix_fmt;
				break;
			}
		}

		if(!this->hw_device_ctx && av_hwdevice_ctx_create(&this->hw_device_ctx, type, nullptr, nullptr, 0) < 0)
			fail("Failed to create hwdevice context");
		codec_context->hw_device_ctx = av_buffer_ref(this->hw_device_ctx);
		CHIAKI_LOGI(log, "Using hardware decoder \"%s\" with pix_fmt=%s", name.constData(), av_get_pix_fmt_name(hw_pix_fmt));
	}

	codec_context->framerate = synthetic_framerate;
	codec_context->pkt_timebase = synthetic_time_base;
	codec_context->time_base = synthetic_time_base;

	if(avcodec_open2(codec_context, av_codec, nullptr) < 0)
		fail("Failed to open codec context");

	thread = QThread::create([this] { DecodeLoop(); });
	thread->setObjectName("video-decoder");
	thread->start();
}

VideoDecoder::~VideoDecoder()
{
	{
		QMutexLocker lock(&queue_mutex);
		stopping = true;
		queue_wait.wakeAll();
	}
	thread->wait();
	delete thread;
	avcodec_free_context(&codec_context);
	if(hw_device_ctx)
		av_buffer_unref(&hw_device_ctx);
}

bool VideoDecoder::Queue(std::span<const std::byte> padded_bytes, std::size_t size, uint16_t frame_index,
		int32_t frames_lost, bool recovered, bool force)
{
	QMutexLocker lock(&queue_mutex);
	if(!force && queue.size() >= queue_limit)
		return false;
	queue.enqueue({QByteArray(reinterpret_cast<const char *>(padded_bytes.data()), static_cast<qsizetype>(padded_bytes.size())),
		size, frame_index, frames_lost, recovered, chiaki_time_now_monotonic_us()});
	queue_wait.wakeOne();
	return true;
}

void VideoDecoder::DecodeLoop()
{
	while(true)
	{
		Packet packet;
		{
			QMutexLocker lock(&queue_mutex);
			while(queue.isEmpty() && !stopping)
				queue_wait.wait(&queue_mutex);
			if(stopping)
				return;
			packet = queue.dequeue();
		}
		if(Decode(packet))
			frame_available();
		else
			frame_rejected(packet.frame_index, 0);
	}
}

void VideoDecoder::UpdateFrameDuration(const Packet &packet)
{
	if(synthetic_last_sample_time_us)
	{
		double observed_duration_us = static_cast<double>(packet.arrival_us - synthetic_last_sample_time_us);
		const int64_t delivered_frames = static_cast<int64_t>(packet.frames_lost) + 1;
		const double default_duration_us = DefaultFrameDurationUs(static_cast<unsigned int>(synthetic_framerate.num));
		if(delivered_frames > 1)
			observed_duration_us /= static_cast<double>(delivered_frames);
		if(observed_duration_us < default_duration_us)
			observed_duration_us = default_duration_us;
		else if(observed_duration_us > 1000000.0 / 15.0)
			observed_duration_us = 1000000.0 / 15.0;

		const double candidate_diff = synthetic_candidate_duration_us > 0.0
			? fabs(observed_duration_us - synthetic_candidate_duration_us) / synthetic_candidate_duration_us
			: 1.0;
		const double current_diff = synthetic_frame_duration_us > 0.0
			? fabs(observed_duration_us - synthetic_frame_duration_us) / synthetic_frame_duration_us
			: 1.0;
		if(current_diff >= 0.20)
		{
			if(candidate_diff <= 0.10)
				synthetic_candidate_count++;
			else
			{
				synthetic_candidate_duration_us = observed_duration_us;
				synthetic_candidate_count = 1;
			}
			if(synthetic_candidate_count >= 3)
			{
				synthetic_frame_duration_us = synthetic_candidate_duration_us;
				synthetic_candidate_count = 0;
			}
		}
		else
		{
			synthetic_candidate_duration_us = synthetic_frame_duration_us;
			synthetic_candidate_count = 0;
		}
	}
	synthetic_last_sample_time_us = packet.arrival_us;
}

bool VideoDecoder::Decode(Packet &packet)
{
	QMutexLocker lock(&mutex);
	frames_lost += packet.frames_lost;
	frame_recovered = packet.recovered;
	UpdateFrameDuration(packet);

	int64_t synthetic_duration_pts = static_cast<int64_t>(synthetic_frame_duration_us + 0.5);
	if(synthetic_duration_pts < 1)
		synthetic_duration_pts = 1;
	if(packet.frames_lost > 0)
		synthetic_packet_pts += synthetic_duration_pts * static_cast<int64_t>(packet.frames_lost);

	AVPacket *av_packet = av_packet_alloc();
	if(!av_packet)
	{
		CHIAKI_LOGE(log, "Failed to alloc AVPacket");
		return false;
	}
	av_packet->data = reinterpret_cast<uint8_t *>(packet.bytes.data());
	av_packet->size = static_cast<int>(packet.size);
	av_packet->pts = synthetic_packet_pts;
	av_packet->dts = synthetic_packet_pts;
	av_packet->duration = synthetic_duration_pts;
	av_packet->time_base = synthetic_time_base;
	synthetic_packet_pts += synthetic_duration_pts;

	timer.Sent(av_packet->pts, chiaki_time_now_monotonic_us());
	bool sent = false;
	while(!sent)
	{
		const int r = avcodec_send_packet(codec_context, av_packet);
		if(r == 0)
		{
			sent = true;
			break;
		}
		if(r != AVERROR(EAGAIN))
		{
			char errbuf[128];
			av_make_error_string(errbuf, sizeof(errbuf), r);
			CHIAKI_LOGE(log, "Failed to push frame: %s", errbuf);
			break;
		}
		CHIAKI_LOGW(log, "AVCodec internal buffer is full, dropping a decoded frame to push new packet");
		AVFrame *frame = av_frame_alloc();
		if(!frame)
		{
			CHIAKI_LOGE(log, "Failed to alloc AVFrame");
			break;
		}
		const int received = avcodec_receive_frame(codec_context, frame);
		av_frame_free(&frame);
		if(received != 0)
		{
			CHIAKI_LOGE(log, "Failed to pull frame from full codec buffer");
			break;
		}
		frames_lost++;
	}
	av_packet_free(&av_packet);
	return sent;
}

VideoDecoderFrame VideoDecoder::PullFrame(int32_t *frames_lost)
{
	QMutexLocker lock(&mutex);
	const double synthetic_duration = synthetic_frame_duration_us / 1000000.0;
	// always try to pull as much as possible and return only the very last frame
	AVFrame *frame_last = nullptr;
	AVFrame *frame = nullptr;
	while(true)
	{
		AVFrame *next_frame;
		if(frame_last)
		{
			av_frame_unref(frame_last);
			next_frame = frame_last;
		}
		else
		{
			next_frame = av_frame_alloc();
			if(!next_frame)
				break;
		}
		frame_last = frame;
		frame = next_frame;
		const int r = avcodec_receive_frame(codec_context, frame);
		if(r)
		{
			if(r != AVERROR(EAGAIN))
				CHIAKI_LOGE(log, "Decoding with FFMPEG failed");
			av_frame_free(&frame);
			frame = frame_last;
			break;
		}
	}
	if(frame)
		timer.Got(frame->pts, chiaki_time_now_monotonic_us());
	*frames_lost = this->frames_lost;
	bool recovered = false;
	if(frame && frame_recovered)
	{
		recovered = true;
		frame_recovered = false;
		frame->decode_error_flags |= 1;
	}
	this->frames_lost = 0;
	const AVRational pkt_timebase = codec_context->pkt_timebase;
	const AVRational ctx_timebase = codec_context->time_base;
	const AVRational framerate = codec_context->framerate;
	lock.unlock();

	VideoDecoderFrame result = {};
	result.frame = frame;
	result.recovered = recovered;
	if(frame)
	{
		FrameTiming(frame, pkt_timebase, ctx_timebase, framerate, &result.pts, &result.duration);
		if(frame->duration <= 0)
			result.duration = synthetic_duration;
	}
	return result;
}

void VideoDecoder::FrameTiming(const AVFrame *frame, AVRational pkt_timebase, AVRational ctx_timebase,
		AVRational framerate, double *out_pts, double *out_duration)
{
	AVRational time_base = pkt_timebase;
	if(time_base.num <= 0 || time_base.den <= 0)
		time_base = ctx_timebase;
	if(time_base.num <= 0 || time_base.den <= 0)
		time_base = AVRational{1, 1000000};

	int64_t pts = frame->best_effort_timestamp;
	if(pts == AV_NOPTS_VALUE)
		pts = frame->pts;
	if(pts == AV_NOPTS_VALUE)
		pts = 0;
	*out_pts = av_q2d(time_base) * static_cast<double>(pts);

	if(frame->duration > 0)
	{
		*out_duration = av_q2d(time_base) * static_cast<double>(frame->duration);
		return;
	}

	double fps = (framerate.num > 0 && framerate.den > 0) ? av_q2d(framerate) : 60.0;
	if(fps <= 0.0)
		fps = 60.0;
	*out_duration = 1.0 / fps;
}

AVPixelFormat VideoDecoder::GetPixelFormat() const
{
	if(hw_device_ctx)
		return hdr_enabled ? AV_PIX_FMT_P010LE : AV_PIX_FMT_NV12;
	return hdr_enabled ? AV_PIX_FMT_YUV420P10LE : AV_PIX_FMT_YUV420P;
}
