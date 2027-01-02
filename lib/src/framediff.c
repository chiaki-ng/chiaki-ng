// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <chiaki/framediff.h>

#include <math.h>
#include <string.h>

CHIAKI_EXPORT void chiaki_frame_diff_init(ChiakiFrameDiff *diff)
{
	memset(diff, 0, sizeof(*diff));
}

CHIAKI_EXPORT void chiaki_frame_diff_reset(ChiakiFrameDiff *diff)
{
	diff->have_grid = false;
}

static inline unsigned frame_diff_sample(const uint8_t *row, int x, int bytes_per_sample, bool msb_aligned, int shift)
{
	if(bytes_per_sample == 1)
		return row[x];
	uint16_t v;
	memcpy(&v, row + (size_t)x * 2, sizeof(v));
	return msb_aligned ? (unsigned)(v >> 8) : (unsigned)(v >> shift);
}

CHIAKI_EXPORT double chiaki_frame_diff_push(ChiakiFrameDiff *diff, const uint8_t *luma, ptrdiff_t linesize,
		int width, int height, int bytes_per_sample, bool msb_aligned, int bits)
{
	const int cols = CHIAKI_FRAME_DIFF_COLS;
	const int rows = CHIAKI_FRAME_DIFF_ROWS;
	const int n = CHIAKI_FRAME_DIFF_BLOCK_SAMPLES;
	if(!luma || width < cols || height < rows || (bytes_per_sample != 1 && bytes_per_sample != 2))
	{
		diff->have_grid = false;
		return -1.0;
	}
	// low-aligned 10/12-bit samples down to 8 bits
	const int shift = bits > 8 ? bits - 8 : 0;
	const bool comparable = diff->have_grid && diff->width == width && diff->height == height;
	double sum = 0.0;
	for(int by = 0; by < rows; by++)
	{
		// sample points spread evenly inside the block, away from its edges
		const int y0 = (int)(((int64_t)by * height) / rows);
		const int y1 = (int)(((int64_t)(by + 1) * height) / rows);
		for(int bx = 0; bx < cols; bx++)
		{
			const int x0 = (int)(((int64_t)bx * width) / cols);
			const int x1 = (int)(((int64_t)(bx + 1) * width) / cols);
			unsigned acc = 0;
			for(int sy = 0; sy < n; sy++)
			{
				const int y = y0 + ((2 * sy + 1) * (y1 - y0)) / (2 * n);
				const uint8_t *row = luma + (ptrdiff_t)y * linesize;
				for(int sx = 0; sx < n; sx++)
				{
					const int x = x0 + ((2 * sx + 1) * (x1 - x0)) / (2 * n);
					acc += frame_diff_sample(row, x, bytes_per_sample, msb_aligned, shift);
				}
			}
			const float mean = (float)acc / (float)(n * n);
			float *cell = &diff->grid[by * cols + bx];
			if(comparable)
				sum += fabsf(mean - *cell);
			*cell = mean;
		}
	}
	diff->width = width;
	diff->height = height;
	diff->have_grid = true;
	return comparable ? sum / (double)(rows * cols) : -1.0;
}
