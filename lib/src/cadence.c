// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <chiaki/cadence.h>

#include <string.h>

CHIAKI_EXPORT void chiaki_cadence_params_default(ChiakiCadenceParams *params)
{
	params->envelope_ratio = 0.5;
	// halves in about 4 frames
	params->envelope_release = 0.85;
	params->small_frame_ratio = 0.15;
	// halves in about 140 frames (2.3 s at 60 fps)
	params->reference_decay = 0.995;
	params->min_size_samples = 8;
	params->min_gaps = 24;
	params->enter_fraction = 0.9;
	params->leave_fraction = 0.7;
	params->static_gap_limit = 4;
}

static void cadence_reset_pattern(ChiakiCadenceDetector *detector)
{
	memset(detector->gaps, 0, sizeof(detector->gaps));
	detector->gaps_count = 0;
	detector->gaps_next = 0;
	detector->have_large = false;
	detector->smalls_since_large = 0;
	// the next frame is always passed on as new
	detector->frames_since_new = 1;
	detector->mode = CHIAKI_CADENCE_MODE_UNKNOWN;
	detector->full_fraction = 0.0;
	detector->half_fraction = 0.0;
}

CHIAKI_EXPORT void chiaki_cadence_detector_init(ChiakiCadenceDetector *detector, const ChiakiCadenceParams *params)
{
	memset(detector, 0, sizeof(*detector));
	if(params)
		detector->params = *params;
	else
		chiaki_cadence_params_default(&detector->params);
	if(detector->params.envelope_release < 0.0 || detector->params.envelope_release > 1.0)
		detector->params.envelope_release = 0.85;
	if(detector->params.reference_decay < 0.0 || detector->params.reference_decay > 1.0)
		detector->params.reference_decay = 0.995;
	if(detector->params.min_size_samples < 1)
		detector->params.min_size_samples = 1;
	if(detector->params.min_size_samples > CHIAKI_CADENCE_SIZE_WINDOW)
		detector->params.min_size_samples = CHIAKI_CADENCE_SIZE_WINDOW;
	if(detector->params.min_gaps < 1)
		detector->params.min_gaps = 1;
	if(detector->params.min_gaps > CHIAKI_CADENCE_GAP_WINDOW)
		detector->params.min_gaps = CHIAKI_CADENCE_GAP_WINDOW;
	cadence_reset_pattern(detector);
}

CHIAKI_EXPORT void chiaki_cadence_detector_reset(ChiakiCadenceDetector *detector)
{
	ChiakiCadenceParams params = detector->params;
	chiaki_cadence_detector_init(detector, &params);
}

static double cadence_reference_size(const ChiakiCadenceDetector *detector)
{
	unsigned n = detector->sizes_count;
	if(n == 0)
		return 0.0;
	uint32_t sorted[CHIAKI_CADENCE_SIZE_WINDOW];
	memcpy(sorted, detector->sizes, n * sizeof(uint32_t));
	// insertion sort, at most 64 elements
	for(unsigned i = 1; i < n; i++)
	{
		uint32_t v = sorted[i];
		unsigned j = i;
		while(j > 0 && sorted[j - 1] > v)
		{
			sorted[j] = sorted[j - 1];
			j--;
		}
		sorted[j] = v;
	}
	// 75th percentile: lands among the large frames as long as at most half of them are repeats
	return (double)sorted[(n * 3) / 4 < n ? (n * 3) / 4 : n - 1];
}

static void cadence_push_size(ChiakiCadenceDetector *detector, size_t size)
{
	detector->sizes[detector->sizes_next] = size > UINT32_MAX ? UINT32_MAX : (uint32_t)size;
	detector->sizes_next = (detector->sizes_next + 1) % CHIAKI_CADENCE_SIZE_WINDOW;
	if(detector->sizes_count < CHIAKI_CADENCE_SIZE_WINDOW)
		detector->sizes_count++;
}

static void cadence_push_gap(ChiakiCadenceDetector *detector, unsigned gap)
{
	detector->gaps[detector->gaps_next] = gap > UINT8_MAX ? UINT8_MAX : (uint8_t)gap;
	detector->gaps_next = (detector->gaps_next + 1) % CHIAKI_CADENCE_GAP_WINDOW;
	if(detector->gaps_count < CHIAKI_CADENCE_GAP_WINDOW)
		detector->gaps_count++;
}

