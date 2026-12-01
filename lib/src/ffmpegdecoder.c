
#include <chiaki/ffmpegdecoder.h>
#include <chiaki/time.h>
#include <libavcodec/avcodec.h>
#include <libavutil/pixdesc.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define CHIAKI_FFMPEG_EXTRA_HW_FRAMES 8
#define CHIAKI_FFMPEG_SW_THREAD_COUNT 4
#define CHIAKI_FFMPEG_SLOT_ALIGN_BYTES 65536
#define CHIAKI_FFMPEG_NAL_SCAN_LIMIT 1024
#define CHIAKI_FFMPEG_EAGAIN_MAX_RETRIES 16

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

static void chiaki_ffmpeg_classify_packet(ChiakiCodec codec, const uint8_t *buf, size_t buf_size,
		bool *has_param_set, bool *is_keyframe, bool *has_vcl)
{
	*has_param_set = false;
	*is_keyframe = false;
	*has_vcl = false;

	bool is_h265 = codec == CHIAKI_CODEC_H265 || codec == CHIAKI_CODEC_H265_HDR;
	size_t scan_limit = buf_size < CHIAKI_FFMPEG_NAL_SCAN_LIMIT ? buf_size : CHIAKI_FFMPEG_NAL_SCAN_LIMIT;

	for(size_t i = 0; i + 3 < scan_limit; i++)
	{
		if(buf[i] == 0 && buf[i + 1] == 0 && buf[i + 2] == 1)
		{
			uint8_t nal_hdr = buf[i + 3];
			i += 3;
			if(is_h265)
			{
				uint8_t nal_type = (nal_hdr >> 1) & 0x3F;
				if(nal_type == 32 || nal_type == 33 || nal_type == 34)
					*has_param_set = true;
				else if(nal_type >= 16 && nal_type <= 21)
				{
					*is_keyframe = true;
					*has_vcl = true;
					break;
				}
				else if(nal_type <= 9)
				{
					*has_vcl = true;
					break;
				}
			}
			else
			{
				uint8_t nal_type = nal_hdr & 0x1F;
				if(nal_type == 7 || nal_type == 8 || nal_type == 15)
					*has_param_set = true;
				else if(nal_type == 5)
				{
					*is_keyframe = true;
					*has_vcl = true;
					break;
				}
				else if(nal_type >= 1 && nal_type <= 4)
				{
					*has_vcl = true;
					break;
				}
			}
		}
	}
}

static void chiaki_ffmpeg_decoder_remove_slot_locked(ChiakiFfmpegDecoder *decoder, size_t logical_idx)
{
	size_t pos = (decoder->queue_head + logical_idx) % CHIAKI_FFMPEG_DECODER_QUEUE_SIZE;
	uint8_t *saved_buf = decoder->queue[pos].buf;
	size_t saved_cap = decoder->queue[pos].buf_cap;

	for(size_t i = logical_idx; i + 1 < decoder->queue_count; i++)
	{
		size_t dst = (decoder->queue_head + i) % CHIAKI_FFMPEG_DECODER_QUEUE_SIZE;
		size_t src = (decoder->queue_head + i + 1) % CHIAKI_FFMPEG_DECODER_QUEUE_SIZE;
		decoder->queue[dst] = decoder->queue[src];
	}

	size_t tail = (decoder->queue_head + decoder->queue_count - 1) % CHIAKI_FFMPEG_DECODER_QUEUE_SIZE;
	memset(&decoder->queue[tail], 0, sizeof(decoder->queue[tail]));
	decoder->queue[tail].buf = saved_buf;
	decoder->queue[tail].buf_cap = saved_cap;
	decoder->queue_count--;
}

static void chiaki_ffmpeg_decoder_attach_lost_locked(ChiakiFfmpegDecoder *decoder, size_t start_logical_idx,
		int32_t lost, bool recovered, int32_t *incoming_frames_lost, bool *incoming_recovered)
{
	for(size_t i = start_logical_idx; i < decoder->queue_count; i++)
	{
		size_t pos = (decoder->queue_head + i) % CHIAKI_FFMPEG_DECODER_QUEUE_SIZE;
		ChiakiFfmpegPacketSlot *slot = &decoder->queue[pos];
		if(!(slot->has_param_set && !slot->has_vcl))
		{
			slot->frames_lost += lost;
			if(recovered)
				slot->frame_recovered = true;
			return;
		}
	}

	*incoming_frames_lost += lost;
	if(recovered)
		*incoming_recovered = true;
}

