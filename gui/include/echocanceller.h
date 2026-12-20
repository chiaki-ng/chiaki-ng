// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_ECHOCANCELLER_H
#define CHIAKI_ECHOCANCELLER_H

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

// Takes what the speakers play, and noise, out of what a microphone recorded. Does nothing in a build without speexdsp
class EchoCanceller
{
	public:
		// How long after it was queued the echo of a voice can still come, for a device that takes this much at a
		// time: it waits for up to one buffer and 80 ms more, plays for another buffer, and is given 100 ms for the
		// way through the hardware and the room. That is 200 ms with the usual 10 ms, and 380 ms with 100 ms
		static constexpr int TailMs(int buffer_ms) { return 180 + 2 * buffer_ms; }

		// samples: how many are given at a time, mono. The levels are how much is taken out at most
		EchoCanceller(size_t samples, int rate, int tail_ms, int noise_suppress_db, int echo_suppress_db);
		~EchoCanceller();

		// How many samples it looks back, or 0 without speexdsp
		int Reach() const;
		// Both as long as samples; recorded is changed
		void Run(std::span<int16_t> recorded, std::span<const int16_t> played);

	private:
		struct State;
		std::unique_ptr<State> state;
};

#endif // CHIAKI_ECHOCANCELLER_H
