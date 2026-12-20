// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_STREAMHISTORY_H
#define CHIAKI_STREAMHISTORY_H

#include <QList>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

// The last minute of a few measurements, for the small graphs in the detailed stats
class StreamHistory
{
	public:
		static constexpr int capacity = 60;
		static constexpr int interval_ms = 1000;

		struct Sample
		{
			double bitrate_mbps = 0;
			double round_trip_ms = 0;
			double loss_percent = 0;
			double decode_ms = 0;
		};

		void Add(const Sample &sample)
		{
			if(samples.size() >= capacity)
				samples.removeFirst();
			samples.append(sample);
		}

		void Clear() { samples.clear(); }
		const QList<Sample> &Samples() const { return samples; }

		// One {name, value, points, top} for each graph, oldest point first
		QVariantList Graphs() const;

	private:
		QList<Sample> samples;
};

#endif // CHIAKI_STREAMHISTORY_H
