// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_PACKETLOSSWARNING_H
#define CHIAKI_PACKETLOSSWARNING_H

#include <optional>

// Says when packet loss is worth a warning: only once it has lasted, and until it has stayed away
class PacketLossWarning
{
	public:
		static constexpr int samples_to_raise = 3;
		static constexpr int samples_to_clear = 6;
		static constexpr int sample_interval_ms = 500;
		// Loss below this part of the limit counts as gone
		static constexpr double clear_share = 0.25;

		// Takes the loss since the last sample and the limit, both in percent
		void Sample(double percent, double limit)
		{
			const bool high = percent > limit;
			const bool low = percent <= limit * clear_share;
			if(!shown)
			{
				run = high ? run + 1 : 0;
				if(run < samples_to_raise)
					return;
				shown = percent;
				run = 0;
				return;
			}
			run = low ? run + 1 : 0;
			if(!low)
				shown = percent;
			else if(run >= samples_to_clear)
				Reset();
		}

		void Reset()
		{
			shown.reset();
			run = 0;
		}

		// The loss to show in percent, or nothing while there is no warning
		const std::optional<double> &Percent() const { return shown; }

	private:
		std::optional<double> shown;
		int run = 0;
};

#endif // CHIAKI_PACKETLOSSWARNING_H
