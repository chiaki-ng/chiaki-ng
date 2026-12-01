// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <sessionlog.h>
#include <chiaki/log.h>

#include <QStandardPaths>
#include <QDir>
#include <QRegularExpression>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QPair>
#include <QVector>
#include <QThread>

#include <utility>

static const size_t SESSION_LOG_MAX_QUEUE_SIZE = 4096;
static const size_t SESSION_LOG_ERROR_QUEUE_RESERVE = 256;
static const qint64 SESSION_LOG_FLUSH_INTERVAL_MS = 250;
static const qint64 SESSION_LOG_FLUSH_BYTES_THRESHOLD = 64 * 1024;

static void LogCb(ChiakiLogLevel level, const char *msg, void *user);
static QString SanitizeLogMessage(const QString &msg);

SessionLog::SessionLog(StreamSession *session, uint32_t level_mask, const QString &filename, bool sanitize)
	: session(session), file(nullptr), worker_thread(nullptr), dropped_count(0), worker_stop(false), shutdown(false), sanitize(sanitize)
{
	chiaki_log_init(&log, level_mask, LogCb, this);

	bool file_open_failed = false;
	if(!filename.isEmpty())
	{
		file = new QFile(filename);
		if(!file->open(QIODevice::ReadWrite))
		{
			delete file;
			file = nullptr;
			file_open_failed = true;
		}
	}

	worker_thread = QThread::create([this]() { WorkerMain(); });
	if(worker_thread)
	{
		worker_thread->setObjectName(QStringLiteral("Chiaki SessionLog"));
		if(file)
			file->moveToThread(worker_thread);
		worker_thread->start();
	}

	if(filename.isEmpty())
		CHIAKI_LOGI(&log, "Logging to file disabled");
	else if(file_open_failed)
		CHIAKI_LOGI(&log, "Failed to open file %s for logging", filename.toLocal8Bit().constData());
	else
		CHIAKI_LOGI(&log, "Logging to file %s", filename.toLocal8Bit().constData());

	CHIAKI_LOGI(&log, "Chiaki Version " CHIAKI_VERSION);
}

SessionLog::~SessionLog()
{
	PrepareShutdown();
}

void SessionLog::PrepareShutdown()
{
	QThread *thread = nullptr;
	{
		QMutexLocker lock(&queue_mutex);
		shutdown.storeRelease(true);
		worker_stop = true;
		thread = worker_thread;
		worker_thread = nullptr;
	}
	queue_cond.wakeAll();

	if(thread && thread != QThread::currentThread())
	{
		thread->wait();
		delete thread;
	}

	QMutexLocker lock(&queue_mutex);
	if(file)
	{
		file->flush();
		file->close();
		delete file;
		file = nullptr;
	}
}

void SessionLog::PrintConsole(ChiakiLogLevel level, const char *sanitized_utf8)
{
	QMutexLocker lock(&console_mutex);
	chiaki_log_cb_print(level, sanitized_utf8, nullptr);
}

