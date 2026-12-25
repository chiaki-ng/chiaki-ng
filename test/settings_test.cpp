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

		void aMouseButtonPressesTheButtonChosenForIt()
		{
			{
				Settings settings{QString()};
				QVERIFY(settings.GetMouseMappingForDecoding().isEmpty());
				settings.SetMouseButtonMapping(Settings::MouseButtonIndex(Qt::RightButton), CHIAKI_CONTROLLER_BUTTON_MOON);
				settings.SetMouseButtonMapping(Settings::MouseButtonIndex(Qt::BackButton), CHIAKI_CONTROLLER_ANALOG_BUTTON_L2);
				// Out of range, which is left alone
				settings.SetMouseButtonMapping(9, CHIAKI_CONTROLLER_BUTTON_CROSS);
			}
			// Kept, and read back by the buttons' names
			Settings settings{QString()};
			const QMap<int, int> mapping = settings.GetMouseMappingForDecoding();
			QCOMPARE(mapping.size(), 2);
			QCOMPARE(mapping.value(Settings::MouseButtonIndex(Qt::RightButton)), int(CHIAKI_CONTROLLER_BUTTON_MOON));
			QCOMPARE(mapping.value(Settings::MouseButtonIndex(Qt::BackButton)), int(CHIAKI_CONTROLLER_ANALOG_BUTTON_L2));
			QCOMPARE(Settings::MouseButtonIndex(Qt::ExtraButton5), -1);
			// Back to the touchpad
			settings.SetMouseButtonMapping(Settings::MouseButtonIndex(Qt::RightButton), 0);
			QCOMPARE(settings.GetMouseButtonMapping(Settings::MouseButtonIndex(Qt::RightButton)), 0);
			QCOMPARE(settings.GetMouseMappingForDecoding().size(), 1);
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
			settings.SignedIn({.id = 9, .refresh_token = "refresh", .device_id = "device", .app_token = "token", .app_token_expiry = 1, .app_refresh_token = "refresh"});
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

		// The profile stays open for a moment while a voice chat leaves, and saves what it holds
		void importingAnotherProfileLeavesNothingOfItInThisOne()
		{
			const QString file = folder->filePath("export.ini");
			{
				Settings tv("TV");
				tv.AddRegisteredHost(Console(9, "Theirs"));
				tv.SetManualHost(ManualHost(-1, "10.0.0.9", false, HostMAC()));
				tv.SetControllerMapping("theirs", "mapping");
				tv.SetCurrentProfile("TV");
				QVERIFY(tv.ExportSettings(file));
				tv.SetCurrentProfile(QString());
			}
			{
				Settings settings{QString()};
				settings.AddRegisteredHost(Console(1, "Ours"));
				settings.SetManualHost(ManualHost(-1, "10.0.0.1", false, HostMAC()));
				settings.SetControllerMapping("ours", "mapping");
				QVERIFY(settings.ImportSettings(file));
				QCOMPARE(settings.GetCurrentProfile(), "TV");
				QVERIFY(settings.IsConsoleKnown(Mac(1)) && !settings.IsConsoleKnown(Mac(9)));
				settings.SetManualHost(ManualHost(-1, "10.0.0.2", false, HostMAC()));
				settings.SetControllerMapping("new", "mapping");
				settings.AddRegisteredHost(Console(2, "Second"));
			}
			const auto addresses = [](const Settings &settings) {
				QStringList out;
				for(const ManualHost &host : settings.GetManualHosts())
					out.append(host.GetHost());
				out.sort();
				return out;
			};
			Settings settings{QString()};
			QCOMPARE(settings.GetRegisteredHosts().size(), 2);
			QCOMPARE(addresses(settings), (QStringList{"10.0.0.1", "10.0.0.2"}));
			QCOMPARE(settings.GetControllerMappings().keys(), (QStringList{"new", "ours"}));
			Settings tv("TV");
			QCOMPARE(tv.GetRegisteredHosts().size(), 1);
			QCOMPARE(addresses(tv), QStringList{"10.0.0.9"});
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
			settings.SignedIn({.id = 9, .refresh_token = "refresh"});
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
			{
				QSettings file(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), "Test");
				file.setValue("settings/psn_refresh_token", "old");
				file.setValue("settings/psn_account_id", "id");
			}
			Settings settings{QString()};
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
			int sent = 0;
			Settings settings{QString()};
			// Answers a renewal that was asked for with "old", without asking PlayStation
			const auto renew = [&](const QString &now, const QJsonDocument &with) {
				settings.RemoveAccount(9);
				if(!now.isEmpty())
					settings.SignedIn({.id = 9, .token = "current", .refresh_token = now});
				PSNToken token(&settings);
				token.send = [&](const QString &) { sent++; };
				token.account = 9;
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
			int sent = 0;
			const auto expired = [&](const QString &now) {
				settings.RemoveAccount(9);
				if(!now.isEmpty())
					settings.SignedIn({.id = 9, .refresh_token = now});
				PSNToken token(&settings);
				token.send = [&](const QString &) { sent++; };
				token.account = 9;
				token.asked_with = "old";
				QSignalSpy unauthorized(&token, &PSNToken::UnauthorizedError);
				token.handleErrorResponse(QString(), QString(), QNetworkReply::ProtocolInvalidOperationError);
				return unauthorized.size() == 1;
			};
			QVERIFY(expired("old"));
			QVERIFY(!expired(QString()));
			QCOMPARE(sent, 0);
			// Another copy of the app renewed it, so the new one is tried
			QVERIFY(!expired("another"));
			QCOMPARE(sent, 1);
			QCOMPARE(settings.GetPsnRefreshToken(), QString("another"));
		}

		static SavedAccount Account(quint64 id, const QString &name)
		{
			return {.id = id, .name = name, .token = name + "-token", .token_expiry = "2031-05-06 07:08:09 UTC", .refresh_token = name + "-refresh"};
		}

		void aRenewalIsSavedForTheAccountItWasAskedFor()
		{
			const auto answer = [](const QString &name) {
				return QJsonDocument(QJsonObject{{"access_token", name + " new"}, {"refresh_token", name + " new refresh"}, {"expires_in", 60}});
			};
			Settings settings{QString()};
			int sent = 0;
			settings.SignedIn(Account(8, "eight"));
			settings.SignedIn(Account(9, "nine"));
			QObject parent;
			const auto ask = [&](quint64 account) {
				auto *token = new PSNToken(&settings, &parent);
				token->send = [&](const QString &) { sent++; };
				token->account = account;
				token->asked_with = settings.Accounts().Find(account)->refresh_token;
				return token;
			};
			auto *nine = ask(9);
			QCOMPARE(PSNToken::Running(&settings, 9, &parent), nine);
			QCOMPARE(PSNToken::Running(&settings, 8, &parent), nullptr);
			settings.UseAccount(8);
			auto *eight = ask(8);
			QCOMPARE(PSNToken::Running(&settings, 9, &parent), nine);

			// Both answers come late, and in the other order
			eight->handleAccessTokenResponse(QString(), answer("eight"));
			nine->handleAccessTokenResponse(QString(), answer("nine"));
			QCOMPARE(PSNToken::Running(&settings, 9, &parent), nullptr);
			QCOMPARE(settings.Accounts().InUse(), 8u);
			QCOMPARE(settings.GetPsnAuthToken(), QString("eight new"));
			QCOMPARE(settings.Accounts().Find(9)->token, QString("nine new"));
			QCOMPARE(settings.Accounts().Find(9)->name, QString("nine"));

			// Signed out and refused: neither comes back, and the other isn't touched
			auto *gone = ask(9);
			settings.RemoveAccount(9);
			QSignalSpy unauthorized(gone, &PSNToken::UnauthorizedError);
			gone->handleErrorResponse(QString(), QString(), QNetworkReply::ProtocolInvalidOperationError);
			gone->handleAccessTokenResponse(QString(), answer("nine"));
			QVERIFY(unauthorized.isEmpty());
			QVERIFY(!settings.Accounts().Holds(9));
			QCOMPARE(settings.GetPsnAuthToken(), QString("eight new"));

			// Signed in again meanwhile, so the answer to the old sign-in is too late
			settings.SignedIn(Account(9, "nine"));
			auto *old = ask(9);
			SavedAccount again = Account(9, "nine");
			again.refresh_token = "newest";
			settings.SignedIn(again);
			QCOMPARE(PSNToken::Running(&settings, 9, &parent), nullptr);
			old->handleAccessTokenResponse(QString(), answer("nine"));
			QCOMPARE(settings.Accounts().Find(9)->refresh_token, QString("newest"));
		}

		void aBrowserSignInComesBesideTheAccountInUse()
		{
			Settings settings{QString()};
			settings.SignedIn(Account(8, "eight"));
			SavedAccount known = Account(9, "nine");
			known.app_refresh_token = "app";
			settings.AddAccount(known);
			PSNAccountID request(&settings);
			request.access_token = "new token";
			request.refresh_token = "new";
			request.handUserIDResponse(QString(), QJsonDocument(QJsonObject{{"user_id", "9"}}));
			QCOMPARE(settings.GetPsnRefreshToken(), QString("eight-refresh"));
			QCOMPARE(settings.Accounts().Find(9)->refresh_token, QString("new"));
			QCOMPARE(settings.Accounts().Find(9)->name, QString("nine"));
			QCOMPARE(settings.Accounts().Find(9)->app_refresh_token, QString("app"));
			QCOMPARE(settings.Accounts().All().size(), 2);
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
