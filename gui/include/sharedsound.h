// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_SHAREDSOUND_H
#define CHIAKI_SHAREDSOUND_H

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>
#include <vector>

// What this computer plays, for a microphone beside its speakers to take out again: mono, 48 kHz.
//
// One thread puts it in as it plays and another takes as much as it recorded. Either can be late for a moment, so
// some is kept. What was there at any moment of the last two seconds is more than that takes and is dropped: the
// sound would come after its own echo for good, where an echo canceller can't find it.
class PlayedSound
{
	friend class PartyVoiceTest;

	public:
		static constexpr size_t most_samples = 5760;
		// Long enough to see the latest of the late ones, as dropping what one of them still needs is a jump as well
		static constexpr size_t watched_samples = 96000;
		// Not worth a jump, which the echo canceller has to get used to
		static constexpr size_t spare_samples = 480;

		// Nothing is kept while no microphone asks for it
		void SetWanted(bool wanted)
		{
			const std::lock_guard lock(mutex);
			this->wanted = wanted;
			samples.clear();
			Watch();
		}
		bool IsWanted() const { return wanted; }

		void Put(std::span<const int16_t> played)
		{
			if(!wanted)
				return;
			const std::lock_guard lock(mutex);
			samples.insert(samples.end(), played.begin(), played.end());
			if(samples.size() > most_samples)
				samples.erase(samples.begin(), samples.end() - most_samples);
		}

		// Adds it to what is in mixed already
		void MixInto(std::span<int16_t> mixed)
		{
			const std::lock_guard lock(mutex);
			const size_t count = std::min(mixed.size(), samples.size());
			for(size_t i = 0; i < count; i++)
				mixed[i] = static_cast<int16_t>(std::clamp(mixed[i] + samples[i], INT16_MIN, INT16_MAX));
			samples.erase(samples.begin(), samples.begin() + static_cast<std::ptrdiff_t>(count));
			least = std::min(least, samples.size());
			taken += mixed.size();
			if(taken < watched_samples)
				return;
			if(least > spare_samples)
				samples.erase(samples.begin(), samples.begin() + static_cast<std::ptrdiff_t>(least));
			Watch();
		}

	private:
		void Watch()
		{
			taken = 0;
			least = most_samples;
		}

		std::mutex mutex;
		std::atomic<bool> wanted = false;
		std::vector<int16_t> samples;
		// Since when it is watched, and the least that was left after a turn
		size_t taken = 0;
		size_t least = most_samples;
};

// The two sounds that play at once: each one's microphone hears the other as well
struct SharedSound
{
	// For the party's microphone
	PlayedSound game;
	// For the stream's microphone
	PlayedSound party;
	// How much the party's output takes at a time, which decides how late its echo can come
	std::atomic<int> party_buffer_ms = 10;
};

#endif // CHIAKI_SHAREDSOUND_H
