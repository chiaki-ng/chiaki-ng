// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <munit.h>

#include <chiaki/cadence.h>

#define LARGE_MIN 8000
#define LARGE_MAX 14000
#define SMALL_MIN 150
#define SMALL_MAX 600

static uint32_t rng_state;

static void rng_seed(uint32_t seed)
{
	rng_state = seed ? seed : 1;
}

static uint32_t rng_next(void)
{
	// xorshift32, deterministic across platforms
	uint32_t x = rng_state;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	rng_state = x;
	return x;
}

static size_t rng_range(uint32_t min, uint32_t max)
{
	return min + rng_next() % (max - min + 1);
}

static size_t large_size(void) { return rng_range(LARGE_MIN, LARGE_MAX); }
static size_t small_size(void) { return rng_range(SMALL_MIN, SMALL_MAX); }

typedef struct frame_count_t
{
	unsigned total;
	unsigned duplicates;
	unsigned large_duplicates;
	unsigned consecutive_duplicates;
	bool last_duplicate;
} FrameCount;

static ChiakiCadenceResult push(ChiakiCadenceDetector *detector, size_t size, bool large, bool discontinuity, FrameCount *count)
{
	ChiakiCadenceResult r = chiaki_cadence_detector_push(detector, size, discontinuity);
	if(count)
	{
		count->total++;
		if(r.duplicate)
		{
			count->duplicates++;
			if(large)
				count->large_duplicates++;
			if(count->last_duplicate)
				count->consecutive_duplicates++;
		}
		count->last_duplicate = r.duplicate;
	}
	return r;
}

static void push_full(ChiakiCadenceDetector *detector, unsigned frames, FrameCount *count)
{
	for(unsigned i = 0; i < frames; i++)
		push(detector, large_size(), true, false, count);
}

static void push_half(ChiakiCadenceDetector *detector, unsigned frames, FrameCount *count)
{
	for(unsigned i = 0; i < frames; i++)
	{
		bool large = (i % 2) == 0;
		push(detector, large ? large_size() : small_size(), large, false, count);
	}
}

static MunitResult test_full_rate(const MunitParameter params[], void *user)
{
	rng_seed(1);
	ChiakiCadenceDetector detector;
	chiaki_cadence_detector_init(&detector, NULL);
	FrameCount count = { 0 };
	push_full(&detector, 600, &count);

	munit_assert_int(detector.mode, ==, CHIAKI_CADENCE_MODE_FULL);
	munit_assert_uint(count.duplicates, ==, 0);
	return MUNIT_OK;
}

static MunitResult test_half_rate(const MunitParameter params[], void *user)
{
	rng_seed(2);
	ChiakiCadenceDetector detector;
	chiaki_cadence_detector_init(&detector, NULL);
	push_half(&detector, 200, NULL);
	munit_assert_int(detector.mode, ==, CHIAKI_CADENCE_MODE_HALF);

	FrameCount count = { 0 };
	push_half(&detector, 600, &count);
	munit_assert_int(detector.mode, ==, CHIAKI_CADENCE_MODE_HALF);
	// once locked, every repeat is dropped and nothing else
	munit_assert_uint(count.duplicates, ==, 300);
	munit_assert_uint(count.large_duplicates, ==, 0);
	munit_assert_uint(count.consecutive_duplicates, ==, 0);

	ChiakiCadenceResult r = chiaki_cadence_detector_push(&detector, large_size(), false);
	munit_assert_uint(r.repeat, ==, 2);
	return MUNIT_OK;
}

static MunitResult test_half_rate_detected_within_two_seconds(const MunitParameter params[], void *user)
{
	rng_seed(3);
	ChiakiCadenceDetector detector;
	chiaki_cadence_detector_init(&detector, NULL);
	unsigned frames = 0;
	for(; frames < 120 && detector.mode != CHIAKI_CADENCE_MODE_HALF; frames++)
	{
		bool large = (frames % 2) == 0;
		chiaki_cadence_detector_push(&detector, large ? large_size() : small_size(), false);
	}
	munit_assert_int(detector.mode, ==, CHIAKI_CADENCE_MODE_HALF);
	munit_assert_uint(frames, <=, 120);
	return MUNIT_OK;
}