static void cadence_update_mode(ChiakiCadenceDetector *detector)
{
	unsigned n = detector->gaps_count;
	if(n < detector->params.min_gaps)
		return;
	unsigned full = 0, half = 0;
	for(unsigned i = 0; i < n; i++)
	{
		if(detector->gaps[i] == 0)
			full++;
		else if(detector->gaps[i] == 1)
			half++;
	}
	detector->full_fraction = (double)full / (double)n;
	detector->half_fraction = (double)half / (double)n;

	const double enter = detector->params.enter_fraction;
	const double leave = detector->params.leave_fraction;
	ChiakiCadenceMode mode = detector->mode;
	switch(mode)
	{
		case CHIAKI_CADENCE_MODE_HALF:
			if(detector->half_fraction < leave)
				mode = detector->full_fraction >= enter ? CHIAKI_CADENCE_MODE_FULL : CHIAKI_CADENCE_MODE_VARIABLE;
			break;
		case CHIAKI_CADENCE_MODE_FULL:
			if(detector->half_fraction >= enter)
				mode = CHIAKI_CADENCE_MODE_HALF;
			else if(detector->full_fraction < leave)
				mode = CHIAKI_CADENCE_MODE_VARIABLE;
			break;
		default:
			if(detector->half_fraction >= enter)
				mode = CHIAKI_CADENCE_MODE_HALF;
			else if(detector->full_fraction >= enter)
				mode = CHIAKI_CADENCE_MODE_FULL;
			else
				mode = CHIAKI_CADENCE_MODE_VARIABLE;
			break;
	}
	if(mode != detector->mode)
	{
		if(detector->mode != CHIAKI_CADENCE_MODE_UNKNOWN)
			detector->mode_changes++;
		detector->mode = mode;
	}
}

CHIAKI_EXPORT ChiakiCadenceResult chiaki_cadence_detector_push(ChiakiCadenceDetector *detector,
		size_t encoded_size, bool discontinuity)
{
	ChiakiCadenceResult result = { 0 };

	const double percentile = cadence_reference_size(detector);
	const double decayed = detector->reference_size * detector->params.reference_decay;
	detector->reference_size = percentile > decayed ? percentile : decayed;
	const bool classify = detector->sizes_count >= detector->params.min_size_samples
		&& detector->reference_size > 0.0;
	const double size = (double)encoded_size;
	const bool small = classify
		&& (size < detector->params.envelope_ratio * detector->envelope
			|| size < detector->params.small_frame_ratio * detector->reference_size);
	cadence_push_size(detector, encoded_size);
	// the envelope used for the next frame
	detector->envelope *= detector->params.envelope_release;
	if(size > detector->envelope)
		detector->envelope = size;

	if(discontinuity)
	{
		// the run of small frames across the gap says nothing about the cadence
		detector->have_large = false;
		detector->smalls_since_large = 0;
	}

	if(classify)
	{
		if(!small)
		{
			if(detector->have_large && detector->smalls_since_large <= detector->params.static_gap_limit)
				cadence_push_gap(detector, detector->smalls_since_large);
			detector->have_large = true;
			detector->smalls_since_large = 0;
		}
		else if(detector->have_large && detector->smalls_since_large < UINT8_MAX)
			detector->smalls_since_large++;
		cadence_update_mode(detector);
	}

	detector->frames_since_new++;
	bool duplicate = detector->mode == CHIAKI_CADENCE_MODE_HALF
		&& small
		&& !discontinuity
		&& detector->frames_since_new < 2;
	// in a static scene every frame is small; passing on every second one keeps the phase
	if(!duplicate)
		detector->frames_since_new = 0;

	detector->frames_total++;
	if(small)
		detector->frames_small++;
	if(duplicate)
		detector->frames_duplicate++;

	result.duplicate = duplicate;
	result.small = small;
	result.mode = detector->mode;
	result.repeat = detector->mode == CHIAKI_CADENCE_MODE_HALF ? 2 : 1;
	return result;
}

CHIAKI_EXPORT void chiaki_cadence_detector_get_stats(const ChiakiCadenceDetector *detector, ChiakiCadenceStats *stats)
{
	stats->mode = detector->mode;
	stats->frames_total = detector->frames_total;
	stats->frames_small = detector->frames_small;
	stats->frames_duplicate = detector->frames_duplicate;
	stats->mode_changes = detector->mode_changes;
	stats->reference_size = detector->reference_size;
	stats->envelope = detector->envelope;
	stats->full_fraction = detector->full_fraction;
	stats->half_fraction = detector->half_fraction;
	stats->gaps_count = detector->gaps_count;
}

CHIAKI_EXPORT const char *chiaki_cadence_mode_name(ChiakiCadenceMode mode)
{
	switch(mode)
	{
		case CHIAKI_CADENCE_MODE_FULL:
			return "full";
		case CHIAKI_CADENCE_MODE_HALF:
			return "half";
		case CHIAKI_CADENCE_MODE_VARIABLE:
			return "variable";
		default:
			return "unknown";
	}
}
