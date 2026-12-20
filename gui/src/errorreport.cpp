// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "errorreport.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStringDecoder>

// A verbose log can grow without end, and its end is what matters
static constexpr qint64 most_bytes = 2 * 1024 * 1024;

QString ErrorReport::FileName(const QDateTime &now)
{
	return QStringLiteral("chiaki-ng-error-report-%1.txt").arg(now.toString("yyyy-MM-dd_HH-mm-ss"));
}

QStringList ErrorReport::LogFiles(const QString &folder)
{
	QStringList files;
	// Their names hold the time they were started
	for(const QString &name : QDir(folder).entryList({"chiaki_session_*.log"}, QDir::Files, QDir::Name))
		files.append(QDir(folder).filePath(name));
	return files;
}

QString ErrorReport::Render(const Facts &facts, const QStringList &recent, const QStringList &files, const QDateTime &now, const LogRedactor &redactor)
{
	QStringList lines = {"chiaki-ng error report", "Generated: " + now.toUTC().toString(Qt::ISODate)};
	for(const auto &[name, value] : facts)
		lines.append(name + ": " + redactor.Redact(value));
	lines.append({"Identifiers redacted: yes", "", "===== recent messages ====="});
	if(recent.isEmpty())
		lines.append("(none)");
	for(const QString &line : recent)
		lines.append(redactor.Redact(line));
	for(const QString &path : files)
	{
		lines.append({"", "===== " + QFileInfo(path).fileName() + " ====="});
		QFile file(path);
		if(!file.open(QIODevice::ReadOnly))
		{
			lines.append("(no file)");
			continue;
		}
		if(file.size() > most_bytes)
		{
			file.seek(file.size() - most_bytes);
			// What is left of the line it landed in could hide a secret's beginning
			file.readLine();
			lines.append("(only the end)");
		}
		const QByteArray bytes = file.readAll();
		QStringDecoder utf8(QStringDecoder::Utf8);
		QString text = utf8(bytes);
		// Older versions wrote logs in the system's own encoding
		if(utf8.hasError())
			text = QString::fromLocal8Bit(bytes);
		if(text.endsWith('\n'))
			text.chop(1);
		for(const QString &line : text.split('\n'))
			lines.append(redactor.Redact(line));
	}
	return lines.join('\n') + '\n';
}

QString ErrorReport::Save(const QString &text, const QString &folder, const QDateTime &now)
{
	if(folder.isEmpty() || !QDir().mkpath(folder))
		return {};
	const QString path = QDir(folder).filePath(FileName(now));
	QSaveFile file(path);
	if(!file.open(QIODevice::WriteOnly) || file.write(text.toUtf8()) < 0 || !file.commit())
		return {};
	return path;
}
