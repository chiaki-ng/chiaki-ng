
#include <chiaki/ffmpegdecoder.h>
#include <chiaki/time.h>
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext.h>
#include <libavutil/pixdesc.h>
#include <inttypes.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define CHIAKI_CADENCE_SUMMARY_INTERVAL_US 5000000

static enum AVCodecID chiaki_codec_av_codec_id(ChiakiCodec codec)
{
	switch(codec)
	{
		case CHIAKI_CODEC_H265:
		case CHIAKI_CODEC_H265_HDR:
			return AV_CODEC_ID_H265;
		default:
			return AV_CODEC_ID_H264;
	}
}

static double chiaki_ffmpeg_decoder_default_frame_duration_us(unsigned int max_fps)
{
	double fps = max_fps > 0 ? (double)max_fps : 60.0;
	if(fps <= 0.0)
		fps = 60.0;
	return 1000000.0 / fps;
}

static bool env_flag(const char *name)
{
	const char *value = getenv(name);
	return value && *value && strcmp(value, "0") != 0;
}

static void decoder_cadence_init(ChiakiFfmpegDecoder *decoder)
{
	memset(decoder->frame_meta, 0, sizeof(decoder->frame_meta));
	decoder->frame_meta_next = 0;

	ChiakiCadenceParams params;
	chiaki_cadence_params_default(&params);
	chiaki_cadence_detector_init(&decoder->cadence, &params);
	decoder->cadence_log_frames = env_flag("CHIAKI_CADENCE_LOG");
	decoder->cadence_last_summary_us = 0;
	decoder->cadence_summary_frames = 0;
	decoder->cadence_summary_duplicates = 0;
	decoder->cadence_by_content = !env_flag("CHIAKI_CADENCE_BY_SIZE");
	chiaki_frame_diff_init(&decoder->frame_diff);
	decoder->frame_diff_map = NULL;
	decoder->frame_diff_time_us = 0;
	decoder->frame_diff_count = 0;
}

static void decoder_cadence_fini(ChiakiFfmpegDecoder *decoder)
{
	av_frame_free(&decoder->frame_diff_map);
}

static void decoder_record_packet(ChiakiFfmpegDecoder *decoder, size_t buf_size,
		int64_t pts, int32_t frames_lost, bool recovered, uint64_t arrival_us)
{
	ChiakiFfmpegFrameMeta *meta = &decoder->frame_meta[decoder->frame_meta_next];
	decoder->frame_meta_next = (decoder->frame_meta_next + 1) % CHIAKI_FFMPEG_FRAME_META_COUNT;
	meta->pts = pts;
	meta->encoded_size = buf_size > UINT32_MAX ? UINT32_MAX : (uint32_t)buf_size;
	meta->arrival_us = arrival_us;
	meta->discontinuity = frames_lost > 0 || recovered;
	meta->valid = true;
}

static ChiakiFfmpegFrameMeta *decoder_find_meta(ChiakiFfmpegDecoder *decoder, int64_t pts)
{
	for(unsigned i = 0; i < CHIAKI_FFMPEG_FRAME_META_COUNT; i++)
	{
		ChiakiFfmpegFrameMeta *meta = &decoder->frame_meta[i];
		if(meta->valid && meta->pts == pts)
			return meta;
	}
	return NULL;
}

// the detector compares integers; scores are in luma levels, typically 0.02-0.3 for a repeat and
// 0.4-10 for a new picture
#define CHIAKI_FRAME_DIFF_DETECTOR_SCALE 100.0

static void decoder_content_cadence_off(ChiakiFfmpegDecoder *decoder, const char *why)
{
	CHIAKI_LOGW(decoder->log, "[cadence] telling repeats by picture content is not possible (%s), using encoded sizes", why);
	decoder->cadence_by_content = false;
	// the detector's history is in score units, which do not mix with sizes
	ChiakiCadenceParams params = decoder->cadence.params;
	chiaki_cadence_detector_init(&decoder->cadence, &params);
}

/**
 * How much the decoded picture differs from the previous one (framediff.h), or a negative value
 * when it cannot be told. Hardware frames are mapped for reading, which on VideoToolbox only
 * locks the picture's memory.
 */
