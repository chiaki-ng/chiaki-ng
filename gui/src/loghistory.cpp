// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "loghistory.h"

#include <QDateTime>

#include <algorithm>

LogHistory &LogHistory::Shared()
{
	// Never destroyed: threads can still log while the process ends
	static auto *shared = new LogHistory;
	return *shared;
}

static QtMessageHandler previous_handler = nullptr;

static void Capture(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
	static constexpr char levels[] = {'D', 'W', 'E', 'E', 'I'}; // In the order of QtMsgType
	LogHistory::Shared().Add(QStringLiteral("[%1] [%2] %3").arg(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz"),
		QString(QLatin1Char(levels[type])), message));
	if(previous_handler)
		previous_handler(type, context, message);
}

void LogHistory::CaptureMessages()
{
	if(!previous_handler)
		previous_handler = qInstallMessageHandler(Capture);
}

void LogHistory::Add(const QString &line)
{
	QMutexLocker lock(&mutex);
	// Dropped in larger pieces, since each time moves all the others
	if(lines.size() >= most_lines + 200)
		lines.remove(0, lines.size() - most_lines + 1);
	lines.append(line);
	added++;
}

QStringList LogHistory::Since(quint64 seen, quint64 &total) const
{
	QMutexLocker lock(&mutex);
	total = added;
	const quint64 fresh = std::min<quint64>(added - std::min(seen, added), static_cast<quint64>(lines.size()));
	return lines.last(static_cast<qsizetype>(fresh));
}

QStringList LogHistory::Lines() const
{
	quint64 total = 0;
	return Since(0, total);
}
