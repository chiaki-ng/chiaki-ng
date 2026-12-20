// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_QMLLOGS_H
#define CHIAKI_QMLLOGS_H

#include "logredactor.h"

#include <QAbstractListModel>
#include <QStringList>
#include <QTimer>

class Settings;

// The log as a list for the viewer, and the error report. Both without private details.
class QmlLogs : public QAbstractListModel
{
	Q_OBJECT
	Q_PROPERTY(bool live READ live WRITE setLive NOTIFY liveChanged)
	Q_PROPERTY(int count READ count NOTIFY countChanged)

	public:
		explicit QmlLogs(Settings *settings, QObject *parent = nullptr);

		int rowCount(const QModelIndex &parent = {}) const override;
		QVariant data(const QModelIndex &index, int role) const override;
		QHash<int, QByteArray> roleNames() const override { return {{Qt::DisplayRole, "line"}}; }

		bool live() const { return timer.isActive(); }
		void setLive(bool live);
		int count() const { return static_cast<int>(lines.size()); }
		// After a switch to another profile; the one before has to be there still
		void setSettings(Settings *new_settings);
		// Knows this profile's private details, and those of the profiles before it
		LogRedactor Redactor() const;
		// Where reports go instead of the downloads, for tests
		void SetReportFolder(const QString &folder) { report_folder = folder; }

		Q_INVOKABLE void copy() const;
		// Saves a report and returns the file, or nothing
		Q_INVOKABLE QString saveReport();

	signals:
		void liveChanged();
		void countChanged();

	private:
		void Update();

		Settings *settings;
		QString report_folder;
		QStringList lines;
		quint64 seen = 0;
		LogRedactor redactor, earlier;
		QTimer timer;
};

#endif // CHIAKI_QMLLOGS_H