static double decoder_frame_diff(ChiakiFfmpegDecoder *decoder, const AVFrame *frame)
{
	const uint64_t begin_us = chiaki_time_now_monotonic_us();
	const AVFrame *readable = frame;
	if(frame->hw_frames_ctx)
	{
		if(!decoder->frame_diff_map)
			decoder->frame_diff_map = av_frame_alloc();
		if(!decoder->frame_diff_map)
			return -1.0;
		av_frame_unref(decoder->frame_diff_map);
		decoder->frame_diff_map->format = AV_PIX_FMT_NONE;
		int r = av_hwframe_map(decoder->frame_diff_map, frame, AV_HWFRAME_MAP_READ);
		if(r < 0)
		{
			char err[AV_ERROR_MAX_STRING_SIZE] = { 0 };
			av_strerror(r, err, sizeof(err));
			decoder_content_cadence_off(decoder, err);
			return -1.0;
		}
		readable = decoder->frame_diff_map;
	}
	const AVPixFmtDescriptor *desc = av_pix_fmt_desc_get(readable->format);
	double score = -1.0;
	if(!desc || (desc->flags & AV_PIX_FMT_FLAG_HWACCEL) || desc->comp[0].plane != 0 || desc->comp[0].step > 2)
		decoder_content_cadence_off(decoder, desc ? desc->name : "unknown pixel format");
	else
	{
		const int bits = desc->comp[0].depth;
		score = chiaki_frame_diff_push(&decoder->frame_diff, readable->data[0], readable->linesize[0],
				readable->width, readable->height, bits > 8 ? 2 : 1, desc->comp[0].shift > 0, bits);
	}
	if(readable == decoder->frame_diff_map)
		av_frame_unref(decoder->frame_diff_map);

	decoder->frame_diff_time_us += chiaki_time_now_monotonic_us() - begin_us;
	if(++decoder->frame_diff_count == 600)
	{
		CHIAKI_LOGI(decoder->log, "[cadence] picture comparison takes %.0f us per frame",
				(double)decoder->frame_diff_time_us / (double)decoder->frame_diff_count);
		decoder->frame_diff_time_us = 0;
		decoder->frame_diff_count = 0;
	}
	return score;
}

/**
 * Run a decoded frame through the cadence detector. Every decoded frame has to pass through
 * here exactly once and in order, including frames that are dropped before presentation.
 */
static ChiakiCadenceResult decoder_account_frame(ChiakiFfmpegDecoder *decoder, const AVFrame *frame,
		size_t *encoded_size, uint64_t *arrival_us)
{
	int64_t pts = frame->best_effort_timestamp != AV_NOPTS_VALUE ? frame->best_effort_timestamp : frame->pts;
	ChiakiFfmpegFrameMeta *meta = pts != AV_NOPTS_VALUE ? decoder_find_meta(decoder, pts) : NULL;
	ChiakiCadenceResult result = { 0 };
	if(!meta)
	{
		// without the size the frame cannot be classified, so it is passed on as new
		result.mode = decoder->cadence.mode;
		result.repeat = result.mode == CHIAKI_CADENCE_MODE_HALF ? 2 : 1;
		if(encoded_size)
			*encoded_size = 0;
		if(arrival_us)
			*arrival_us = 0;
		return result;
	}

	double score = -1.0;
	bool discontinuity = meta->discontinuity;
	size_t measure = meta->encoded_size;
	if(meta->discontinuity)
		chiaki_frame_diff_reset(&decoder->frame_diff);
	if(decoder->cadence_by_content)
	{
		score = decoder_frame_diff(decoder, frame);
		if(decoder->cadence_by_content)
		{
			// the first picture after a gap has nothing to be compared with
			if(score < 0.0)
				discontinuity = true;
			measure = score > 0.0 ? (size_t)(score * CHIAKI_FRAME_DIFF_DETECTOR_SCALE + 0.5) : 0;
		}
	}
	result = chiaki_cadence_detector_push(&decoder->cadence, measure, discontinuity);
	if(encoded_size)
		*encoded_size = meta->encoded_size;
	if(arrival_us)
		*arrival_us = meta->arrival_us;
	meta->valid = false;

	if(decoder->cadence_log_frames)
	{
		CHIAKI_LOGI(decoder->log, "[cadence] pts=%" PRId64 " size=%" PRIu32 " diff=%.3f arrival_us=%" PRIu64 " small=%d dup=%d discontinuity=%d mode=%s ref=%.0f envelope=%.0f",
				pts, meta->encoded_size, score, meta->arrival_us, result.small ? 1 : 0, result.duplicate ? 1 : 0,
				meta->discontinuity ? 1 : 0, chiaki_cadence_mode_name(result.mode), decoder->cadence.reference_size,
				decoder->cadence.envelope);
	}

	decoder->cadence_summary_frames++;
	if(result.duplicate)
		decoder->cadence_summary_duplicates++;
	if(!decoder->cadence_last_summary_us)
		decoder->cadence_last_summary_us = meta->arrival_us;
	else if(meta->arrival_us - decoder->cadence_last_summary_us >= CHIAKI_CADENCE_SUMMARY_INTERVAL_US)
	{
		ChiakiLogLevel level = decoder->cadence_log_frames ? CHIAKI_LOG_INFO : CHIAKI_LOG_VERBOSE;
		chiaki_log(decoder->log, level, "[cadence] summary mode=%s frames=%" PRIu64 " duplicates=%" PRIu64 " ref_size=%.0f envelope=%.0f full=%.2f half=%.2f mode_changes=%" PRIu64,
				chiaki_cadence_mode_name(decoder->cadence.mode), decoder->cadence_summary_frames, decoder->cadence_summary_duplicates,
				decoder->cadence.reference_size, decoder->cadence.envelope, decoder->cadence.full_fraction, decoder->cadence.half_fraction,
				decoder->cadence.mode_changes);
		decoder->cadence_last_summary_us = meta->arrival_us;
		decoder->cadence_summary_frames = 0;
		decoder->cadence_summary_duplicates = 0;
	}
	return result;
}