static MunitResult test_static_scene_keeps_phase(const MunitParameter params[], void *user)
{
	rng_seed(4);
	ChiakiCadenceDetector detector;
	chiaki_cadence_detector_init(&detector, NULL);
	push_half(&detector, 300, NULL);
	munit_assert_int(detector.mode, ==, CHIAKI_CADENCE_MODE_HALF);

	// a menu or paused scene: every frame is tiny, including the new ones
	FrameCount count = { 0 };
	for(unsigned i = 0; i < 60; i++)
		push(&detector, small_size(), false, false, &count);
	munit_assert_int(detector.mode, ==, CHIAKI_CADENCE_MODE_HALF);
	munit_assert_uint(count.duplicates, ==, 30);
	munit_assert_uint(count.consecutive_duplicates, ==, 0);

	// motion resumes
	FrameCount after = { 0 };
	push_half(&detector, 200, &after);
	munit_assert_int(detector.mode, ==, CHIAKI_CADENCE_MODE_HALF);
	munit_assert_uint(after.large_duplicates, ==, 0);
	munit_assert_uint(after.consecutive_duplicates, ==, 0);
	// right after a long static scene the split may sit low for a moment and let a repeat through
	munit_assert_uint(after.duplicates, >=, 95);
	return MUNIT_OK;
}

static MunitResult test_occasional_small_frames_at_full_rate(const MunitParameter params[], void *user)
{
	rng_seed(5);
	ChiakiCadenceDetector detector;
	chiaki_cadence_detector_init(&detector, NULL);
	FrameCount count = { 0 };
	// a 60 fps game where one frame in ten barely changes
	for(unsigned i = 0; i < 1200; i++)
	{
		bool large = (rng_next() % 10) != 0;
		push(&detector, large ? large_size() : small_size(), large, false, &count);
	}
	munit_assert_int(detector.mode, !=, CHIAKI_CADENCE_MODE_HALF);
	munit_assert_uint(count.duplicates, ==, 0);
	return MUNIT_OK;
}

static MunitResult test_third_rate_is_variable(const MunitParameter params[], void *user)
{
	rng_seed(6);
	ChiakiCadenceDetector detector;
	chiaki_cadence_detector_init(&detector, NULL);
	FrameCount count = { 0 };
	// 20 fps in a 60 fps stream: new, repeat, repeat
	for(unsigned i = 0; i < 600; i++)
	{
		bool large = (i % 3) == 0;
		push(&detector, large ? large_size() : small_size(), large, false, &count);
	}
	munit_assert_int(detector.mode, ==, CHIAKI_CADENCE_MODE_VARIABLE);
	munit_assert_uint(count.duplicates, ==, 0);
	return MUNIT_OK;
}

static MunitResult test_half_to_full_transition(const MunitParameter params[], void *user)
{
	rng_seed(7);
	ChiakiCadenceDetector detector;
	chiaki_cadence_detector_init(&detector, NULL);
	push_half(&detector, 300, NULL);
	munit_assert_int(detector.mode, ==, CHIAKI_CADENCE_MODE_HALF);

	// the game switches to 60 fps (e.g. a cutscene ends)
	FrameCount count = { 0 };
	push_full(&detector, 300, &count);
	munit_assert_int(detector.mode, ==, CHIAKI_CADENCE_MODE_FULL);
	// large frames are never dropped, even while still locked to the old cadence
	munit_assert_uint(count.duplicates, ==, 0);

	ChiakiCadenceStats stats;
	chiaki_cadence_detector_get_stats(&detector, &stats);
	munit_assert_uint(stats.mode_changes, >=, 1);
	return MUNIT_OK;
}

static MunitResult test_drop_to_20_fps_leaves_half(const MunitParameter params[], void *user)
{
	rng_seed(8);
	ChiakiCadenceDetector detector;
	chiaki_cadence_detector_init(&detector, NULL);
	push_half(&detector, 300, NULL);
	munit_assert_int(detector.mode, ==, CHIAKI_CADENCE_MODE_HALF);

	FrameCount count = { 0 };
	for(unsigned i = 0; i < 300; i++)
	{
		bool large = (i % 3) == 0;
		push(&detector, large ? large_size() : small_size(), large, false, &count);
	}
	munit_assert_int(detector.mode, ==, CHIAKI_CADENCE_MODE_VARIABLE);
	munit_assert_uint(count.large_duplicates, ==, 0);
	munit_assert_uint(count.consecutive_duplicates, ==, 0);
	return MUNIT_OK;
}