static void *chiaki_ffmpeg_decoder_thread_func(void *arg)
{
	ChiakiFfmpegDecoder *decoder = arg;

#ifdef _WIN32
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
#endif

	AVPacket *packet = av_packet_alloc();
	if(!packet)
		return NULL;

	while(true)
	{
		chiaki_mutex_lock(&decoder->queue_mutex);
		while(!decoder->stopping && decoder->queue_count == 0)
			chiaki_cond_wait(&decoder->queue_cond, &decoder->queue_mutex);

		if(decoder->stopping)
		{
			chiaki_mutex_unlock(&decoder->queue_mutex);
			break;
		}

		ChiakiFfmpegPacketSlot tmp = decoder->decode_slot;
		decoder->decode_slot = decoder->queue[decoder->queue_head];
		memset(&decoder->queue[decoder->queue_head], 0, sizeof(decoder->queue[decoder->queue_head]));
		decoder->queue[decoder->queue_head].buf = tmp.buf;
		decoder->queue[decoder->queue_head].buf_cap = tmp.buf_cap;
		decoder->queue_head = (decoder->queue_head + 1) % CHIAKI_FFMPEG_DECODER_QUEUE_SIZE;
		decoder->queue_count--;
		chiaki_mutex_unlock(&decoder->queue_mutex);

		ChiakiFfmpegPacketSlot *work = &decoder->decode_slot;
		bool is_header_only = work->has_param_set && !work->has_vcl;

		chiaki_mutex_lock(&decoder->mutex);
		if(!decoder->codec_context)
		{
			chiaki_mutex_unlock(&decoder->mutex);
			break;
		}

		if(!is_header_only)
		{
			decoder->frames_lost += work->frames_lost;
			if(work->frame_recovered)
				decoder->frame_recovered = true;

			if(decoder->synthetic_last_sample_time_us && work->arrival_time_us > decoder->synthetic_last_sample_time_us)
			{
				double observed_duration_us = (double)(work->arrival_time_us - decoder->synthetic_last_sample_time_us);
				int64_t delivered_frames = (int64_t)work->frames_lost + 1;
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
			decoder->synthetic_last_sample_time_us = work->arrival_time_us;
		}

		int64_t synthetic_duration_pts = (int64_t)(decoder->synthetic_frame_duration_us + 0.5);
		if(synthetic_duration_pts < 1)
			synthetic_duration_pts = 1;
		if(!is_header_only && work->frames_lost > 0)
			decoder->synthetic_packet_pts += synthetic_duration_pts * (int64_t)work->frames_lost;

		av_packet_unref(packet);
		packet->data = work->buf;
		packet->size = (int)work->data_size;
		if(is_header_only)
		{
			packet->pts = AV_NOPTS_VALUE;
			packet->dts = AV_NOPTS_VALUE;
			packet->duration = 0;
		}
		else
		{
			packet->pts = decoder->synthetic_packet_pts;
			packet->dts = decoder->synthetic_packet_pts;
			packet->duration = synthetic_duration_pts;
			decoder->synthetic_packet_pts += synthetic_duration_pts;
		}
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(59, 8, 100)
		packet->time_base = decoder->synthetic_time_base;
#endif

		int eagain_retries = 0;
		bool sent_ok = false;
		while(true)
		{
			int r = avcodec_send_packet(decoder->codec_context, packet);
			if(r == 0)
			{
				sent_ok = true;
				break;
			}
			if(r == AVERROR(EAGAIN) && eagain_retries < CHIAKI_FFMPEG_EAGAIN_MAX_RETRIES)
			{
				eagain_retries++;
				CHIAKI_LOGW(decoder->log, "AVCodec internal buffer is full, dropping a decoded frame to push new packet");
				AVFrame *frame = av_frame_alloc();
				if(!frame)
				{
					CHIAKI_LOGE(decoder->log, "Failed to alloc AVFrame");
					break;
				}
				int rr = avcodec_receive_frame(decoder->codec_context, frame);
				av_frame_free(&frame);
				if(rr != 0)
				{
					CHIAKI_LOGE(decoder->log, "Failed to pull frame from full codec buffer");
					break;
				}
				decoder->frames_lost++;
				continue;
			}
			else
			{
				char errbuf[128];
				av_make_error_string(errbuf, sizeof(errbuf), r);
				CHIAKI_LOGE(decoder->log, "Failed to push frame: %s", errbuf);
				break;
			}
		}

		packet->data = NULL;
		packet->size = 0;
		chiaki_mutex_unlock(&decoder->mutex);

		if(sent_ok && !is_header_only)
		{
			chiaki_mutex_lock(&decoder->cb_mutex);
			ChiakiFfmpegFrameAvailable cb = decoder->frame_available_cb;
			void *cb_user = decoder->frame_available_cb_user;
			chiaki_mutex_unlock(&decoder->cb_mutex);
			if(cb)
				cb(decoder, cb_user);
		}
	}

	av_packet_free(&packet);
	return NULL;
}

CHIAKI_EXPORT ChiakiErrorCode chiaki_ffmpeg_decoder_init(ChiakiFfmpegDecoder *decoder, ChiakiLog *log,
		ChiakiCodec codec, unsigned int max_fps, const char *hw_decoder_name, AVBufferRef *hw_device_ctx,
		ChiakiFfmpegFrameAvailable frame_available_cb, void *frame_available_cb_user)
{
	memset(decoder, 0, sizeof(*decoder));

	ChiakiErrorCode err = chiaki_mutex_init(&decoder->mutex, false);
	if(err != CHIAKI_ERR_SUCCESS)
		return err;

	err = chiaki_mutex_init(&decoder->cb_mutex, false);
	if(err != CHIAKI_ERR_SUCCESS)
		goto error_mutex;

	err = chiaki_mutex_init(&decoder->queue_mutex, false);
	if(err != CHIAKI_ERR_SUCCESS)
		goto error_cb_mutex;

	err = chiaki_cond_init(&decoder->queue_cond);
	if(err != CHIAKI_ERR_SUCCESS)
		goto error_queue_mutex;

	decoder->log = log;
	decoder->codec = codec;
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
		goto error_hw_device_ctx;
	}

	decoder->codec_context = avcodec_alloc_context3(decoder->av_codec);
	if(!decoder->codec_context)
	{
		CHIAKI_LOGE(log, "Failed to alloc codec context");
		goto error_hw_device_ctx;
	}

	decoder->codec_context->flags |= AV_CODEC_FLAG_LOW_DELAY;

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
		decoder->codec_context->extra_hw_frames = CHIAKI_FFMPEG_EXTRA_HW_FRAMES;
		decoder->codec_context->thread_count = 1;
		decoder->codec_context->thread_type = FF_THREAD_SLICE;
		CHIAKI_LOGI(log, "Using hardware decoder \"%s\" with pix_fmt=%s, extra_hw_frames=%d, low_delay=1",
				hw_decoder_name, av_get_pix_fmt_name(decoder->hw_pix_fmt), decoder->codec_context->extra_hw_frames);
	}
	else
	{
		decoder->codec_context->thread_count = CHIAKI_FFMPEG_SW_THREAD_COUNT;
		CHIAKI_LOGI(log, "Using software decoder with thread_count=%d, low_delay=1", decoder->codec_context->thread_count);
	}

	decoder->codec_context->framerate = decoder->synthetic_framerate;
	decoder->codec_context->pkt_timebase = decoder->synthetic_time_base;
	decoder->codec_context->time_base = decoder->synthetic_time_base;

	if(avcodec_open2(decoder->codec_context, decoder->av_codec, NULL) < 0)
	{
		CHIAKI_LOGE(log, "Failed to open codec context");
		goto error_codec_context;
	}

	err = chiaki_thread_create(&decoder->decode_thread, chiaki_ffmpeg_decoder_thread_func, decoder);
	if(err != CHIAKI_ERR_SUCCESS)
	{
		CHIAKI_LOGE(log, "Failed to create FFmpeg decoder thread");
		goto error_codec_context;
	}
	chiaki_thread_set_name(&decoder->decode_thread, "Chiaki FFmpeg");
	decoder->decode_thread_running = true;

	return CHIAKI_ERR_SUCCESS;