CHIAKI_EXPORT ChiakiErrorCode chiaki_ffmpeg_decoder_init(ChiakiFfmpegDecoder *decoder, ChiakiLog *log,
		ChiakiCodec codec, unsigned int max_fps, const char *hw_decoder_name, AVBufferRef *hw_device_ctx,
		ChiakiFfmpegFrameAvailable frame_available_cb, void *frame_available_cb_user)
{
	ChiakiErrorCode err = chiaki_mutex_init(&decoder->mutex, false);
	if(err != CHIAKI_ERR_SUCCESS)
		return err;
	chiaki_mutex_lock(&decoder->mutex);
	decoder->log = log;
	decoder->frame_available_cb = frame_available_cb;
	decoder->frame_available_cb_user = frame_available_cb_user;
	decoder->hdr_enabled = codec == CHIAKI_CODEC_H265_HDR;
	decoder->frames_lost = 0;
	decoder->frame_recovered = false;
	decoder->synthetic_packet_pts = 0;
	decoder->synthetic_framerate = (AVRational){max_fps > 0 ? (int)max_fps : 60, 1};
	decoder->synthetic_time_base = (AVRational){1, 1000000};
	decoder->synthetic_frame_duration_us = chiaki_ffmpeg_decoder_default_frame_duration_us(max_fps);
	decoder->synthetic_candidate_duration_us = decoder->synthetic_frame_duration_us;
	decoder->synthetic_last_sample_time_us = 0;
	decoder->synthetic_candidate_count = 0;
	decoder_cadence_init(decoder);

	decoder->hw_device_ctx = hw_device_ctx ? av_buffer_ref(hw_device_ctx) : NULL;
	decoder->hw_pix_fmt = AV_PIX_FMT_NONE;

#if LIBAVCODEC_VERSION_INT < AV_VERSION_INT(58, 10, 100)
	avcodec_register_all();
#endif
	enum AVCodecID av_codec = chiaki_codec_av_codec_id(codec);
	decoder->av_codec = avcodec_find_decoder(av_codec);
	if(!decoder->av_codec)
	{
		CHIAKI_LOGE(log, "%s Codec not available", chiaki_codec_name(codec));
		goto error_mutex;
	}

	decoder->codec_context = avcodec_alloc_context3(decoder->av_codec);
	if(!decoder->codec_context)
	{
		CHIAKI_LOGE(log, "Failed to alloc codec context");
		goto error_mutex;
	}

	if(hw_decoder_name)
	{
		CHIAKI_LOGI(log, "Trying to use hardware decoder \"%s\"", hw_decoder_name);
		enum AVHWDeviceType type = av_hwdevice_find_type_by_name(hw_decoder_name);
		if(type == AV_HWDEVICE_TYPE_NONE)
		{
			CHIAKI_LOGE(log, "Hardware decoder \"%s\" not found", hw_decoder_name);
			goto error_codec_context;
		}

		for(int i = 0;; i++)
		{
			const AVCodecHWConfig *config = avcodec_get_hw_config(decoder->av_codec, i);
			if(!config)
			{
				CHIAKI_LOGE(log, "avcodec_get_hw_config failed");
				goto error_codec_context;
			}
			if(config->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX && config->device_type == type)
			{
				decoder->hw_pix_fmt = config->pix_fmt;
				break;
			}
		}

		if(!decoder->hw_device_ctx && av_hwdevice_ctx_create(&decoder->hw_device_ctx, type, NULL, NULL, 0) < 0)
		{
			CHIAKI_LOGE(log, "Failed to create hwdevice context");
			goto error_codec_context;
		}
		decoder->codec_context->hw_device_ctx = av_buffer_ref(decoder->hw_device_ctx);
		CHIAKI_LOGI(log, "Using hardware decoder \"%s\" with pix_fmt=%s", hw_decoder_name, av_get_pix_fmt_name(decoder->hw_pix_fmt));
	}

	decoder->codec_context->framerate = decoder->synthetic_framerate;
	decoder->codec_context->pkt_timebase = decoder->synthetic_time_base;
	decoder->codec_context->time_base = decoder->synthetic_time_base;

	if(avcodec_open2(decoder->codec_context, decoder->av_codec, NULL) < 0)
	{
		CHIAKI_LOGE(log, "Failed to open codec context");
		goto error_codec_context;
	}
	chiaki_mutex_unlock(&decoder->mutex);
	return CHIAKI_ERR_SUCCESS;
error_codec_context:
	if(decoder->hw_device_ctx)
		av_buffer_unref(&decoder->hw_device_ctx);
	avcodec_free_context(&decoder->codec_context);
error_mutex:
	decoder_cadence_fini(decoder);
	chiaki_mutex_unlock(&decoder->mutex);
	chiaki_mutex_fini(&decoder->mutex);
	return CHIAKI_ERR_UNKNOWN;
}

