// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "psnaccountid.h"
#include "psntoken.h"
#include "settings.h"

#include <QCoreApplication>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

Q_LOGGING_CATEGORY(chiakiGui, "chiaki.gui", QtInfoMsg)

// Real Settings in files of their own
class SettingsTest : public QObject
{
	Q_OBJECT

	private:
		std::optional<QTemporaryDir> folder;

		static HostMAC Mac(uint8_t last)
		{
			const uint8_t bytes[6] = {2, 2, 2, 2, 2, last};
			return HostMAC(bytes);
		}

		static RegisteredHost Console(uint8_t last, const QString &name)
		{
			return RegisteredHost(CHIAKI_TARGET_PS5_1, Mac(last), name, QByteArray(16, 'a'), QByteArray(16, static_cast<char>('a' + last)), 2, 0, QString(), QString());
		}

		QStringList KeysOf(const QString &name) const
		{
			return QSettings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), name).allKeys();
		}

	private slots:
		void initTestCase()
		{
			QSettings::setDefaultFormat(QSettings::IniFormat);
			QCoreApplication::setOrganizationName("ChiakiSettingsTest");
			QCoreApplication::setApplicationName("Test");
		}

		void init()
		{
			folder.emplace();
			QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder->path());
		}

		void aRemovedConsoleLeavesNothingBehind()
		{
			{
				Settings settings{QString()};
				settings.AddRegisteredHost(Console(1, "One"));
				settings.AddRegisteredHost(Console(2, "Two"));
				settings.RemoveRegisteredHost(Mac(1));
			}
			QCOMPARE(KeysOf("Test").filter(QRegularExpression("^registered_hosts/.*/rp_key$")).size(), 1);
			Settings again{QString()};
			QCOMPARE(again.GetRegisteredHosts().size(), 1);
			QCOMPARE(again.GetRegisteredHosts().first().GetServerNickname(), QString("Two"));
		}

		void anExportIsPrivateAndLeavesTheComputerOut()
		{
			const QString file = folder->filePath("export.ini");
			Settings settings{QString()};
			settings.AddRegisteredHost(Console(1, "One"));
			settings.SetPsnDeviceId("device");
			settings.SetPsnAppAccess(9, "token", 1, "refresh");
			settings.ExportSettings(file);
			QVERIFY(QFile::exists(file));
#ifndef Q_OS_WIN
			const auto others = QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ReadOther | QFileDevice::WriteOther;
			QVERIFY(!(QFile::permissions(file) & others));
#endif
			const QStringList keys = QSettings(file, QSettings::IniFormat).allKeys();
			QVERIFY(!keys.filter("rp_key").isEmpty());
			QVERIFY(keys.filter("psn_device_id").isEmpty() && keys.filter("psn_app").isEmpty());
		}

		void importingTheDefaultProfileLeavesTheCurrentOneAlone()
		{
			const QString file = folder->filePath("export.ini");
			{
				Settings settings{QString()};
				settings.AddRegisteredHost(Console(1, "Exported"));
				settings.ExportSettings(file);
				settings.RemoveRegisteredHost(Mac(1));
				settings.SetCurrentProfile("Other");
			}
			{
				Settings other("Other");
				other.AddRegisteredHost(Console(2, "Kept"));
				other.ImportSettings(file);
				QCOMPARE(other.GetCurrentProfile(), QString());
				QCOMPARE(other.GetProfiles(), QStringList{"Other"});
			}
			Settings other("Other");
			QCOMPARE(other.GetRegisteredHosts().size(), 1);
			QCOMPARE(other.GetRegisteredHosts().first().GetServerNickname(), QString("Kept"));
			Settings settings{QString()};
			QCOMPARE(settings.GetRegisteredHosts().size(), 1);
			QCOMPARE(settings.GetRegisteredHosts().first().GetServerNickname(), QString("Exported"));
		}

		void aFileThatIsNoExportChangesNothing()
		{
			const QString other = folder->filePath("other.ini");
			{
				QSettings foreign(other, QSettings::IniFormat);
				foreign.setValue("window/width", 100);
			}
			Settings settings{QString()};
			settings.AddRegisteredHost(Console(1, "One"));
			settings.SetPsnRefreshToken("refresh");
			for(const QString &file : {other, folder->filePath("missing.ini"), folder->path()})
			{
				QVERIFY(!settings.ImportSettings(file));
				QCOMPARE(settings.GetRegisteredHosts().size(), 1);
				QCOMPARE(settings.GetPsnRefreshToken(), QString("refresh"));
			}
			QVERIFY(!KeysOf("Test").filter("rp_key").isEmpty());
			QVERIFY(!settings.ExportSettings(folder->filePath("no/such/folder/export.ini")));
		}

		void anOlderExportKeepsItsControllerMappings()
		{
			const QString file = folder->filePath("old.ini");
			{
				QSettings old(file, QSettings::IniFormat);
				old.setValue("version", 2);
				old.setValue("settings/this_profile", "");
				old.beginWriteArray("controller_mappings");
				const QList<std::pair<QString, QString>> saved = {{"guid", "first"}, {"guid", "second"}, {"vidpid", "1356:3302"}};
				for(int i = 0; i < saved.size(); i++)
				{
					old.setArrayIndex(i);
					old.setValue(saved[i].first, saved[i].second);
					old.setValue("controller_mapping", "mapping " + saved[i].second);
				}
				old.endArray();
			}
			QFile before(file);
			QVERIFY(before.open(QIODevice::ReadOnly));
			const QByteArray bytes = before.readAll();
			{
				Settings settings{QString()};
				QVERIFY(settings.ImportSettings(file));
			}
			Settings settings{QString()};
			const QMap<QString, QString> expected = {{"first", "mapping first"}, {"second", "mapping second"}, {"0x054c:0x0ce6", "mapping 1356:3302"}};
			QCOMPARE(settings.GetControllerMappings(), expected);
			QVERIFY(before.seek(0));
			QCOMPARE(before.readAll(), bytes);
		}

		void aBrowserSignInIsSavedWholeOrNotAtAll()
		{
			Settings settings{QString()};
			settings.SetPsnRefreshToken("old");
			settings.SetPsnAccountId("id");
			PSNAccountID request(&settings);
			QSignalSpy failed(&request, &PSNAccountID::AccountIDError);
			// Without tokens it asks for nothing more
			request.handleAccessTokenResponse(QString(), QJsonDocument(QJsonObject()));
			QCOMPARE(failed.size(), 1);
			request.access_token = "new token";
			request.refresh_token = "new";
			request.handUserIDResponse(QString(), QJsonDocument(QJsonObject()));
			QCOMPARE(failed.size(), 2);
			QCOMPARE(settings.GetPsnRefreshToken(), QString("old"));
			QCOMPARE(settings.GetPsnAccountId(), QString("id"));
			request.handUserIDResponse(QString(), QJsonDocument(QJsonObject{{"user_id", "9"}}));
			QCOMPARE(settings.GetPsnRefreshToken(), QString("new"));
			QCOMPARE(settings.GetPsnAuthToken(), QString("new token"));
			QCOMPARE(settings.GetPsnAccountId(), QString(QByteArray::fromHex("0900000000000000").toBase64()));
		}

		void aLateRenewalDoesNotBringASignInBack()
		{
			const QJsonDocument answer(QJsonObject{{"access_token", "new"}, {"refresh_token", "new refresh"}, {"expires_in", 60}});
			Settings settings{QString()};
			// Answers a renewal that was asked for with "old", without asking PlayStation
			const auto renew = [&](const QString &now, const QJsonDocument &with) {
				settings.SetPsnRefreshToken(now);
				settings.SetPsnAuthToken(now.isEmpty() ? QString() : QString("current"));
				PSNToken token(&settings);
				token.asked_with = "old";
				QSignalSpy renewed(&token, &PSNToken::PSNTokenSuccess);
				QSignalSpy finished(&token, &PSNToken::Finished);
				token.handleAccessTokenResponse(QString(), with);
				return finished.size() == 1 && renewed.size() == 1;
			};
			QVERIFY(renew("old", answer));
			QCOMPARE(settings.GetPsnRefreshToken(), QString("new refresh"));
			QCOMPARE(settings.GetPsnAuthToken(), QString("new"));

			QVERIFY(!renew(QString(), answer));
			QVERIFY(settings.GetPsnRefreshToken().isEmpty() && settings.GetPsnAuthToken().isEmpty());

			QVERIFY(renew("another", answer));
			QCOMPARE(settings.GetPsnRefreshToken(), QString("another"));
			QCOMPARE(settings.GetPsnAuthToken(), QString("current"));

			QVERIFY(!renew("old", QJsonDocument(QJsonObject())));
			QCOMPARE(settings.GetPsnRefreshToken(), QString("old"));
			QCOMPARE(settings.GetPsnAuthToken(), QString("current"));
		}

		void aRefusedRenewalOnlyCountsForTheSignInInUse()
		{
			Settings settings{QString()};
			const auto expired = [&](const QString &now) {
				settings.SetPsnRefreshToken(now);
				PSNToken token(&settings);
				token.asked_with = "old";
				QSignalSpy unauthorized(&token, &PSNToken::UnauthorizedError);
				token.handleErrorResponse(QString(), QString(), QNetworkReply::ProtocolInvalidOperationError);
				return unauthorized.size() == 1;
			};
			QVERIFY(expired("old"));
			QVERIFY(!expired(QString()));
			QVERIFY(!expired("another"));
		}

		void aDeletedProfileIsEmpty()
		{
			Settings settings{QString()};
			settings.SetCurrentProfile("Other");
			{
				Settings other("Other");
				other.AddRegisteredHost(Console(1, "One"));
				other.SetConsoleRenamed(Mac(1), true);
			}
			settings.AddHiddenHost(HiddenHost(Mac(3), "Hidden here"));
			settings.DeleteProfile("Other");
			QCOMPARE(KeysOf("Test-Other"), QStringList());
			QVERIFY(settings.GetProfiles().isEmpty());
			QCOMPARE(settings.GetHiddenHosts().size(), 1);
		}
};

QTEST_GUILESS_MAIN(SettingsTest)

#include "settings_test.moc"