error_codec_context:
	avcodec_free_context(&decoder->codec_context);
error_hw_device_ctx:
	if(decoder->hw_device_ctx)
		av_buffer_unref(&decoder->hw_device_ctx);
	chiaki_cond_fini(&decoder->queue_cond);
error_queue_mutex:
	chiaki_mutex_fini(&decoder->queue_mutex);
error_cb_mutex:
	chiaki_mutex_fini(&decoder->cb_mutex);
error_mutex:
	chiaki_mutex_fini(&decoder->mutex);
	return CHIAKI_ERR_UNKNOWN;
}

CHIAKI_EXPORT void chiaki_ffmpeg_decoder_stop(ChiakiFfmpegDecoder *decoder)
{
	if(!decoder)
		return;

	chiaki_mutex_lock(&decoder->cb_mutex);
	decoder->frame_available_cb = NULL;
	decoder->frame_available_cb_user = NULL;
	chiaki_mutex_unlock(&decoder->cb_mutex);

	chiaki_mutex_lock(&decoder->queue_mutex);
	decoder->stopping = true;
	bool should_join = decoder->decode_thread_running;
	decoder->decode_thread_running = false;
	chiaki_cond_broadcast(&decoder->queue_cond);
	chiaki_mutex_unlock(&decoder->queue_mutex);

	if(should_join)
		chiaki_thread_join(&decoder->decode_thread, NULL);
}

