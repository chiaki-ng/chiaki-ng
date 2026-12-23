// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_FRAMEDIFF_H
#define CHIAKI_FRAMEDIFF_H

#include "common.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * How much a decoded picture differs from the one before it, for telling repeated frames apart
 * from new ones by content instead of by encoded size.
 *
 * A game rendering at half the stream rate makes the console encode every picture twice. The
 * second encode only refines the first (its size can be anywhere from a few hundred bytes to most
 * of a full frame in busy scenes), so the decoded pictures differ by coding noise, while a new
 * picture differs by whatever moved. The luma plane is reduced to a grid of block averages, which
 * smooths out coding noise but keeps motion, and the score is the mean absolute difference of the
 * grid against the previous picture, in 8-bit luma levels.
 */

#define CHIAKI_FRAME_DIFF_COLS 96
#define CHIAKI_FRAME_DIFF_ROWS 54
// samples per block side: each block average is taken from this many by this many pixels
#define CHIAKI_FRAME_DIFF_BLOCK_SAMPLES 4

typedef struct chiaki_frame_diff_t
{
	float grid[CHIAKI_FRAME_DIFF_ROWS * CHIAKI_FRAME_DIFF_COLS];
	bool have_grid;
	int width;
	int height;
} ChiakiFrameDiff;

CHIAKI_EXPORT void chiaki_frame_diff_init(ChiakiFrameDiff *diff);

/** Forget the previous picture (after a gap in the stream, a resolution change, ...). */
CHIAKI_EXPORT void chiaki_frame_diff_reset(ChiakiFrameDiff *diff);

/**
 * Take the next picture's luma plane and return its difference from the previous one in 8-bit
 * luma levels, or a negative value when there is no previous picture of the same size to compare
 * with (the picture is kept for the next call either way).
 *
 * @param bytes_per_sample 1 for 8-bit formats, 2 for 10/12/16-bit formats
 * @param msb_aligned for 2-byte samples: true when the value sits in the high bits (P010), false
 * when it sits in the low bits (yuv420p10)
 * @param bits significant bits per sample (8, 10, 12, 16)
 */
CHIAKI_EXPORT double chiaki_frame_diff_push(ChiakiFrameDiff *diff, const uint8_t *luma, ptrdiff_t linesize,
		int width, int height, int bytes_per_sample, bool msb_aligned, int bits);

#ifdef __cplusplus
}
#endif

#endif // CHIAKI_FRAMEDIFF_H
