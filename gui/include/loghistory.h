// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_LOGHISTORY_H
#define CHIAKI_LOGHISTORY_H

#include <QMutex>
#include <QStringList>

// The last lines of the app's and the streams' logs, for the viewer and the error report
class LogHistory
{
	public:
		static constexpr qsizetype most_lines = 1000;

		static LogHistory &Shared();
		// Also keeps what Qt and the app itself write, and passes it on
		static void CaptureMessages();

		void Add(const QString &line);
		// The lines after the first `seen` ever added, and how many there have been
		QStringList Since(quint64 seen, quint64 &total) const;
		QStringList Lines() const;

	private:
		mutable QMutex mutex;
		QStringList lines;
		quint64 added = 0;
};

#endif // CHIAKI_LOGHISTORY_H