CHIAKI_EXPORT void chiaki_ffmpeg_decoder_fini(ChiakiFfmpegDecoder *decoder)
{
	if(!decoder)
		return;

	chiaki_ffmpeg_decoder_stop(decoder);

	chiaki_mutex_lock(&decoder->queue_mutex);
	for(size_t i = 0; i < CHIAKI_FFMPEG_DECODER_QUEUE_SIZE; i++)
	{
		free(decoder->queue[i].buf);
		memset(&decoder->queue[i], 0, sizeof(decoder->queue[i]));
	}
	free(decoder->decode_slot.buf);
	memset(&decoder->decode_slot, 0, sizeof(decoder->decode_slot));
	decoder->queue_head = 0;
	decoder->queue_count = 0;
	chiaki_mutex_unlock(&decoder->queue_mutex);

	chiaki_mutex_lock(&decoder->mutex);
	avcodec_free_context(&decoder->codec_context);
	if(decoder->hw_device_ctx)
		av_buffer_unref(&decoder->hw_device_ctx);
	chiaki_mutex_unlock(&decoder->mutex);

	chiaki_cond_fini(&decoder->queue_cond);
	chiaki_mutex_fini(&decoder->queue_mutex);
	chiaki_mutex_fini(&decoder->cb_mutex);
	chiaki_mutex_fini(&decoder->mutex);
}