void SessionLog::Log(ChiakiLogLevel level, const char *msg)
{
	if(!msg)
		return;

	// Check if we're shutting down - if so, skip queue/file logging and fall back to console
	if(shutdown.loadAcquire())
	{
		QString sanitized_msg = sanitize ? SanitizeLogMessage(QString::fromUtf8(msg)) : QString::fromUtf8(msg);
		QByteArray sanitized_utf8 = sanitized_msg.toUtf8();
		PrintConsole(level, sanitized_utf8.constData());
		return;
	}

	LogEntry entry;
	entry.level = level;
	entry.timestamp = QDateTime::currentDateTime();
	entry.msg = msg;

	bool enqueued = false;
	bool should_wake = false;
	{
		QMutexLocker lock(&queue_mutex);
		if(!worker_stop && worker_thread)
		{
			size_t limit = (level == CHIAKI_LOG_ERROR)
				? (SESSION_LOG_MAX_QUEUE_SIZE + SESSION_LOG_ERROR_QUEUE_RESERVE)
				: SESSION_LOG_MAX_QUEUE_SIZE;
			if(queue.size() < limit)
			{
				should_wake = queue.empty() || level == CHIAKI_LOG_ERROR;
				queue.push_back(std::move(entry));
			}
			else
			{
				dropped_count++;
			}
			enqueued = true;
		}
	}

	if(enqueued)
	{
		if(should_wake)
			queue_cond.wakeOne();
		return;
	}

	QString sanitized_msg = sanitize
		? SanitizeLogMessage(QString::fromUtf8(entry.msg.data(), static_cast<qsizetype>(entry.msg.size())))
		: QString::fromUtf8(entry.msg.data(), static_cast<qsizetype>(entry.msg.size()));
	QByteArray sanitized_utf8 = sanitized_msg.toUtf8();
	PrintConsole(level, sanitized_utf8.constData());
}

void SessionLog::WorkerMain()
{
	static const QString *date_format = new QString(QStringLiteral("yyyy-MM-dd HH:mm:ss:zzzzzz"));
	std::deque<LogEntry> batch;
	QByteArray file_batch;
	file_batch.reserve(8192);

	bool dirty = false;
	qint64 unflushed_bytes = 0;
	QElapsedTimer flush_timer;
	flush_timer.start();

	while(true)
	{
		size_t dropped = 0;
		bool stopping = false;
		{
			QMutexLocker lock(&queue_mutex);
			while(queue.empty() && dropped_count == 0 && !worker_stop)
			{
				if(dirty && file)
				{
					qint64 elapsed = flush_timer.elapsed();
					if(elapsed >= SESSION_LOG_FLUSH_INTERVAL_MS)
						break;
					queue_cond.wait(&queue_mutex, static_cast<unsigned long>(SESSION_LOG_FLUSH_INTERVAL_MS - elapsed));
				}
				else
				{
					queue_cond.wait(&queue_mutex);
				}
			}

			batch.swap(queue);
			dropped = dropped_count;
			dropped_count = 0;
			stopping = worker_stop;
		}

		file_batch.clear();
		bool need_immediate_flush = false;

		for(const LogEntry &entry : batch)
		{
			QString msg_str = QString::fromUtf8(entry.msg.data(), static_cast<qsizetype>(entry.msg.size()));
			QString sanitized_msg = sanitize ? SanitizeLogMessage(msg_str) : msg_str;
			QByteArray sanitized_utf8 = sanitized_msg.toUtf8();
			PrintConsole(entry.level, sanitized_utf8.constData());

			if(file)
			{
				QString line = QStringLiteral("[%1] [%2] %3\n").arg(
					entry.timestamp.toString(*date_format),
					QString(QChar::fromLatin1(chiaki_log_level_char(entry.level))),
					sanitized_msg);
				file_batch.append(line.toLocal8Bit());
			}

			if(entry.level == CHIAKI_LOG_ERROR)
				need_immediate_flush = true;
		}
		batch.clear();

		if(dropped > 0)
		{
			QString drop_msg = QStringLiteral("SessionLog dropped %1 log messages due to high log volume")
				.arg(static_cast<qulonglong>(dropped));
			QByteArray drop_utf8 = drop_msg.toUtf8();
			PrintConsole(CHIAKI_LOG_WARNING, drop_utf8.constData());
			if(file)
			{
				QString line = QStringLiteral("[%1] [W] %2\n").arg(
					QDateTime::currentDateTime().toString(*date_format),
					drop_msg);
				file_batch.append(line.toLocal8Bit());
			}
		}

		if(file && !file_batch.isEmpty())
		{
			qint64 written = file->write(file_batch);
			if(written > 0)
			{
				if(!dirty)
					flush_timer.restart();
				dirty = true;
				unflushed_bytes += written;
			}
		}

		if(file && dirty)
		{
			if(need_immediate_flush
				|| stopping
				|| unflushed_bytes >= SESSION_LOG_FLUSH_BYTES_THRESHOLD
				|| flush_timer.elapsed() >= SESSION_LOG_FLUSH_INTERVAL_MS)
			{
				file->flush();
				dirty = false;
				unflushed_bytes = 0;
				flush_timer.restart();
			}
		}

		if(stopping)
		{
			QMutexLocker lock(&queue_mutex);
			if(queue.empty() && dropped_count == 0)
				break;
		}
	}

	{
		QMutexLocker lock(&queue_mutex);
		if(file)
		{
			file->flush();
			file->close();
			delete file;
			file = nullptr;
		}
	}
}

