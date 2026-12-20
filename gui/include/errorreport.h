// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_ERRORREPORT_H
#define CHIAKI_ERRORREPORT_H

#include "logredactor.h"

#include <QDateTime>
#include <QPair>
#include <QStringList>

// A text file for a bug report: what the app runs on, the settings that matter and the logs, all redacted
namespace ErrorReport
{
	using Facts = QList<QPair<QString, QString>>;

	QString FileName(const QDateTime &now);
	// The logs that are kept, oldest first
	QStringList LogFiles(const QString &folder);
	QString Render(const Facts &facts, const QStringList &recent, const QStringList &files, const QDateTime &now, const LogRedactor &redactor);
	// Where it was saved, or nothing when it couldn't be
	QString Save(const QString &text, const QString &folder, const QDateTime &now);
}

#endif // CHIAKI_ERRORREPORT_H