CHIAKI_EXPORT bool chiaki_ffmpeg_decoder_video_sample_cb(uint8_t *buf, size_t buf_size, int32_t frames_lost, bool frame_recovered, void *user)
{
	ChiakiFfmpegDecoder *decoder = user;
	if(!decoder || !buf || buf_size == 0 || buf_size > (size_t)(INT_MAX - AV_INPUT_BUFFER_PADDING_SIZE))
		return false;

	uint64_t arrival_time_us = chiaki_time_now_monotonic_us();
	bool has_param_set = false;
	bool is_keyframe = false;
	bool has_vcl = false;
	chiaki_ffmpeg_classify_packet(decoder->codec, buf, buf_size, &has_param_set, &is_keyframe, &has_vcl);

	uint64_t overflow_drops_to_log = 0;

	chiaki_mutex_lock(&decoder->queue_mutex);
	if(decoder->stopping)
	{
		chiaki_mutex_unlock(&decoder->queue_mutex);
		return false;
	}

	if(decoder->queue_count == CHIAKI_FFMPEG_DECODER_QUEUE_SIZE)
	{
		if(is_keyframe)
		{
			int32_t dropped_lost = 0;
			bool dropped_recovered = false;
			size_t i = 0;
			while(i < decoder->queue_count)
			{
				size_t pos = (decoder->queue_head + i) % CHIAKI_FFMPEG_DECODER_QUEUE_SIZE;
				ChiakiFfmpegPacketSlot *slot = &decoder->queue[pos];
				if(!slot->has_param_set)
				{
					dropped_lost += slot->frames_lost + 1;
					if(slot->frame_recovered)
						dropped_recovered = true;
					chiaki_ffmpeg_decoder_remove_slot_locked(decoder, i);
					decoder->queue_overflow_drops++;
				}
				else
				{
					i++;
				}
			}
			if(decoder->queue_count == CHIAKI_FFMPEG_DECODER_QUEUE_SIZE)
			{
				ChiakiFfmpegPacketSlot *oldest = &decoder->queue[decoder->queue_head];
				dropped_lost += oldest->frames_lost + (oldest->has_vcl ? 1 : 0);
				if(oldest->frame_recovered)
					dropped_recovered = true;
				chiaki_ffmpeg_decoder_remove_slot_locked(decoder, 0);
				decoder->queue_overflow_drops++;
			}
			frames_lost += dropped_lost;
			if(dropped_recovered)
				frame_recovered = true;
		}
		else
		{
			size_t victim_idx = CHIAKI_FFMPEG_DECODER_QUEUE_SIZE;
			for(size_t i = 0; i < decoder->queue_count; i++)
			{
				size_t pos = (decoder->queue_head + i) % CHIAKI_FFMPEG_DECODER_QUEUE_SIZE;
				ChiakiFfmpegPacketSlot *slot = &decoder->queue[pos];
				if(!slot->has_param_set && !slot->is_keyframe)
				{
					victim_idx = i;
					break;
				}
			}
			if(victim_idx == CHIAKI_FFMPEG_DECODER_QUEUE_SIZE)
			{
				for(size_t i = 0; i < decoder->queue_count; i++)
				{
					size_t pos = (decoder->queue_head + i) % CHIAKI_FFMPEG_DECODER_QUEUE_SIZE;
					ChiakiFfmpegPacketSlot *slot = &decoder->queue[pos];
					if(!slot->has_param_set)
					{
						victim_idx = i;
						break;
					}
				}
			}
			if(victim_idx == CHIAKI_FFMPEG_DECODER_QUEUE_SIZE && has_param_set)
				victim_idx = 0;

			if(victim_idx < decoder->queue_count)
			{
				size_t pos = (decoder->queue_head + victim_idx) % CHIAKI_FFMPEG_DECODER_QUEUE_SIZE;
				ChiakiFfmpegPacketSlot *victim = &decoder->queue[pos];
				int32_t victim_lost = victim->frames_lost + ((victim->has_vcl || !victim->has_param_set) ? 1 : 0);
				bool victim_recovered = victim->frame_recovered;
				chiaki_ffmpeg_decoder_remove_slot_locked(decoder, victim_idx);
				decoder->queue_overflow_drops++;
				chiaki_ffmpeg_decoder_attach_lost_locked(decoder, victim_idx, victim_lost, victim_recovered,
						&frames_lost, &frame_recovered);
			}
			else
			{
				decoder->queue_overflow_drops++;
				if(decoder->queue_overflow_last_log_us == 0 || arrival_time_us - decoder->queue_overflow_last_log_us >= 1000000)
				{
					overflow_drops_to_log = decoder->queue_overflow_drops;
					decoder->queue_overflow_drops = 0;
					decoder->queue_overflow_last_log_us = arrival_time_us;
				}
				chiaki_mutex_unlock(&decoder->queue_mutex);
				if(overflow_drops_to_log > 0)
					CHIAKI_LOGW(decoder->log, "FFmpeg decoder input queue full, dropped %llu frame(s) to bound latency",
							(unsigned long long)overflow_drops_to_log);
				return true;
			}
		}
	}

	if(decoder->queue_overflow_drops > 0
		&& (decoder->queue_overflow_last_log_us == 0 || arrival_time_us - decoder->queue_overflow_last_log_us >= 1000000))
	{
		overflow_drops_to_log = decoder->queue_overflow_drops;
		decoder->queue_overflow_drops = 0;
		decoder->queue_overflow_last_log_us = arrival_time_us;
	}

	size_t tail = (decoder->queue_head + decoder->queue_count) % CHIAKI_FFMPEG_DECODER_QUEUE_SIZE;
	ChiakiFfmpegPacketSlot *slot = &decoder->queue[tail];
	size_t needed = buf_size + AV_INPUT_BUFFER_PADDING_SIZE;
	if(slot->buf_cap < needed)
	{
		size_t new_cap = (needed + CHIAKI_FFMPEG_SLOT_ALIGN_BYTES - 1) & ~(size_t)(CHIAKI_FFMPEG_SLOT_ALIGN_BYTES - 1);
		if(new_cap < needed)
			new_cap = needed;
		uint8_t *new_buf = realloc(slot->buf, new_cap);
		if(!new_buf)
		{
			chiaki_mutex_unlock(&decoder->queue_mutex);
			CHIAKI_LOGE(decoder->log, "Failed to allocate FFmpeg packet queue buffer (%llu bytes)", (unsigned long long)new_cap);
			return false;
		}
		slot->buf = new_buf;
		slot->buf_cap = new_cap;
	}

	memcpy(slot->buf, buf, buf_size);
	memset(slot->buf + buf_size, 0, AV_INPUT_BUFFER_PADDING_SIZE);
	slot->data_size = buf_size;
	slot->frames_lost = frames_lost;
	slot->frame_recovered = frame_recovered;
	slot->has_param_set = has_param_set;
	slot->is_keyframe = is_keyframe;
	slot->has_vcl = has_vcl;
	slot->arrival_time_us = arrival_time_us;
	decoder->queue_count++;

	chiaki_cond_signal(&decoder->queue_cond);
	chiaki_mutex_unlock(&decoder->queue_mutex);

	if(overflow_drops_to_log > 0)
		CHIAKI_LOGW(decoder->log, "FFmpeg decoder input queue full, dropped %llu frame(s) to bound latency",
				(unsigned long long)overflow_drops_to_log);

	return true;
}