CHIAKI_EXPORT void chiaki_ffmpeg_decoder_fini(ChiakiFfmpegDecoder *decoder)
{
	chiaki_mutex_lock(&decoder->mutex);
	avcodec_free_context(&decoder->codec_context);
	if(decoder->hw_device_ctx)
		av_buffer_unref(&decoder->hw_device_ctx);
	decoder_cadence_fini(decoder);
	chiaki_mutex_unlock(&decoder->mutex);
	chiaki_mutex_fini(&decoder->mutex);
}

CHIAKI_EXPORT bool chiaki_ffmpeg_decoder_video_sample_cb(uint8_t *buf, size_t buf_size, int32_t frames_lost, bool frame_recovered, void *user)
{
	ChiakiFfmpegDecoder *decoder = user;

	chiaki_mutex_lock(&decoder->mutex);
	const uint64_t arrival_us = chiaki_time_now_monotonic_us();
	decoder->frames_lost += frames_lost;
	decoder->frame_recovered = frame_recovered;
	if(decoder->synthetic_last_sample_time_us)
	{
		double observed_duration_us = (double)(chiaki_time_now_monotonic_us() - decoder->synthetic_last_sample_time_us);
		int64_t delivered_frames = (int64_t)frames_lost + 1;
		double default_duration_us = chiaki_ffmpeg_decoder_default_frame_duration_us((unsigned int)decoder->synthetic_framerate.num);
		if(delivered_frames > 1)
			observed_duration_us /= (double)delivered_frames;
		if(observed_duration_us < default_duration_us)
			observed_duration_us = default_duration_us;
		else if(observed_duration_us > 1000000.0 / 15.0)
			observed_duration_us = 1000000.0 / 15.0;

		double candidate_diff = decoder->synthetic_candidate_duration_us > 0.0
			? fabs(observed_duration_us - decoder->synthetic_candidate_duration_us) / decoder->synthetic_candidate_duration_us
			: 1.0;
		double current_diff = decoder->synthetic_frame_duration_us > 0.0
			? fabs(observed_duration_us - decoder->synthetic_frame_duration_us) / decoder->synthetic_frame_duration_us
			: 1.0;
		if(current_diff >= 0.20)
		{
			if(candidate_diff <= 0.10)
				decoder->synthetic_candidate_count++;
			else
			{
				decoder->synthetic_candidate_duration_us = observed_duration_us;
				decoder->synthetic_candidate_count = 1;
			}
			if(decoder->synthetic_candidate_count >= 3)
			{
				decoder->synthetic_frame_duration_us = decoder->synthetic_candidate_duration_us;
				decoder->synthetic_candidate_count = 0;
			}
		}
		else
		{
			decoder->synthetic_candidate_duration_us = decoder->synthetic_frame_duration_us;
			decoder->synthetic_candidate_count = 0;
		}
	}
	decoder->synthetic_last_sample_time_us = chiaki_time_now_monotonic_us();

	int64_t synthetic_duration_pts = (int64_t)(decoder->synthetic_frame_duration_us + 0.5);
	if(synthetic_duration_pts < 1)
		synthetic_duration_pts = 1;
	if(frames_lost > 0)
		decoder->synthetic_packet_pts += synthetic_duration_pts * (int64_t)frames_lost;

	AVPacket *packet = av_packet_alloc();
	packet->data = buf;
	packet->size = buf_size;
	packet->pts = decoder->synthetic_packet_pts;
	packet->dts = decoder->synthetic_packet_pts;
	packet->duration = synthetic_duration_pts;
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(59, 8, 100)
	packet->time_base = decoder->synthetic_time_base;
#endif
	decoder_record_packet(decoder, buf_size, packet->pts, frames_lost, frame_recovered, arrival_us);
	decoder->synthetic_packet_pts += synthetic_duration_pts;
	int r;
send_packet:
	r = avcodec_send_packet(decoder->codec_context, packet);
	if(r != 0)
	{
		if(r == AVERROR(EAGAIN))
		{
			CHIAKI_LOGW(decoder->log, "AVCodec internal buffer is full, dropping a decoded frame to push new packet");
			AVFrame *frame = av_frame_alloc();
			if(!frame)
			{
				CHIAKI_LOGE(decoder->log, "Failed to alloc AVFrame");
				goto hell;
			}
			r = avcodec_receive_frame(decoder->codec_context, frame);
			if(r == 0)
				decoder_account_frame(decoder, frame, NULL, NULL);
			av_frame_free(&frame);
			if(r != 0)
			{
				CHIAKI_LOGE(decoder->log, "Failed to pull frame from full codec buffer");
				goto hell;
			}
			decoder->frames_lost++;
			goto send_packet;
		}
		else
		{
			char errbuf[128];
			av_make_error_string(errbuf, sizeof(errbuf), r);
			CHIAKI_LOGE(decoder->log, "Failed to push frame: %s", errbuf);
			goto hell;
		}
	}
	av_packet_free(&packet);
	chiaki_mutex_unlock(&decoder->mutex);
	decoder->frame_available_cb(decoder, decoder->frame_available_cb_user);
	return true;
hell:
	av_packet_free(&packet);
	chiaki_mutex_unlock(&decoder->mutex);
	return false;
}