static MunitResult test_discontinuity_is_never_duplicate(const MunitParameter params[], void *user)
{
	rng_seed(9);
	ChiakiCadenceDetector detector;
	chiaki_cadence_detector_init(&detector, NULL);
	push_half(&detector, 300, NULL);
	munit_assert_int(detector.mode, ==, CHIAKI_CADENCE_MODE_HALF);

	// a large frame followed by a small one that arrives after a loss
	chiaki_cadence_detector_push(&detector, large_size(), false);
	ChiakiCadenceResult r = chiaki_cadence_detector_push(&detector, small_size(), true);
	munit_assert_false(r.duplicate);
	munit_assert_int(r.mode, ==, CHIAKI_CADENCE_MODE_HALF);

	// the cadence survives single losses
	FrameCount count = { 0 };
	push_half(&detector, 100, &count);
	munit_assert_int(detector.mode, ==, CHIAKI_CADENCE_MODE_HALF);
	munit_assert_uint(count.large_duplicates, ==, 0);
	return MUNIT_OK;
}

static MunitResult test_reset(const MunitParameter params[], void *user)
{
	rng_seed(10);
	ChiakiCadenceDetector detector;
	chiaki_cadence_detector_init(&detector, NULL);
	push_half(&detector, 300, NULL);
	munit_assert_int(detector.mode, ==, CHIAKI_CADENCE_MODE_HALF);

	chiaki_cadence_detector_reset(&detector);
	munit_assert_int(detector.mode, ==, CHIAKI_CADENCE_MODE_UNKNOWN);
	ChiakiCadenceResult r = chiaki_cadence_detector_push(&detector, small_size(), false);
	munit_assert_false(r.duplicate);
	munit_assert_false(r.small);
	munit_assert_uint(r.repeat, ==, 1);
	return MUNIT_OK;
}

static MunitResult test_custom_ratio(const MunitParameter params[], void *user)
{
	rng_seed(11);
	ChiakiCadenceParams p;
	chiaki_cadence_params_default(&p);
	p.small_frame_ratio = 0.5;
	ChiakiCadenceDetector detector;
	chiaki_cadence_detector_init(&detector, &p);
	p.envelope_ratio = 0.0;
	// with the envelope disabled, repeats a third of a new frame are missed at 0.15 and caught at 0.5
	for(unsigned i = 0; i < 300; i++)
		chiaki_cadence_detector_push(&detector, (i % 2) == 0 ? rng_range(9000, 11000) : rng_range(2500, 3500), false);
	munit_assert_int(detector.mode, ==, CHIAKI_CADENCE_MODE_HALF);
	return MUNIT_OK;
}

static MunitResult test_refined_repeats(const MunitParameter params[], void *user)
{
	rng_seed(12);
	ChiakiCadenceDetector detector;
	chiaki_cadence_detector_init(&detector, NULL);
	// a constant bitrate encoder spends bits on repeats too: about a fifth of a new frame,
	// above small_frame_ratio, but still clearly a separate cluster
	FrameCount count = { 0 };
	for(unsigned i = 0; i < 600; i++)
	{
		bool large = (i % 2) == 0;
		push(&detector, large ? rng_range(30000, 33000) : rng_range(6000, 7600), large, false, &count);
	}
	munit_assert_int(detector.mode, ==, CHIAKI_CADENCE_MODE_HALF);
	munit_assert_uint(count.large_duplicates, ==, 0);
	munit_assert_uint(count.duplicates, >=, 250);
	return MUNIT_OK;
}

static MunitResult test_keyframes_are_not_a_cluster(const MunitParameter params[], void *user)
{
	rng_seed(13);
	ChiakiCadenceDetector detector;
	chiaki_cadence_detector_init(&detector, NULL);
	FrameCount count = { 0 };
	// 60 fps with a keyframe ten times the usual size every 30 frames
	for(unsigned i = 0; i < 900; i++)
		push(&detector, (i % 30) == 0 ? rng_range(150000, 200000) : large_size(), true, false, &count);
	munit_assert_int(detector.mode, ==, CHIAKI_CADENCE_MODE_FULL);
	munit_assert_uint(count.duplicates, ==, 0);
	return MUNIT_OK;
}

