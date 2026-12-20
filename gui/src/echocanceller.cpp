// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "echocanceller.h"

#if CHIAKI_GUI_ENABLE_SPEEX
#include <speex/speex_echo.h>
#include <speex/speex_preprocess.h>

#include <algorithm>
#include <vector>

struct EchoCanceller::State
{
	SpeexEchoState *echo;
	SpeexPreprocessState *preprocess;
	std::vector<int16_t> clean;
};

EchoCanceller::EchoCanceller(size_t samples, int rate, int tail_ms, int noise_suppress_db, int echo_suppress_db)
	: state(std::make_unique<State>())
{
	state->echo = speex_echo_state_init(static_cast<int>(samples), rate / 1000 * tail_ms);
	state->preprocess = speex_preprocess_state_init(static_cast<int>(samples), rate);
	state->clean.resize(samples);
	speex_echo_ctl(state->echo, SPEEX_ECHO_SET_SAMPLING_RATE, &rate);
	speex_preprocess_ctl(state->preprocess, SPEEX_PREPROCESS_SET_ECHO_STATE, state->echo);
	int noise = -noise_suppress_db;
	int echo = -echo_suppress_db;
	speex_preprocess_ctl(state->preprocess, SPEEX_PREPROCESS_SET_NOISE_SUPPRESS, &noise);
	speex_preprocess_ctl(state->preprocess, SPEEX_PREPROCESS_SET_ECHO_SUPPRESS, &echo);
}

EchoCanceller::~EchoCanceller()
{
	speex_preprocess_state_destroy(state->preprocess);
	speex_echo_state_destroy(state->echo);
}

int EchoCanceller::Reach() const
{
	int samples = 0;
	speex_echo_ctl(state->echo, SPEEX_ECHO_GET_IMPULSE_RESPONSE_SIZE, &samples);
	return samples;
}

void EchoCanceller::Run(std::span<int16_t> recorded, std::span<const int16_t> played)
{
	speex_echo_cancellation(state->echo, recorded.data(), played.data(), state->clean.data());
	speex_preprocess_run(state->preprocess, state->clean.data());
	std::ranges::copy(state->clean, recorded.begin());
}
#else
struct EchoCanceller::State
{
};

EchoCanceller::EchoCanceller(size_t, int, int, int, int) {}
EchoCanceller::~EchoCanceller() = default;
int EchoCanceller::Reach() const { return 0; }
void EchoCanceller::Run(std::span<int16_t>, std::span<const int16_t>) {}
#endif
