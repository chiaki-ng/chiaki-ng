// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "statspanel.h"

#include <QCoreApplication>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>

// The colours of Theme.qml
static const QColor panel_color(18, 26, 38, 205);
static const QColor edge_color(255, 255, 255, 31);
static const QColor text_color("#f2f5f7");
static const QColor dim_color(242, 245, 247, 166);
static const QColor accent_color("#cddc28");
static const QColor warn_color("#f2b84a");

static constexpr int margin = 16;
static constexpr int row_height = 20;
static constexpr int graph_height = 50;
static constexpr int gap = 10;

static QFont Sized(int pixels, QFont::Weight weight = QFont::Normal)
{
	QFont font;
	font.setPixelSize(pixels);
	font.setWeight(weight);
	return font;
}

StatsPanel::StatsPanel(QWidget *parent) : QWidget(parent)
{
	setAttribute(Qt::WA_TranslucentBackground);
	setAttribute(Qt::WA_TransparentForMouseEvents);
	Fit();
}

void StatsPanel::SetData(const StatsData &next)
{
	if(next == data)
		return;
	data = next;
	Fit();
	update();
}

void StatsPanel::SetMaximumHeight(int height)
{
	available = std::max(height, 100);
	Fit();
}

void StatsPanel::Fit()
{
	const int height = Layout(nullptr);
	scale = std::min(1.0, static_cast<qreal>(available) / height);
	setFixedSize(qRound(panel_width * scale), qRound(height * scale));
}

void StatsPanel::paintEvent(QPaintEvent *)
{
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.scale(scale, scale);
	const QRectF area(0.5, 0.5, panel_width - 1, Layout(nullptr) - 1);
	painter.setPen(edge_color);
	painter.setBrush(panel_color);
	painter.drawRoundedRect(area, 18, 18);
	painter.setBrush(Qt::NoBrush);
	Layout(&painter);
}

int StatsPanel::Layout(QPainter *painter) const
{
	const int width = panel_width - 2 * margin;
	int y = 14;
	if(!data.bitrate.isEmpty())
	{
		if(painter)
		{
			const QFont big = Sized(26, QFont::DemiBold);
			painter->setFont(big);
			painter->setPen(accent_color);
			painter->drawText(QRect(margin, y, width, 32), Qt::AlignLeft | Qt::AlignVCenter, data.bitrate);
			const int after = QFontMetrics(big).horizontalAdvance(data.bitrate) + 6;
			painter->setFont(Sized(14));
			painter->setPen(dim_color);
			painter->drawText(QRect(margin + after, y + 5, width - after, 24), Qt::AlignLeft | Qt::AlignVCenter,
				QCoreApplication::translate("StatsPanel", "Mbps"));
		}
		y += 36;
	}
	const auto list = [&](const QVariantList &rows) {
		for(const QVariant &entry : rows)
		{
			const QVariantMap row = entry.toMap();
			const QString value = row["value"].toString();
			const QFont name_font = Sized(13);
			const QFont value_font = Sized(13, QFont::DemiBold);
			const int taken = std::min(QFontMetrics(value_font).horizontalAdvance(value), width - 60);
			// An explanation goes below its name, whole
			const bool below = QFontMetrics(value_font).horizontalAdvance(value) > width * 2 / 3;
			const int below_height = below ? QFontMetrics(value_font).boundingRect(QRect(0, 0, width, 1000), Qt::TextWordWrap, value).height() + 4 : 0;
			if(painter)
			{
				const QRect line(margin, y, width, row_height);
				painter->setFont(name_font);
				painter->setPen(dim_color);
				painter->drawText(line, Qt::AlignLeft | Qt::AlignVCenter,
					painter->fontMetrics().elidedText(row["name"].toString(), Qt::ElideRight, below ? width : width - taken - 8));
				painter->setFont(value_font);
				painter->setPen(row["warn"].toBool() ? warn_color : text_color);
				if(below)
					painter->drawText(QRect(margin, y + row_height, width, below_height), Qt::TextWordWrap, value);
				else
					painter->drawText(line, Qt::AlignRight | Qt::AlignVCenter, painter->fontMetrics().elidedText(value, Qt::ElideRight, taken + 2));
			}
			y += row_height + below_height;
		}
	};
	const auto rule = [&] {
		if(painter)
		{
			painter->setPen(edge_color);
			painter->drawLine(margin, y + gap / 2, margin + width, y + gap / 2);
		}
		y += gap;
	};
	list(data.rows);
	if(!data.details.isEmpty())
	{
		rule();
		list(data.details);
	}
	if(!data.graphs.isEmpty())
	{
		rule();
		const int graph_width = (width - gap) / 2;
		for(int i = 0; i < data.graphs.size(); i++)
		{
			const QVariantMap graph = data.graphs[i].toMap();
			const QRect cell(margin + (i % 2) * (graph_width + gap), y + (i / 2) * (graph_height + 6), graph_width, graph_height);
			if(!painter)
				continue;
			painter->setFont(Sized(11));
			painter->setPen(dim_color);
			painter->drawText(cell.adjusted(0, 0, 0, 16 - graph_height), Qt::AlignLeft | Qt::AlignVCenter, graph["name"].toString());
			painter->setPen(text_color);
			painter->drawText(cell.adjusted(0, 0, 0, 16 - graph_height), Qt::AlignRight | Qt::AlignVCenter, graph["value"].toString());
			const QRectF plot = QRectF(cell).adjusted(0, 18, 0, -2);
			painter->setPen(edge_color);
			painter->drawLine(plot.bottomLeft(), plot.bottomRight());
			const QVariantList points = graph["points"].toList();
			const double top = std::max(graph["top"].toDouble(), 0.001);
			QPainterPath path;
			for(int p = 0; p < points.size(); p++)
			{
				const QPointF at(plot.left() + plot.width() * p / std::max<qsizetype>(1, points.size() - 1),
					plot.bottom() - plot.height() * std::clamp(points[p].toDouble() / top, 0.0, 1.0));
				p ? path.lineTo(at) : path.moveTo(at);
			}
			painter->setPen(QPen(accent_color, 1.5));
			painter->drawPath(path);
		}
		y += static_cast<int>((data.graphs.size() + 1) / 2) * (graph_height + 6);
	}
	if(!data.note.isEmpty())
	{
		rule();
		const QFont font = Sized(12);
		const QRect needed = QFontMetrics(font).boundingRect(QRect(0, 0, width, 1000), Qt::TextWordWrap, data.note);
		if(painter)
		{
			painter->setFont(font);
			painter->setPen(warn_color);
			painter->drawText(QRect(margin, y, width, needed.height() + 4), Qt::TextWordWrap, data.note);
		}
		y += needed.height() + 4;
	}
	return y + 12;
}
