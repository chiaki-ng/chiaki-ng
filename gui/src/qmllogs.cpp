// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "qmllogs.h"
#include "appversion.h"
#include "errorreport.h"
#include "loghistory.h"
#include "privatedetails.h"
#include "sessionlog.h"
#include "settings.h"

#include <QClipboard>
#include <QFileInfo>
#include <QGuiApplication>
#include <QStandardPaths>
#include <QSysInfo>

QmlLogs::QmlLogs(Settings *settings, QObject *parent)
	: QAbstractListModel(parent), settings(settings), redactor(LogRedactor::Shared()), earlier(redactor)
{
	timer.setInterval(250);
	connect(&timer, &QTimer::timeout, this, &QmlLogs::Update);
}

void QmlLogs::setSettings(Settings *new_settings)
{
	// What was logged before can still name what is in the other profile
	earlier = Redactor();
	settings = new_settings;
	if(!live())
		return;
	redactor = Redactor();
	// The lines that are shown don't know the new profile's names yet
	beginResetModel();
	lines.clear();
	seen = 0;
	endResetModel();
	emit countChanged();
	Update();
}

LogRedactor QmlLogs::Redactor() const
{
	LogRedactor result = RedactorFor(*settings);
	result.AddKnownFrom(earlier);
	return result;
}

int QmlLogs::rowCount(const QModelIndex &parent) const
{
	return parent.isValid() ? 0 : count();
}

QVariant QmlLogs::data(const QModelIndex &index, int role) const
{
	return role == Qt::DisplayRole && index.isValid() && index.row() < count() ? lines.at(index.row()) : QVariant();
}

void QmlLogs::setLive(bool live)
{
	if(live == timer.isActive())
		return;
	if(live)
	{
		redactor = Redactor();
		Update();
		timer.start();
	}
	else
		timer.stop();
	emit liveChanged();
}

void QmlLogs::Update()
{
	QStringList fresh = LogHistory::Shared().Since(seen, seen);
	if(fresh.isEmpty())
		return;
	for(QString &line : fresh)
		line = redactor.Redact(line).trimmed();
	beginInsertRows({}, count(), count() + static_cast<int>(fresh.size()) - 1);
	lines.append(fresh);
	endInsertRows();
	if(const int extra = count() - static_cast<int>(LogHistory::most_lines); extra > 0)
	{
		beginRemoveRows({}, 0, extra - 1);
		lines.remove(0, extra);
		endRemoveRows();
	}
	emit countChanged();
}

void QmlLogs::copy() const
{
	QGuiApplication::clipboard()->setText(lines.join('\n'));
}

QString QmlLogs::saveReport()
{
	const ErrorReport::Facts facts = {
		{"App", AppVersionLabel()},
		{"Qt", qVersion()},
		{"System", QSysInfo::prettyProductName() + ", kernel " + QSysInfo::kernelVersion()},
		{"Architecture", QSysInfo::currentCpuArchitecture()},
		{"Display platform", QGuiApplication::platformName()},
		{"Renderer", settings->GetRenderBackend() == RenderBackend::OpenGL ? "OpenGL" : "Vulkan"},
		{"Hardware decoder", settings->GetHardwareDecoder().isEmpty() ? "none" : settings->GetHardwareDecoder()},
		{"Verbose logging", settings->GetLogVerbose() ? "yes" : "no"},
		{"Registered consoles", QString::number(settings->GetRegisteredHosts().size())},
		{"Signed in to PSN", settings->GetPsnAuthToken().isEmpty() ? "no" : "yes"},
	};
	const QDateTime now = QDateTime::currentDateTime();
	const QString text = ErrorReport::Render(facts, LogHistory::Shared().Lines(), ErrorReport::LogFiles(GetLogBaseDir()), now, Redactor());
	if(!report_folder.isEmpty())
		return ErrorReport::Save(text, report_folder, now);
	const QString path = ErrorReport::Save(text, QStandardPaths::writableLocation(QStandardPaths::DownloadLocation), now);
	return path.isEmpty() ? ErrorReport::Save(text, GetLogBaseDir(), now) : path;
}