CHIAKI_EXPORT ChiakiFfmpegFrame chiaki_ffmpeg_decoder_pull_frame(ChiakiFfmpegDecoder *decoder, int32_t *frames_lost)
{
	chiaki_mutex_lock(&decoder->mutex);
	double synthetic_duration = decoder->synthetic_frame_duration_us / 1000000.0;
	// always try to pull as much as possible and return only the very last frame
	AVFrame *frame_last = NULL;
	AVFrame *frame = NULL;
	ChiakiCadenceResult cadence = { 0 };
	bool cadence_known = false;
	bool dropped_new_frame = false;
	size_t encoded_size = 0;
	uint64_t arrival_us = 0;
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
		int r = avcodec_receive_frame(decoder->codec_context, frame);
		if(r)
		{
			if(r != AVERROR(EAGAIN))
				CHIAKI_LOGE(decoder->log, "Decoding with FFMPEG failed");
			av_frame_free(&frame);
			frame = frame_last;
			break;
		}
		// the previous frame of this batch is dropped in favour of this one
		if(cadence_known && !cadence.duplicate)
			dropped_new_frame = true;
		cadence = decoder_account_frame(decoder, frame, &encoded_size, &arrival_us);
		cadence_known = true;
	}
	// a repeat of a new frame that was just dropped carries that frame's content
	if(cadence.duplicate && dropped_new_frame)
		cadence.duplicate = false;
	*frames_lost = decoder->frames_lost;
	bool recovered = false;
	if(frame && decoder->frame_recovered)
	{
		recovered = true;
		decoder->frame_recovered = false;
		frame->decode_error_flags |= 1;
	}
	decoder->frames_lost = 0;
	AVRational pkt_timebase = decoder->codec_context->pkt_timebase;
	AVRational ctx_timebase = decoder->codec_context->time_base;
	AVRational framerate = decoder->codec_context->framerate;
	chiaki_mutex_unlock(&decoder->mutex);

	ChiakiFfmpegFrame frame_plus_stats = {};
	frame_plus_stats.frame = frame;
	frame_plus_stats.recovered = recovered;
	if(frame && cadence_known)
	{
		frame_plus_stats.duplicate = cadence.duplicate && !recovered;
		frame_plus_stats.cadence_mode = cadence.mode;
		frame_plus_stats.cadence_repeat = cadence.repeat;
		frame_plus_stats.encoded_size = encoded_size;
		frame_plus_stats.arrival_us = arrival_us;
	}
	if(frame)
	{
		chiaki_ffmpeg_frame_get_timing(
			frame,
			pkt_timebase,
			ctx_timebase,
			framerate,
			&frame_plus_stats.pts,
			&frame_plus_stats.duration);
		if(frame->duration <= 0)
			frame_plus_stats.duration = synthetic_duration;
	}

	return frame_plus_stats;
}

