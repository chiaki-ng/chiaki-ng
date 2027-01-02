// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <munit.h>

#include <chiaki/framediff.h>
#include <chiaki/cadence.h>

#include <stdlib.h>
#include <string.h>

#define W 640
#define H 360

static uint32_t rng_state = 1;

static uint32_t rng_next(void)
{
	uint32_t x = rng_state;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	rng_state = x;
	return x;
}

// a textured picture moved right by `offset` pixels
static void draw(uint8_t *luma, int offset)
{
	for(int y = 0; y < H; y++)
		for(int x = 0; x < W; x++)
		{
			const int u = x - offset;
			luma[y * W + x] = (uint8_t)(((u / 7) * 37 + (y / 5) * 53 + ((u * y) >> 6)) & 0xff);
		}
}

// coding noise: small changes on some pixels, like a refining encode of the same picture
static void add_noise(uint8_t *luma, int amplitude)
{
	for(int i = 0; i < W * H; i++)
	{
		if(rng_next() % 4)
			continue;
		int v = luma[i] + (int)(rng_next() % (2 * amplitude + 1)) - amplitude;
		luma[i] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
	}
}

static MunitResult test_first_picture_has_no_score(const MunitParameter params[], void *user)
{
	uint8_t *luma = malloc(W * H);
	draw(luma, 0);
	ChiakiFrameDiff diff;
	chiaki_frame_diff_init(&diff);
	munit_assert_double(chiaki_frame_diff_push(&diff, luma, W, W, H, 1, false, 8), <, 0.0);
	munit_assert_double(chiaki_frame_diff_push(&diff, luma, W, W, H, 1, false, 8), ==, 0.0);
	chiaki_frame_diff_reset(&diff);
	munit_assert_double(chiaki_frame_diff_push(&diff, luma, W, W, H, 1, false, 8), <, 0.0);
	// a different size is not compared either
	munit_assert_double(chiaki_frame_diff_push(&diff, luma, W, W, H / 2, 1, false, 8), <, 0.0);
	free(luma);
	return MUNIT_OK;
}

static MunitResult test_noise_is_far_below_motion(const MunitParameter params[], void *user)
{
	uint8_t *luma = malloc(W * H);
	ChiakiFrameDiff diff;
	chiaki_frame_diff_init(&diff);
	draw(luma, 0);
	chiaki_frame_diff_push(&diff, luma, W, W, H, 1, false, 8);
	add_noise(luma, 3);
	const double noise = chiaki_frame_diff_push(&diff, luma, W, W, H, 1, false, 8);
	draw(luma, 2);
	const double motion = chiaki_frame_diff_push(&diff, luma, W, W, H, 1, false, 8);
	munit_assert_double(noise, <, 0.5);
	munit_assert_double(motion, >, 10.0 * noise);
	free(luma);
	return MUNIT_OK;
}

static MunitResult test_ten_bit_formats(const MunitParameter params[], void *user)
{
	uint8_t *luma8 = malloc(W * H);
	uint16_t *msb = malloc(W * H * 2);
	uint16_t *lsb = malloc(W * H * 2);
	ChiakiFrameDiff d8, dmsb, dlsb;
	chiaki_frame_diff_init(&d8);
	chiaki_frame_diff_init(&dmsb);
	chiaki_frame_diff_init(&dlsb);
	for(int offset = 0; offset <= 3; offset += 3)
	{
		draw(luma8, offset);
		for(int i = 0; i < W * H; i++)
		{
			const uint16_t v10 = (uint16_t)(luma8[i] << 2);
			msb[i] = (uint16_t)(v10 << 6); // P010
			lsb[i] = v10; // yuv420p10
		}
		const double s8 = chiaki_frame_diff_push(&d8, luma8, W, W, H, 1, false, 8);
		const double smsb = chiaki_frame_diff_push(&dmsb, (const uint8_t *)msb, W * 2, W, H, 2, true, 10);
		const double slsb = chiaki_frame_diff_push(&dlsb, (const uint8_t *)lsb, W * 2, W, H, 2, false, 10);
		munit_assert_double_equal(s8, smsb, 6);
		munit_assert_double_equal(s8, slsb, 6);
	}
	free(luma8);
	free(msb);
	free(lsb);
	return MUNIT_OK;
}

// A busy half-rate stream where the console's repeats are almost as large as new frames: by size
// the detector cannot see the pattern, by picture difference it can.
static MunitResult test_half_rate_found_by_content(const MunitParameter params[], void *user)
{
	uint8_t *luma = malloc(W * H);
	ChiakiFrameDiff diff;
	chiaki_frame_diff_init(&diff);
	ChiakiCadenceDetector by_size, by_content;
	chiaki_cadence_detector_init(&by_size, NULL);
	chiaki_cadence_detector_init(&by_content, NULL);
	int offset = 0;
	int duplicates = 0;
	ChiakiCadenceResult rc = { 0 }, rs = { 0 };
	for(int i = 0; i < 600; i++)
	{
		const bool repeat = i % 2 == 1;
		if(repeat)
			add_noise(luma, 2);
		else
			draw(luma, offset += 1 + (int)(rng_next() % 3));
		const double score = chiaki_frame_diff_push(&diff, luma, W, W, H, 1, false, 8);
		const size_t size = repeat ? 15000 + rng_next() % 5000 : 20000 + rng_next() % 5000;
		rs = chiaki_cadence_detector_push(&by_size, size, false);
		rc = chiaki_cadence_detector_push(&by_content, score > 0.0 ? (size_t)(score * 100.0 + 0.5) : 0, score < 0.0);
		if(i >= 300)
		{
			munit_assert_int(rc.mode, ==, CHIAKI_CADENCE_MODE_HALF);
			munit_assert_int(rc.duplicate, ==, repeat);
			duplicates += rc.duplicate;
		}
	}
	munit_assert_int(duplicates, ==, 150);
	munit_assert_int(rs.mode, !=, CHIAKI_CADENCE_MODE_HALF);
	free(luma);
	return MUNIT_OK;
}

MunitTest tests_framediff[] = {
	{ "/first_picture_has_no_score", test_first_picture_has_no_score, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/noise_is_far_below_motion", test_noise_is_far_below_motion, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/ten_bit_formats", test_ten_bit_formats, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/half_rate_found_by_content", test_half_rate_found_by_content, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};