class SessionLogPrivate
{
	public:
		static void Log(SessionLog *log, ChiakiLogLevel level, const char *msg) { log->Log(level, msg); }
};

static void LogCb(ChiakiLogLevel level, const char *msg, void *user)
{
	auto log = reinterpret_cast<SessionLog *>(user);
	SessionLogPrivate::Log(log, level, msg);
}

// Heap-allocated regexes that intentionally outlive static destruction,
// preventing use-after-free when background threads (e.g. takion) log
// while the process is shutting down.
static const QRegularExpression &sanitize_ipv4_re()
{
	static const auto *re = new QRegularExpression(
		R"(\b(?:(?:25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)\.){3}(?:25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)\b)");
	return *re;
}
static const QRegularExpression &sanitize_ipv6_re()
{
	static const auto *re = new QRegularExpression(
		R"((?<![0-9A-Za-z])\[?(?:(?:[0-9A-Fa-f]{1,4}:){3,7}[0-9A-Fa-f]{1,4}|(?:[0-9A-Fa-f]{0,4}:){0,7}::(?:[0-9A-Fa-f]{0,4}:){0,7}[0-9A-Fa-f]{0,4})\]?(?![0-9A-Za-z]))");
	return *re;
}
static const QRegularExpression &sanitize_labeled_secret_re()
{
	static const auto *re = new QRegularExpression(
		R"((((?:console|host|server|session|account|psn|public|remote)\s+(?:id|ip|address)|duid)\s*:\s*)([^\s,;]+))",
		QRegularExpression::CaseInsensitiveOption);
	return *re;
}
static const QRegularExpression &sanitize_session_id_token_re()
{
	static const auto *re = new QRegularExpression(
		R"((session\s+id\s+)([A-Za-z0-9+/=_-]{8,}))",
		QRegularExpression::CaseInsensitiveOption);
	return *re;
}
static const QRegularExpression &sanitize_uuid_re()
{
	static const auto *re = new QRegularExpression(
		R"(\b[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[1-5][0-9a-fA-F]{3}-[89abAB][0-9a-fA-F]{3}-[0-9a-fA-F]{12}\b)");
	return *re;
}
static const QRegularExpression &sanitize_long_hex_re()
{
	static const auto *re = new QRegularExpression(
		R"(\b[a-fA-F0-9]{16,}\b)");
	return *re;
}
static const QRegularExpression &sanitize_account_id_re()
{
	static const auto *re = new QRegularExpression(
		R"((account(?:_id)?\s*=\s*)([^\s,;]+))", QRegularExpression::CaseInsensitiveOption);
	return *re;
}
static const QRegularExpression &sanitize_duid_re()
{
	static const auto *re = new QRegularExpression(
		R"((duid\s*=\s*)([^\s,;]+))", QRegularExpression::CaseInsensitiveOption);
	return *re;
}
static const QRegularExpression &sanitize_session_id_eq_re()
{
	static const auto *re = new QRegularExpression(
		R"((session\s+id\s*=\s*)([^\s,;]+))", QRegularExpression::CaseInsensitiveOption);
	return *re;
}

