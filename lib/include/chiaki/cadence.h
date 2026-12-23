// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_CADENCE_H
#define CHIAKI_CADENCE_H

#include "common.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Frame cadence detection for the video stream.
 *
 * The console streams at a fixed rate (usually 60 fps) even when the game itself renders
 * at a lower rate. A game locked to 30 fps then shows up as "new frame, repeat, new frame,
 * repeat, ...", and the encoder turns each repeat into a nearly empty P-frame.
 *
 * The detector gets one number per frame that is small for a repeat and large for new
 * content: how much the decoded picture changed (see framediff.h), or the encoded size of the
 * frame where the picture cannot be read. It classifies frames as "large" (new content) or
 * "small" (likely a repeat):
 *  - against an envelope of recent large frames that rises at once and decays within a few
 *    frames, so it follows the scene getting more or less complex. Encoders at a constant
 *    bitrate still spend bits on repeats to refine quality, so repeats are not necessarily
 *    tiny, only clearly smaller than the new frames around them.
 *  - against a slowly decaying reference of typical frame sizes, so the tiny frames of a static
 *    scene keep counting as small for a few seconds.
 * It then tracks how many small frames follow each large one and derives the cadence from
 * that. Only in CHIAKI_CADENCE_MODE_HALF does it mark frames as duplicates, and it never marks
 * a large frame as a duplicate, so a misdetection can at worst drop a frame that was almost
 * identical to the previous one.
 */

#define CHIAKI_CADENCE_SIZE_WINDOW 64
#define CHIAKI_CADENCE_GAP_WINDOW 32

typedef enum chiaki_cadence_mode_t
{
	/** not enough data yet */
	CHIAKI_CADENCE_MODE_UNKNOWN = 0,
	/** every stream frame carries new content (game runs at the stream rate) */
	CHIAKI_CADENCE_MODE_FULL,
	/** every second stream frame repeats the previous one (e.g. 30 fps game in a 60 fps stream) */
	CHIAKI_CADENCE_MODE_HALF,
	/** no stable pattern (frame rate drops, unlocked frame rate, ...) */
	CHIAKI_CADENCE_MODE_VARIABLE
} ChiakiCadenceMode;

typedef struct chiaki_cadence_params_t
{
	/** a frame is small if its size is below this fraction of the envelope of recent large frames */
	double envelope_ratio;
	/** per-frame decay of the envelope (it rises at once to any larger frame) */
	double envelope_release;
	/** a frame is also small if its size is below this fraction of the slow reference size */
	double small_frame_ratio;
	/** per-frame decay of the slow reference size (it rises at once to the 75th percentile) */
	double reference_decay;
	/** number of frames whose sizes must be known before frames are classified */
	unsigned min_size_samples;
	/** number of gaps (runs of small frames after a large one) needed to decide a mode */
	unsigned min_gaps;
	/** share of matching gaps needed to enter a mode */
	double enter_fraction;
	/** share of matching gaps needed to stay in a mode once entered */
	double leave_fraction;
	/** runs of small frames longer than this are treated as a static scene and ignored */
	unsigned static_gap_limit;
} ChiakiCadenceParams;

typedef struct chiaki_cadence_result_t
{
	/** the frame repeats the previous new frame and does not need to be presented */
	bool duplicate;
	/** size-based classification of this frame */
	bool small;
	/** cadence after this frame was taken into account */
	ChiakiCadenceMode mode;
	/** number of stream frames a new frame stays on screen in the current mode (1 or 2) */
	unsigned repeat;
} ChiakiCadenceResult;

typedef struct chiaki_cadence_stats_t
{
	ChiakiCadenceMode mode;
	uint64_t frames_total;
	uint64_t frames_small;
	uint64_t frames_duplicate;
	uint64_t mode_changes;
	/** slowly decaying 75th percentile of recent frame sizes */
	double reference_size;
	/** envelope of recent large frames */
	double envelope;
	/** share of recent gaps with no small frame between two large ones */
	double full_fraction;
	/** share of recent gaps with exactly one small frame between two large ones */
	double half_fraction;
	unsigned gaps_count;
} ChiakiCadenceStats;

typedef struct chiaki_cadence_detector_t
{
	ChiakiCadenceParams params;

	uint32_t sizes[CHIAKI_CADENCE_SIZE_WINDOW];
	unsigned sizes_count;
	unsigned sizes_next;

	uint8_t gaps[CHIAKI_CADENCE_GAP_WINDOW];
	unsigned gaps_count;
	unsigned gaps_next;

	bool have_large;
	unsigned smalls_since_large;
	unsigned frames_since_new;

	ChiakiCadenceMode mode;
	double reference_size;
	double envelope;
	double full_fraction;
	double half_fraction;

	uint64_t frames_total;
	uint64_t frames_small;
	uint64_t frames_duplicate;
	uint64_t mode_changes;
} ChiakiCadenceDetector;

CHIAKI_EXPORT void chiaki_cadence_params_default(ChiakiCadenceParams *params);

/**
 * @param params NULL for defaults
 */
CHIAKI_EXPORT void chiaki_cadence_detector_init(ChiakiCadenceDetector *detector, const ChiakiCadenceParams *params);

/**
 * Forget everything learned so far, e.g. when the stream restarts or changes resolution.
 */
CHIAKI_EXPORT void chiaki_cadence_detector_reset(ChiakiCadenceDetector *detector);

/**
 * Feed the next frame of the stream, in decode order.
 *
 * @param encoded_size how much the frame differs from the previous one: the picture difference
 *        (framediff.h) or the size of the compressed frame in bytes
 * @param discontinuity true if frames were lost right before this one or it was recovered
 *        from an error; such a frame is never marked as a duplicate and the run of small
 *        frames spanning the gap is not counted
 */
CHIAKI_EXPORT ChiakiCadenceResult chiaki_cadence_detector_push(ChiakiCadenceDetector *detector,
		size_t encoded_size, bool discontinuity);

CHIAKI_EXPORT void chiaki_cadence_detector_get_stats(const ChiakiCadenceDetector *detector, ChiakiCadenceStats *stats);

CHIAKI_EXPORT const char *chiaki_cadence_mode_name(ChiakiCadenceMode mode);

#ifdef __cplusplus
}
#endif

#endif // CHIAKI_CADENCE_H