CHIAKI_EXPORT void chiaki_ffmpeg_frame_get_timing(
	AVFrame *frame,
	AVRational pkt_timebase,
	AVRational ctx_timebase,
	AVRational framerate,
	double *out_pts,
	double *out_duration)
{
	AVRational time_base = pkt_timebase;
	if(time_base.num <= 0 || time_base.den <= 0)
		time_base = ctx_timebase;
	if(time_base.num <= 0 || time_base.den <= 0)
		time_base = (AVRational){1, 1000000};

	int64_t best_effort_pts = frame->best_effort_timestamp;
	int64_t raw_pts = frame->pts;
	int64_t pts = best_effort_pts;
	if(pts == AV_NOPTS_VALUE)
		pts = raw_pts;
	if(pts == AV_NOPTS_VALUE)
		pts = 0;
	*out_pts = av_q2d(time_base) * (double)pts;

	if(frame->duration > 0)
	{
		*out_duration = av_q2d(time_base) * (double)frame->duration;
		return;
	}

	double fps = (framerate.num > 0 && framerate.den > 0) ? av_q2d(framerate) : 60.0;
	if(fps <= 0.0)
		fps = 60.0;
	*out_duration = 1.0 / fps;
}

CHIAKI_EXPORT void chiaki_ffmpeg_decoder_get_cadence_stats(ChiakiFfmpegDecoder *decoder, ChiakiCadenceStats *stats)
{
	chiaki_mutex_lock(&decoder->mutex);
	chiaki_cadence_detector_get_stats(&decoder->cadence, stats);
	chiaki_mutex_unlock(&decoder->mutex);
}

CHIAKI_EXPORT enum AVPixelFormat chiaki_ffmpeg_decoder_get_pixel_format(ChiakiFfmpegDecoder *decoder)
{
	if (decoder->hw_device_ctx) {
		return decoder->hdr_enabled
			? AV_PIX_FMT_P010LE
			: AV_PIX_FMT_NV12;
	} else {
		return decoder->hdr_enabled
			? AV_PIX_FMT_YUV420P10LE
			: AV_PIX_FMT_YUV420P;
	}
}