static bool HasLongHexRun(const QString &str)
{
	int run = 0;
	for(QChar ch : str)
	{
		ushort u = ch.unicode();
		if((u >= '0' && u <= '9') || (u >= 'a' && u <= 'f') || (u >= 'A' && u <= 'F'))
		{
			if(++run >= 16)
				return true;
		}
		else
		{
			run = 0;
		}
	}
	return false;
}

static QString SanitizeLogMessage(const QString &msg)
{
	const bool has_dot = msg.contains(QLatin1Char('.'));
	const bool has_colon = msg.contains(QLatin1Char(':'));
	const bool has_eq = msg.contains(QLatin1Char('='));
	const bool has_dash = msg.contains(QLatin1Char('-'));
	const bool has_session = msg.contains(QLatin1String("session"), Qt::CaseInsensitive);

	QString sanitized = msg;

	if(has_dot)
		sanitized.replace(sanitize_ipv4_re(), QStringLiteral("<redacted-ipv4>"));
	if(has_colon)
	{
		sanitized.replace(sanitize_ipv6_re(), QStringLiteral("<redacted-ipv6>"));
		sanitized.replace(sanitize_labeled_secret_re(), QStringLiteral("\\1<redacted>"));
	}
	if(has_eq)
	{
		sanitized.replace(sanitize_account_id_re(), QStringLiteral("\\1<redacted>"));
		sanitized.replace(sanitize_duid_re(), QStringLiteral("\\1<redacted>"));
		sanitized.replace(sanitize_session_id_eq_re(), QStringLiteral("\\1<redacted>"));
	}
	if(has_session)
		sanitized.replace(sanitize_session_id_token_re(), QStringLiteral("\\1<redacted>"));
	if(has_dash)
		sanitized.replace(sanitize_uuid_re(), QStringLiteral("<redacted-uuid>"));

	// Catch unlabeled long hex identifiers, which commonly occur in console IDs and device UIDs.
	if(HasLongHexRun(sanitized))
		sanitized.replace(sanitize_long_hex_re(), QStringLiteral("<redacted-hex>"));

	return sanitized;
}

#define KEEP_LOG_FILES_COUNT 5

QString GetLogBaseDir()
{
	auto base_dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
	if(base_dir.isEmpty())
		return QString();

	QDir dir(base_dir);
	if(!dir.mkpath("log"))
		return QString();
	if(!dir.cd("log"))
		return QString();

	return dir.absolutePath();
}

QString CreateLogFilename()
{
	static const QString date_format = "yyyy-MM-dd_HH-mm-ss-zzzzzz";
	static const QString session_log_wildcard = "chiaki_session_*.log";
	static const QRegularExpression session_log_regex("chiaki_session_(.*).log");

	QString dir_str = GetLogBaseDir();
	if(dir_str.isEmpty())
		return QString();
	QDir dir = QDir(dir_str);

	dir.setNameFilters({ session_log_wildcard });
	auto existing_files = dir.entryList();
	QVector<QPair<QString, QDateTime>> existing_files_date;
	existing_files_date.resize(existing_files.count());
	std::transform(existing_files.begin(), existing_files.end(), existing_files_date.begin(), [](const QString &filename) {
		QDateTime date;
		auto match = session_log_regex.match(filename);
		if(match.hasMatch())
			date = QDateTime::fromString(match.captured(1), date_format);
		return QPair<QString, QDateTime>(filename, date);
	});
	std::sort(existing_files_date.begin(), existing_files_date.end(), [](const QPair<QString, QDateTime> &a, const QPair<QString, QDateTime> &b) {
		return a.second > b.second;
	});

	for(int i=KEEP_LOG_FILES_COUNT; i<existing_files_date.count(); i++)
	{
		const auto &pair = existing_files_date[i];
		if(!pair.second.isValid())
			break;
		dir.remove(pair.first);
	}

	QString filename = "chiaki_session_" + QDateTime::currentDateTime().toString(date_format) + ".log";
	return dir.absoluteFilePath(filename);
}
