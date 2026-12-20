// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_DECODETIMER_H
#define CHIAKI_DECODETIMER_H

#include <atomic>
#include <cstdint>
#include <deque>
#include <utility>

// How long a decoder takes from a packet to its picture. A decoder can hold several packets before
// the first picture comes out, so each is found again by its timestamp.
class DecodeTimer
{
	public:
		void Sent(int64_t pts, uint64_t now_us)
		{
			// Packets that never became a picture would pile up
			if(sent.size() >= limit)
				sent.pop_front();
			sent.emplace_back(pts, now_us);
		}

		void Got(int64_t pts, uint64_t now_us)
		{
			while(!sent.empty() && sent.front().first < pts)
				sent.pop_front();
			if(sent.empty() || sent.front().first != pts)
				return;
			const uint64_t took = now_us - sent.front().second;
			sent.pop_front();
			const uint64_t before = smoothed_us.load(std::memory_order_relaxed);
			smoothed_us.store(before ? (before * 15 + took) / 16 : took, std::memory_order_relaxed);
		}

		// Smoothed, or 0 before the first picture. Safe from any thread, unlike the rest.
		double Ms() const { return static_cast<double>(smoothed_us.load(std::memory_order_relaxed)) / 1000.0; }

	private:
		static constexpr std::size_t limit = 64;
		std::deque<std::pair<int64_t, uint64_t>> sent;
		std::atomic<uint64_t> smoothed_us = 0;
};

#endif // CHIAKI_DECODETIMER_H
