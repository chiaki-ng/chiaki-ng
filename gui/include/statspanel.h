// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_STATSPANEL_H
#define CHIAKI_STATSPANEL_H

#include <QVariantList>
#include <QWidget>

// What the statistics over a stream show
struct StatsData
{
	// The measured bitrate in Mbps, or empty without a stream
	QString bitrate;
	// {name, value, warn} rows, the second list only with detailed statistics
	QVariantList rows;
	QVariantList details;
	// From StreamHistory::Graphs
	QVariantList graphs;
	QString note;

	bool operator==(const StatsData &) const = default;
};

// Draws the statistics on a glass panel, and smaller when they would not fit the height
class StatsPanel : public QWidget
{
	public:
		static constexpr int panel_width = 300;

		explicit StatsPanel(QWidget *parent = nullptr);
		void SetData(const StatsData &data);
		void SetMaximumHeight(int height);

	protected:
		void paintEvent(QPaintEvent *event) override;

	private:
		// Paints when there is a painter, and returns the height either way
		int Layout(QPainter *painter) const;
		void Fit();

		StatsData data;
		int available = 720;
		qreal scale = 1;
};

#endif // CHIAKI_STATSPANEL_H
