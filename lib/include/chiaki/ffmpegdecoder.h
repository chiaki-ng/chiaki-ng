#ifndef CHIAKI_FFMPEG_DECODER_H
#define CHIAKI_FFMPEG_DECODER_H

#include <chiaki/config.h>
#include <chiaki/cadence.h>
#include <chiaki/framediff.h>
#include <chiaki/log.h>
#include <chiaki/thread.h>

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#include <libavcodec/avcodec.h>
#include <libavutil/rational.h>

typedef struct chiaki_ffmpeg_decoder_t ChiakiFfmpegDecoder;

typedef struct chiaki_ffmpeg_frame_t ChiakiFfmpegFrame;

typedef void (*ChiakiFfmpegFrameAvailable)(ChiakiFfmpegDecoder *decover, void *user);

struct chiaki_ffmpeg_frame_t
{
	AVFrame *frame;
	double pts;
	double duration;
	bool recovered;
	/** the frame repeats the previous new frame (see cadence.h); only set in CHIAKI_CADENCE_MODE_HALF */
	bool duplicate;
	ChiakiCadenceMode cadence_mode;
	/** stream frames a new frame covers in the current cadence (1 or 2), 0 if unknown */
	unsigned cadence_repeat;
	/** compressed size of the frame in bytes, 0 if unknown */
	size_t encoded_size;
	/** monotonic time the compressed frame arrived at the decoder, 0 if unknown */
	uint64_t arrival_us;
};

#define CHIAKI_FFMPEG_FRAME_META_COUNT 64

/** what is known about a compressed frame, looked up by pts once it is decoded */
typedef struct chiaki_ffmpeg_frame_meta_t
{
	int64_t pts;
	uint32_t encoded_size;
	uint64_t arrival_us;
	bool discontinuity;
	bool valid;
} ChiakiFfmpegFrameMeta;

struct chiaki_ffmpeg_decoder_t
{
	ChiakiLog *log;
	ChiakiMutex mutex;
	const AVCodec *av_codec;
	AVCodecContext *codec_context;
	enum AVPixelFormat hw_pix_fmt;
	AVBufferRef *hw_device_ctx;
	bool hdr_enabled;
	ChiakiMutex cb_mutex;
	ChiakiFfmpegFrameAvailable frame_available_cb;
	void *frame_available_cb_user;
	int32_t frames_lost;
	bool frame_recovered;
	int32_t session_bitrate_kbps;
	int64_t synthetic_packet_pts;
	AVRational synthetic_time_base;
	AVRational synthetic_framerate;
	double synthetic_frame_duration_us;
	double synthetic_candidate_duration_us;
	uint64_t synthetic_last_sample_time_us;
	uint8_t synthetic_candidate_count;

	ChiakiFfmpegFrameMeta frame_meta[CHIAKI_FFMPEG_FRAME_META_COUNT];
	unsigned frame_meta_next;
	ChiakiCadenceDetector cadence;
	/** log every decoded frame's size and classification (CHIAKI_CADENCE_LOG=1) */
	bool cadence_log_frames;
	uint64_t cadence_last_summary_us;
	uint64_t cadence_summary_frames;
	uint64_t cadence_summary_duplicates;
	/**
	 * Repeats are told apart by how much the decoded picture changed (framediff.h), which holds up
	 * in busy scenes where the console's repeat frames are nearly as large as new ones. Falls back
	 * to the encoded size for good when a picture cannot be read (CHIAKI_CADENCE_BY_SIZE=1 forces it).
	 */
	bool cadence_by_content;
	ChiakiFrameDiff frame_diff;
	AVFrame *frame_diff_map;
	uint64_t frame_diff_time_us;
	uint64_t frame_diff_count;
};

CHIAKI_EXPORT ChiakiErrorCode chiaki_ffmpeg_decoder_init(ChiakiFfmpegDecoder *decoder, ChiakiLog *log,
		ChiakiCodec codec, unsigned int max_fps, const char *hw_decoder_name, AVBufferRef *hw_device_ctx,
		ChiakiFfmpegFrameAvailable frame_available_cb, void *frame_available_cb_user);
CHIAKI_EXPORT void chiaki_ffmpeg_decoder_fini(ChiakiFfmpegDecoder *decoder);
CHIAKI_EXPORT bool chiaki_ffmpeg_decoder_video_sample_cb(uint8_t *buf, size_t buf_size, int32_t frames_lost, bool frame_recovered, void *user);
CHIAKI_EXPORT ChiakiFfmpegFrame chiaki_ffmpeg_decoder_pull_frame(ChiakiFfmpegDecoder *decoder, int32_t *frames_lost);
CHIAKI_EXPORT enum AVPixelFormat chiaki_ffmpeg_decoder_get_pixel_format(ChiakiFfmpegDecoder *decoder);
CHIAKI_EXPORT void chiaki_ffmpeg_decoder_get_cadence_stats(ChiakiFfmpegDecoder *decoder, ChiakiCadenceStats *stats);

/**
 * Compute the wall-clock pts (seconds) and frame duration (seconds) from raw
 * AVFrame timestamp fields and codec context timing metadata.  Exposed for
 * unit testing; normally called internally by chiaki_ffmpeg_decoder_pull_frame.
 *
 * Fallback chain for time_base: pkt_timebase → ctx_timebase → {1,1000000}.
 * Fallback chain for pts:       best_effort_timestamp → pts → 0.
 * Fallback for fps:             framerate or 60.0.
 */
CHIAKI_EXPORT void chiaki_ffmpeg_frame_get_timing(
	AVFrame *frame,
	AVRational pkt_timebase,
	AVRational ctx_timebase,
	AVRational framerate,
	double *out_pts,
	double *out_duration);

#ifdef __cplusplus
}
#endif

#endif // CHIAKI_FFMPEG_DECODER_H