static MunitResult test_outliers_at_start(const MunitParameter params[], void *user)
{
	rng_seed(14);
	ChiakiCadenceDetector detector;
	chiaki_cadence_detector_init(&detector, NULL);
	// a stream starts with a huge keyframe followed by a nearly empty frame
	chiaki_cadence_detector_push(&detector, 180000, false);
	chiaki_cadence_detector_push(&detector, 850, false);
	unsigned frames = 2;
	for(; frames < 200 && detector.mode != CHIAKI_CADENCE_MODE_HALF; frames++)
	{
		bool large = (frames % 2) == 0;
		chiaki_cadence_detector_push(&detector, large ? rng_range(27000, 32000) : rng_range(5000, 9000), false);
	}
	munit_assert_int(detector.mode, ==, CHIAKI_CADENCE_MODE_HALF);
	// one second at 60 fps plus a little margin
	munit_assert_uint(frames, <=, 80);
	ChiakiCadenceStats stats;
	chiaki_cadence_detector_get_stats(&detector, &stats);
	munit_assert_uint(stats.mode_changes, ==, 0);
	return MUNIT_OK;
}

static MunitResult test_complexity_change_at_half_rate(const MunitParameter params[], void *user)
{
	rng_seed(15);
	ChiakiCadenceDetector detector;
	chiaki_cadence_detector_init(&detector, NULL);
	FrameCount count = { 0 };
	// a 30 fps game moving from a simple to a detailed area: new frames grow from about 4 kB to
	// 40 kB, repeats from 0.4 kB to 9 kB, so the repeats of the detailed part are larger than
	// the new frames of the simple part
	for(unsigned i = 0; i < 600; i++)
	{
		double k = i < 200 ? 1.0 : (i < 400 ? 1.0 + 9.0 * (double)(i - 200) / 200.0 : 10.0);
		bool large = (i % 2) == 0;
		size_t size = large ? (size_t)(k * (double)rng_range(3600, 4200)) : (size_t)(k * (double)rng_range(350, 450) * (i < 200 ? 1.0 : 2.2));
		push(&detector, size, large, false, &count);
	}
	munit_assert_int(detector.mode, ==, CHIAKI_CADENCE_MODE_HALF);
	ChiakiCadenceStats stats;
	chiaki_cadence_detector_get_stats(&detector, &stats);
	munit_assert_uint(stats.mode_changes, ==, 0);
	munit_assert_uint(count.large_duplicates, ==, 0);
	// everything after the first second is dropped
	munit_assert_uint(count.duplicates, >=, 270);
	return MUNIT_OK;
}

static MunitResult test_mode_names(const MunitParameter params[], void *user)
{
	munit_assert_string_equal(chiaki_cadence_mode_name(CHIAKI_CADENCE_MODE_UNKNOWN), "unknown");
	munit_assert_string_equal(chiaki_cadence_mode_name(CHIAKI_CADENCE_MODE_FULL), "full");
	munit_assert_string_equal(chiaki_cadence_mode_name(CHIAKI_CADENCE_MODE_HALF), "half");
	munit_assert_string_equal(chiaki_cadence_mode_name(CHIAKI_CADENCE_MODE_VARIABLE), "variable");
	return MUNIT_OK;
}

MunitTest tests_cadence[] = {
	{ "/full_rate", test_full_rate, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/half_rate", test_half_rate, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/half_rate_detected_within_two_seconds", test_half_rate_detected_within_two_seconds, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/static_scene_keeps_phase", test_static_scene_keeps_phase, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/occasional_small_frames_at_full_rate", test_occasional_small_frames_at_full_rate, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/third_rate_is_variable", test_third_rate_is_variable, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/half_to_full_transition", test_half_to_full_transition, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/drop_to_20_fps_leaves_half", test_drop_to_20_fps_leaves_half, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/discontinuity_is_never_duplicate", test_discontinuity_is_never_duplicate, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/reset", test_reset, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/custom_ratio", test_custom_ratio, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/refined_repeats", test_refined_repeats, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/keyframes_are_not_a_cluster", test_keyframes_are_not_a_cluster, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/outliers_at_start", test_outliers_at_start, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/complexity_change_at_half_rate", test_complexity_change_at_half_rate, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/mode_names", test_mode_names, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};
