// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_SESSIONLOG_H
#define CHIAKI_SESSIONLOG_H

#include <chiaki/log.h>

#include <QString>
#include <QDir>
#include <QMutex>
#include <QWaitCondition>
#include <QAtomicInteger>
#include <QDateTime>

#include <deque>
#include <string>

class QFile;
class QThread;
class StreamSession;

class SessionLog
{
	friend class SessionLogPrivate;

	private:
		struct LogEntry
		{
			ChiakiLogLevel level;
			QDateTime timestamp;
			std::string msg;
		};

		StreamSession *session;
		ChiakiLog log;
		QFile *file;
		QThread *worker_thread;
		QMutex queue_mutex;
		QWaitCondition queue_cond;
		QMutex console_mutex;
		std::deque<LogEntry> queue;
		size_t dropped_count;
		bool worker_stop;
		QAtomicInteger<bool> shutdown;
		bool sanitize;

		void Log(ChiakiLogLevel level, const char *msg);
		void WorkerMain();
		void PrintConsole(ChiakiLogLevel level, const char *sanitized_utf8);

	public:
		SessionLog(StreamSession *session, uint32_t level_mask, const QString &filename, bool sanitize);
		~SessionLog();

		ChiakiLog *GetChiakiLog()	{ return &log; }
		void PrepareShutdown();
};

QString GetLogBaseDir();
QString CreateLogFilename();

#endif //CHIAKI_SESSIONLOG_H