CHIAKI_EXPORT ChiakiFfmpegFrame chiaki_ffmpeg_decoder_pull_frame(ChiakiFfmpegDecoder *decoder, int32_t *frames_lost)
{
	ChiakiFfmpegFrame frame_plus_stats = { 0 };
	if(frames_lost)
		*frames_lost = 0;
	if(!decoder)
		return frame_plus_stats;

	chiaki_mutex_lock(&decoder->mutex);
	if(!decoder->codec_context)
	{
		chiaki_mutex_unlock(&decoder->mutex);
		return frame_plus_stats;
	}
	double synthetic_duration = decoder->synthetic_frame_duration_us / 1000000.0;
	// always try to pull as much as possible and return only the very last frame
	AVFrame *frame_last = NULL;
	AVFrame *frame = NULL;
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
	}
	bool recovered = false;
	if(frame)
	{
		if(frames_lost)
			*frames_lost = decoder->frames_lost;
		decoder->frames_lost = 0;
		if(decoder->frame_recovered)
		{
			recovered = true;
			decoder->frame_recovered = false;
			frame->decode_error_flags |= 1;
		}
	}
	AVRational pkt_timebase = decoder->codec_context->pkt_timebase;
	AVRational ctx_timebase = decoder->codec_context->time_base;
	AVRational framerate = decoder->codec_context->framerate;
	chiaki_mutex_unlock(&decoder->mutex);

	frame_plus_stats.frame = frame;
	frame_plus_stats.recovered = recovered;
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
