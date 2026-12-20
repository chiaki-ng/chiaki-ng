// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "loghistory.h"
#include "qmllogs.h"
#include "settings.h"

#include <QLoggingCategory>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

Q_LOGGING_CATEGORY(chiakiGui, "chiaki.gui", QtInfoMsg)

class QmlLogsTest : public QObject
{
	Q_OBJECT

	private:
		QTemporaryDir directory;

		static void Fill(Settings &settings, const QString &console, const QString &online_id, char number)
		{
			const uint8_t bytes[6] = {static_cast<uint8_t>(number), 1, 2, 3, 4, 5};
			settings.AddRegisteredHost(RegisteredHost(CHIAKI_TARGET_PS5_1, HostMAC(bytes), console, QByteArray(16, 'a' + number), QByteArray(16, 'k' + number),
				2, 0, QString(), QString()));
			settings.SignedIn({.id = 9, .name = online_id, .refresh_token = "refresh"});
			settings.SetControllerPreference("0x054c:0x0ce6", "nickname", "Grandma");
		}

		static QString Shown(const QmlLogs &logs)
		{
			QStringList lines;
			for(int i = 0; i < logs.count(); i++)
				lines.append(logs.data(logs.index(i), Qt::DisplayRole).toString());
			return lines.join('\n');
		}

	private slots:
		void initTestCase()
		{
			QSettings::setDefaultFormat(QSettings::IniFormat);
			QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
			QStandardPaths::setTestModeEnabled(true);
		}

		void knowsWhatIsInTheSettings()
		{
			Settings settings{QString()};
			Fill(settings, "Living Room", "player_one", 1);
			QmlLogs logs(&settings);
			const QString redacted = logs.Redactor().Redact("player_one wakes living room for grandma with " + QString(16, 'b'));
			for(const char *secret : {"player_one", "living", "grandma", "bbbb"})
				QVERIFY2(!redacted.contains(secret), qPrintable(redacted));
			QVERIFY(redacted.startsWith("[online-id#") && redacted.contains("] wakes [console#"));
		}

		void followsASwitchWhileItIsShown()
		{
			auto first = std::make_unique<Settings>(QString());
			Fill(*first, "Living Room", "player_one", 1);
			Settings second{QString("Auntie")};
			Fill(second, "Bedroom", "player_two", 2);
			second.SetHardwareDecoder("vaapi");
			LogHistory::Shared().Add("player_one on Living Room, player_two on Bedroom");
			QmlLogs logs(first.get());
			QTemporaryDir reports;
			logs.SetReportFolder(reports.path());
			logs.setLive(true);
			QVERIFY(!Shown(logs).contains("Living Room") && Shown(logs).contains("Bedroom"));
			logs.setSettings(&second);
			first.reset();
			QVERIFY2(!Shown(logs).contains("Bedroom") && !Shown(logs).contains("player_"), qPrintable(Shown(logs)));
			QVERIFY(!Shown(logs).contains("Living Room"));

			QFile report(logs.saveReport());
			QVERIFY(report.open(QIODevice::ReadOnly));
			const QString text = QString::fromUtf8(report.readAll());
			QVERIFY(text.contains("Hardware decoder: vaapi"));
			QVERIFY(!text.contains("Bedroom") && !text.contains("Living Room") && !text.contains("player_"));
		}

		void followsASwitchWhileItIsClosed()
		{
			Settings first{QString()}, second{QString("Auntie")};
			Fill(first, "Living Room", "player_one", 1);
			Fill(second, "Bedroom", "player_two", 2);
			QmlLogs logs(&first);
			logs.setSettings(&second);
			const QString redacted = logs.Redactor().Redact("Living Room and Bedroom");
			QVERIFY2(!redacted.contains("Room") && !redacted.contains("Bedroom"), qPrintable(redacted));
		}
};

QTEST_MAIN(QmlLogsTest)

#include "qmllogs_test.moc"
