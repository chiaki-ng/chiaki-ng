// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "savedaccounts.h"
#include "settings.h"
#include "settingswrite.h"

#include <QCoreApplication>
#include <QProcess>
#include <QScopeGuard>
#include <QLoggingCategory>
#include <QTemporaryDir>
#include <QtTest>

#include <iostream>
#include <random>
#include <string>

Q_LOGGING_CATEGORY(chiakiGui, "chiaki.gui", QtInfoMsg)

namespace
{
	constexpr quint64 anna = 1111111111111111111;
	constexpr quint64 ben = 2222222222222222222;
	constexpr quint64 cleo = 3333333333333333333;
	const QString expiry = "2031-05-06 07:08:09 UTC";

	// The released version, in its own words rather than through this version's code
	struct VersionBefore
	{
		QSettings settings;
		explicit VersionBefore(const QString &name = "Test") : settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), name) {}

		QString Value(const char *key) { return settings.value(QString("settings/") + key).toString(); }
		// It knows no name, no device and no access to PSN's pages, and leaves them as they are
		void SignIn(quint64 account, const QString &name)
		{
			settings.setValue("settings/psn_auth_token", name + "-token");
			settings.setValue("settings/psn_refresh_token", name + "-refresh");
			settings.setValue("settings/psn_auth_token_expiry", expiry);
			settings.setValue("settings/psn_account_id", SavedAccounts::Base64Of(account));
		}
		void SignOut()
		{
			for(const char *key : {"psn_refresh_token", "psn_auth_token", "psn_auth_token_expiry", "psn_account_id"})
				settings.setValue(QString("settings/") + key, QString());
		}
		QList<RegisteredHost> Consoles()
		{
			QList<RegisteredHost> hosts;
			const int count = settings.beginReadArray("registered_hosts");
			for(int i = 0; i < count; i++)
			{
				settings.setArrayIndex(i);
				hosts.append(RegisteredHost::LoadFromSettings(&settings));
			}
			settings.endArray();
			return hosts;
		}
		// Over the rows that are there, without the account and the address, which then stay at their place
		void SaveConsoles(const QList<RegisteredHost> &hosts)
		{
			settings.beginWriteArray("registered_hosts");
			for(int i = 0; i < hosts.size(); i++)
			{
				settings.setArrayIndex(i);
				settings.setValue("target", static_cast<int>(hosts[i].GetTarget()));
				settings.setValue("server_nickname", hosts[i].GetServerNickname());
				settings.setValue("server_mac", QByteArray(reinterpret_cast<const char *>(hosts[i].GetServerMAC().GetMAC()), 6));
				settings.setValue("rp_regist_key", hosts[i].GetRPRegistKey());
				settings.setValue("rp_key_type", hosts[i].GetRPKeyType());
				settings.setValue("rp_key", hosts[i].GetRPKey());
				settings.setValue("console_pin", hosts[i].GetConsolePin());
			}
			settings.endArray();
		}
		void DeleteProfile()
		{
			settings.beginWriteArray("registered_hosts");
			settings.endArray();
			settings.remove("settings");
		}
	};

	// What a profile with one account has
	void OneAccount(quint64 account, const QString &name)
	{
		VersionBefore file;
		file.settings.setValue("version", 2);
		file.SignIn(account, name);
		file.settings.setValue("settings/psn_online_id", name);
		file.settings.setValue("settings/psn_device_id", name + "-device");
		file.settings.setValue("settings/psn_app_account", account);
		file.settings.setValue("settings/psn_app_token", name + "-app");
		file.settings.setValue("settings/psn_app_token_expiry", qint64(1936000000123));
		file.settings.setValue("settings/psn_app_refresh_token", name + "-app-refresh");
	}

	SavedAccount Account(quint64 id, const QString &name)
	{
		return {id, name, name + "-token", expiry, name + "-refresh", name + "-device", name + "-app", 1936000000123, name + "-app-refresh"};
	}

	HostMAC Mac(uint8_t last)
	{
		const uint8_t bytes[6] = {2, 2, 2, 2, 2, last};
		return HostMAC(bytes);
	}

	RegisteredHost Console(uint8_t last, quint64 account, char key = 'k', const QString &name = QString())
	{
		return RegisteredHost(CHIAKI_TARGET_PS5_1, Mac(last), name.isEmpty() ? QString("PS5-%1").arg(last) : name, QByteArray("1a2b3c4d"),
			QByteArray(16, key), 2, account, QString(), "192.168.1.20");
	}

	char KeyOf(const RegisteredHost &host) { return host.GetRPKey().at(0); }

	QList<quint64> Ids(const Settings &settings)
	{
		QList<quint64> ids;
		for(const SavedAccount &account : settings.Accounts().All())
			ids.append(account.id);
		return ids;
	}

	QMap<QString, QVariant> Everything(QSettings &settings)
	{
		QMap<QString, QVariant> all;
		for(const QString &key : settings.allKeys())
			all.insert(key, settings.value(key));
		return all;
	}

	QMap<QString, QVariant> Everything()
	{
		VersionBefore file;
		return Everything(file.settings);
	}

	void Restore(const QMap<QString, QVariant> &all)
	{
		VersionBefore file;
		file.settings.clear();
		for(auto value = all.constBegin(); value != all.constEnd(); value++)
			file.settings.setValue(value.key(), value.value());
	}

	// Console, key and whose it is, of every pairing
	QString Pairings(const Settings &settings)
	{
		QStringList all;
		for(const RegisteredHost &host : settings.GetAllPairings())
			all.append(QString("%1%2:%3").arg(host.GetServerMAC().GetMAC()[5]).arg(QChar(KeyOf(host)))
				.arg(host.GetAccountId() == anna ? "anna" : host.GetAccountId() == ben ? "ben" : QString::number(host.GetAccountId())));
		all.sort();
		return all.join(' ');
	}
	const QString both_paired = "1a:anna 1c:ben 2b:anna 3d:ben";

	QStringList Secrets(const QString &name)
	{
		VersionBefore file;
		QStringList left;
		for(const QString &key : file.settings.allKeys())
			if(file.settings.value(key).toString().startsWith(name + "-"))
				left.append(key);
		return left;
	}

	int writes_left = 0;
	std::optional<QMap<QString, QVariant>> at_stop;

	// Leaves the file as a crash would, after so many values were written; false when it got to its end before. The
	// work goes on to its end all the same, as nothing that tidies up after it may touch what a crash leaves.
	bool StopsAfter(int writes, const std::function<void()> &work)
	{
		writes_left = writes;
		at_stop.reset();
		SettingsWrite::written = [] {
			if(!writes_left--)
				at_stop = Everything();
		};
		work();
		SettingsWrite::written = nullptr;
		if(at_stop)
			Restore(*at_stop);
		return at_stop.has_value();
	}

	QString NameOf(quint64 id) { return id == anna ? "anna" : id == ben ? "ben" : id == cleo ? "cleo" : QString::number(id); }

	SavedAccount Renewed(quint64 id, const QString &number)
	{
		SavedAccount account = Account(id, NameOf(id));
		account.token += number;
		account.refresh_token += number;
		return account;
	}

	// A copy of the app that does what it reads: after how many writes it stops, what, for whom, with which console
	int Walk()
	{
		std::optional<Settings> settings;
		settings.emplace(QString());
		std::string line;
		while(std::getline(std::cin, line))
		{
			const QStringList words = QString::fromStdString(line).split(' ');
			const QString what = words[1], number = words[4];
			const quint64 account = words[2].toULongLong();
			const HostMAC mac = Mac(static_cast<uint8_t>(words[3].toInt()));
			writes_left = words[0].toInt();
			SettingsWrite::written = [] {
				if(writes_left < 0 || writes_left--)
					return;
				// As in the registry, where every value is there at once
				QSettings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), "Test").sync();
				_Exit(9);
			};
			if(what == "sign-in")
				settings->SignedIn(Renewed(account, number));
			else if(what == "renew")
				settings->ChangeAccount(account, [&](SavedAccount &held) {
					if(!held.HasSignIn())
						return false;
					held = Renewed(account, number);
					return true;
				});
			else if(what == "use")
				settings->UseAccount(account);
			else if(what == "use-here")
				settings->UseAccountHere(account);
			else if(what == "sign-out")
				settings->RemoveAccount(account);
			else if(what == "register")
				settings->AddRegisteredHost(Console(static_cast<uint8_t>(words[3].toInt()), account, static_cast<char>(number.toInt())));
			else if(what == "see")
			{
				if(const auto known = settings->GetPairing(mac, account))
					settings->ChangePairing(*known, [&](RegisteredHost &host) { host.SetDeviceUid(number); });
			}
			else if(what == "delete")
				settings->RemoveRegisteredHost(mac);
			else if(what == "start")
			{
				settings.reset();
				settings.emplace(QString());
			}
			QCoreApplication::processEvents();
			SettingsWrite::written = nullptr;
			std::cout << settings->Accounts().InUse() << ' ' << settings->GetPsnRefreshToken().toStdString() << std::endl;
		}
		return 0;
	}

	// What the test program does when it is started as another copy of the app
	int OtherCopy(const QStringList &args)
	{
		QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, args[2]);
		if(args[1] == "--walk")
			return Walk();
		Settings settings{QString()};
		if(args[1] == "--switch")
			return settings.UseAccount(ben) ? 0 : 1;
		if(args[1] == "--sign-in")
		{
			settings.SignedIn(Account(ben, "ben"));
			settings.AddRegisteredHost(Console(1, ben, 'c'));
			return 0;
		}
		if(args[1] == "--sign-out")
		{
			settings.RemoveAccount(anna);
			return 0;
		}
		if(args[1] == "--renew")
		{
			SavedAccount account = *settings.Accounts().Find(anna);
			account.refresh_token = "anna-renewed";
			return settings.SaveAccount(account) ? 0 : 1;
		}
		if(args[1] == "--register")
		{
			settings.AddRegisteredHost(Console(1, anna, 'n'));
			return 0;
		}
		if(args[1] == "--delete")
		{
			settings.RemoveRegisteredHost(Mac(2));
			return 0;
		}
		if(args[1] == "--cleo")
		{
			settings.SignedIn(Account(cleo, "cleo"));
			return 0;
		}
		if(args[1] == "--slow")
		{
			// Says that it is in the middle of it and takes its time
			SettingsWrite::written = [] {
				SettingsWrite::written = nullptr;
				std::cout << "writing" << std::endl;
				QThread::msleep(300);
			};
			settings.AddRegisteredHost(Console(20, anna));
			return 0;
		}
		if(args[1] == "--hang")
		{
			SettingsWrite::written = [] {
				SettingsWrite::written = nullptr;
				std::cout << "writing" << std::endl;
				std::string line;
				std::getline(std::cin, line);
			};
			settings.AddRegisteredHost(Console(20, anna));
			return 0;
		}
		for(int i = 0; i < 5; i++)
			settings.AddRegisteredHost(Console(static_cast<uint8_t>(args[1].mid(2).toInt() + i), anna));
		return 0;
	}
}

class SavedAccountsTest : public QObject
{
	Q_OBJECT

	private:
		std::optional<QTemporaryDir> folder;

		void RunOther(const QString &what)
		{
			QProcess other;
			other.setProcessChannelMode(QProcess::ForwardedChannels);
			other.start(QCoreApplication::applicationFilePath(), {what, folder->path()});
			QVERIFY(other.waitForFinished());
			QCOMPARE(other.exitCode(), 0);
		}

		// Anna and Ben are signed in and Anna is in use. Both play on console 1, Anna alone on 2 and Ben alone on 3.
		static void TwoAccounts()
		{
			OneAccount(anna, "anna");
			Settings settings{QString()};
			settings.AddRegisteredHost(Console(1, 0, 'a'));
			settings.AddRegisteredHost(Console(2, anna, 'b'));
			settings.SignedIn(Account(ben, "ben"));
			settings.AddRegisteredHost(Console(1, ben, 'c'));
			settings.AddRegisteredHost(Console(3, ben, 'd'));
			QVERIFY(settings.UseAccount(anna));
		}

	private slots:
		void anAccountIdIsTypedEitherWay()
		{
			const quint64 anna = 0x0123456789abcdefull;
			QCOMPARE(SavedAccounts::IdOfTyped(SavedAccounts::Base64Of(anna)), anna);
			QCOMPARE(SavedAccounts::IdOfTyped(" " + QString::number(anna) + " "), anna);
			QCOMPARE(SavedAccounts::IdOfTyped("18446744073709551615"), 0xffffffffffffffffull);
			// The base64 form without its =, even when it is only digits
			QCOMPARE(SavedAccounts::IdOfTyped(SavedAccounts::Base64Of(anna).chopped(1)), anna);
			QCOMPARE(SavedAccounts::IdOfTyped("12345678901"), SavedAccounts::IdOf("12345678901="));
			// Too big for an account number, too short, mistyped or not one at all
			QCOMPARE(SavedAccounts::IdOfTyped("18446744073709551616"), quint64(0));
			QCOMPARE(SavedAccounts::IdOfTyped("123456789012345678901"), quint64(0));
			QCOMPARE(SavedAccounts::IdOfTyped("12345678"), quint64(0));
			QCOMPARE(SavedAccounts::IdOfTyped("my-account-ID"), quint64(0));
			QCOMPARE(SavedAccounts::IdOfTyped("ASNFZ4mr-+8="), quint64(0));
			QCOMPARE(SavedAccounts::IdOfTyped(""), quint64(0));
			QCOMPARE(SavedAccounts::IdOfTyped("abc"), quint64(0));
			QCOMPARE(SavedAccounts::IdOfTyped("-5"), quint64(0));
		}

		void initTestCase()
		{
			QSettings::setDefaultFormat(QSettings::IniFormat);
			QCoreApplication::setOrganizationName("ChiakiAccountsTest");
			QCoreApplication::setApplicationName("Test");
		}

		void init()
		{
			folder.emplace();
			QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder->path());
		}

		// Upgrade

		void AFileWithOneAccountStaysAsItIs()
		{
			{
				// So that everything else this version writes at the start is there
				Settings settings{QString()};
			}
			QMap<QString, QVariant> before;
			{
				OneAccount(anna, "anna");
				VersionBefore old;
				old.SaveConsoles({Console(1, 0), Console(2, 0), Console(3, 0)});
				// Registered for an account that isn't here, as later versions note it
				old.settings.setValue("registered_hosts/3/account_id", QVariant::fromValue(quint64(77)));
				before = Everything(old.settings);
			}
			{
				Settings settings{QString()};
				QCOMPARE(settings.Accounts().InUse(), anna);
				QCOMPARE(settings.Accounts().All(), QList<SavedAccount>{Account(anna, "anna")});
				QVERIFY(!settings.Accounts().HasOthers());
				// Even a console that was registered for an account that isn't here
				QCOMPARE(settings.GetRegisteredHosts().size(), 3);
				QCOMPARE(settings.GetAllPairings().size(), 3);
			}
			VersionBefore old;
			QCOMPARE(Everything(old.settings), before);
		}

		void AProfileWithoutASignInStaysAsItIs()
		{
			{
				VersionBefore old;
				old.settings.setValue("settings/psn_account_id", SavedAccounts::Base64Of(anna));
				old.settings.setValue("settings/psn_online_id", "typed");
			}
			Settings settings{QString()};
			QCOMPARE(settings.GetPsnAccountId(), SavedAccounts::Base64Of(anna));
			QCOMPARE(settings.GetPsnOnlineId(), QString("typed"));
			// An ID that was only typed to register a console is nobody's account
			QVERIFY(settings.Accounts().All().isEmpty());
			settings.SignedIn(Account(ben, "ben"));
			QCOMPARE(Ids(settings), QList<quint64>{ben});
		}

		// Several accounts

		void AnotherSignInKeepsTheFirst()
		{
			OneAccount(anna, "anna");
			Settings settings{QString()};
			QSignalSpy changed(&settings, &Settings::AccountInUseChanged);
			settings.SignedIn(Account(ben, "ben"));
			QCOMPARE(changed.size(), 1);
			QCOMPARE(settings.Accounts().InUse(), ben);
			QCOMPARE(settings.GetPsnRefreshToken(), QString("ben-refresh"));
			QCOMPARE(settings.GetPsnOnlineId(), QString("ben"));
			QCOMPARE(Ids(settings), (QList<quint64>{anna, ben}));
			QCOMPARE(settings.Accounts().Find(anna), std::optional(Account(anna, "anna")));

			settings.SignedIn(Account(cleo, "cleo"));
			QVERIFY(settings.UseAccount(anna));
			QCOMPARE(changed.size(), 3);
			// The order is that of adding, whichever is in use
			QCOMPARE(Ids(settings), (QList<quint64>{anna, ben, cleo}));
			QVERIFY(!settings.UseAccount(77));
			QCOMPARE(settings.Accounts().InUse(), anna);
			Settings again{QString()};
			QCOMPARE(Ids(again), (QList<quint64>{anna, ben, cleo}));
			for(const auto &[id, name] : {std::pair(anna, "anna"), {ben, "ben"}, {cleo, "cleo"}})
				QCOMPARE(again.Accounts().Find(id), std::optional(Account(id, name)));
		}

		void TheSameAccountAgainIsNotASecondOne()
		{
			TwoAccounts();
			Settings settings{QString()};
			SavedAccount again = Account(ben, "ben");
			again.refresh_token = "newer";
			settings.SignedIn(again);
			QCOMPARE(Ids(settings), (QList<quint64>{anna, ben}));
			QCOMPARE(settings.Accounts().InUse(), ben);
			QCOMPARE(settings.GetPsnRefreshToken(), QString("newer"));
			settings.SignedIn(again);
			QCOMPARE(Ids(settings), (QList<quint64>{anna, ben}));
		}

		void ARenewalGoesWhereItsAccountIs()
		{
			TwoAccounts();
			Settings settings{QString()};
			QSignalSpy changed(&settings, &Settings::AccountInUseChanged);
			SavedAccount renewed = Account(ben, "ben");
			renewed.token = "renewed";
			settings.SaveAccount(renewed);
			QCOMPARE(settings.GetPsnAuthToken(), QString("anna-token"));
			QCOMPARE(settings.Accounts().Find(ben)->token, QString("renewed"));
			QVERIFY(changed.isEmpty());
			settings.UseAccount(ben);
			QCOMPARE(settings.GetPsnAuthToken(), QString("renewed"));
		}

		void SigningOneOutLeavesTheOthers()
		{
			TwoAccounts();
			Settings settings{QString()};
			settings.RemoveAccount(anna);
			QCOMPARE(settings.Accounts().InUse(), ben);
			QCOMPARE(Ids(settings), QList<quint64>{ben});
			QCOMPARE(settings.GetPsnRefreshToken(), QString("ben-refresh"));
			QCOMPARE(KeyOf(settings.GetRegisteredHost(Mac(1))), 'c');
			settings.RemoveAccount(ben);
			QVERIFY(settings.Accounts().All().isEmpty());
			QVERIFY(settings.GetPsnRefreshToken().isEmpty() && settings.GetPsnAccountId().isEmpty() && settings.GetPsnOnlineId().isEmpty());
			// Its consoles still play at home, as ever
			QCOMPARE(settings.GetRegisteredHosts().size(), 3);
			QVERIFY(VersionBefore().settings.allKeys().filter("psn_account_info").isEmpty());
			QVERIFY(VersionBefore().settings.allKeys().filter("psn_accounts").isEmpty());
		}

		void AnExpiredAccountStaysWithoutItsSignIn()
		{
			TwoAccounts();
			Settings settings{QString()};
			settings.ExpireAccount(ben, "ben-refresh");
			QCOMPARE(settings.Accounts().InUse(), anna);
			QCOMPARE(settings.Accounts().KindOf(ben), AccountKind::Expired);
			QCOMPARE(settings.Accounts().Find(ben)->name, QString("ben"));
			QVERIFY(!settings.Accounts().Find(ben)->HasSignIn());
			QVERIFY(settings.UseAccount(ben));
			QVERIFY(settings.UseAccount(anna));
			QCOMPARE(Ids(settings), (QList<quint64>{anna, ben}));
			settings.SignedIn(Account(ben, "ben"));
			QCOMPARE(settings.Accounts().KindOf(ben), AccountKind::Signed);
		}

		void AnAccountCanBeAnIdAlone()
		{
			OneAccount(anna, "anna");
			Settings settings{QString()};
			settings.AddAccountById(ben, "Ben");
			QCOMPARE(settings.Accounts().InUse(), ben);
			QCOMPARE(settings.Accounts().KindOf(ben), AccountKind::IdOnly);
			QVERIFY(settings.GetPsnRefreshToken().isEmpty());
			QVERIFY(settings.UseAccount(anna));
			QCOMPARE(Ids(settings), (QList<quint64>{anna, ben}));
			// Adding the ID of an account that is signed in doesn't sign it out
			settings.AddAccountById(anna, QString());
			QCOMPARE(settings.Accounts().Find(anna), std::optional(Account(anna, "anna")));
			QCOMPARE(settings.Accounts().KindOf(anna), AccountKind::Signed);
		}

		// It isn't an online ID, which registers a PS4 and goes to PlayStation
		void ANameGivenHereIsNoOnlineId()
		{
			OneAccount(anna, "anna");
			{
				Settings settings{QString()};
				settings.AddAccountById(ben, "Ben");
				QVERIFY(settings.GetPsnOnlineId().isEmpty());
				QVERIFY(settings.Accounts().Find(ben)->name.isEmpty());
				QCOMPARE(settings.Accounts().ShownName(*settings.Accounts().Find(ben)), QString("Ben"));
				settings.NameAccount(ben, "Benny");
				settings.NameAccount(77, "nobody");
				QVERIFY(settings.UseAccount(anna));
			}
			Settings settings{QString()};
			const auto shown = [&settings](quint64 id) { return settings.Accounts().ShownName(*settings.Accounts().Find(id)); };
			QCOMPARE(shown(ben), QString("Benny"));
			QVERIFY(settings.Accounts().OwnName(77).isEmpty());
			const QString path = folder->filePath("names.ini");
			QVERIFY(settings.ExportSettings(path));
			QFile file(path);
			QVERIFY(file.open(QIODevice::ReadOnly));
			QVERIFY(!file.readAll().contains("Benny"));
			file.close();
			QVERIFY(settings.ImportSettings(path));
			Settings after{QString()};
			QCOMPARE(after.Accounts().OwnName(ben), QString("Benny"));
			// The online ID comes first once it is known
			after.SignedIn(Account(ben, "ben"));
			QCOMPARE(after.GetPsnOnlineId(), QString("ben"));
			QCOMPARE(after.Accounts().ShownName(*after.Accounts().Find(ben)), QString("ben"));
			after.RemoveAccount(ben);
			QVERIFY(after.Accounts().OwnName(ben).isEmpty());
		}

		void APictureBelongsToItsAccount()
		{
			TwoAccounts();
			Settings settings{QString()};
			settings.SetAccountPicture(ben, "https://example.com/ben.png");
			settings.SetAccountPicture(77, "https://example.com/nobody.png");
			QVERIFY(settings.Accounts().Picture(anna).isEmpty());
			settings.UseAccount(ben);
			QCOMPARE(settings.Accounts().Picture(ben), QString("https://example.com/ben.png"));
			settings.RemoveAccount(ben);
			settings.SignedIn(Account(ben, "ben"));
			QVERIFY(settings.Accounts().Picture(ben).isEmpty());
			QVERIFY(settings.Accounts().Picture(77).isEmpty());
		}

		// Consoles

		void EachAccountHasItsOwnPairings()
		{
			TwoAccounts();
			Settings settings{QString()};
			QCOMPARE(settings.GetRegisteredHosts().size(), 2);
			QCOMPARE(KeyOf(settings.GetRegisteredHost(Mac(1))), 'a');
			// What had no account was Anna's
			QCOMPARE(settings.GetRegisteredHost(Mac(1)).GetAccountId(), anna);
			QVERIFY(!settings.GetRegisteredHostRegistered(Mac(3)));
			QVERIFY(!settings.GetNicknameRegisteredHostRegistered("PS5-3"));
			QVERIFY(settings.IsConsoleKnown(Mac(3)));
			QCOMPARE(settings.OtherAccountOf(Mac(3)), ben);
			QCOMPARE(settings.OtherAccountOf(Mac(1)), 0u);
			QCOMPARE(settings.GetAllPairings().size(), 4);

			settings.UseAccount(ben);
			QCOMPARE(settings.GetRegisteredHosts().size(), 2);
			QCOMPARE(KeyOf(settings.GetRegisteredHost(Mac(1))), 'c');
			QCOMPARE(KeyOf(settings.GetRegisteredHost(Mac(3))), 'd');
			QVERIFY(!settings.GetRegisteredHostRegistered(Mac(2)));
			QCOMPARE(settings.OtherAccountOf(Mac(2)), anna);
			settings.UseAccount(anna);
			QCOMPARE(KeyOf(settings.GetRegisteredHost(Mac(1))), 'a');
			QCOMPARE(settings.GetAllPairings().size(), 4);
		}

		void WhatIsKnownOfAConsoleIsSharedAndItsPinIsNot()
		{
			TwoAccounts();
			Settings settings{QString()};
			RegisteredHost mine = settings.GetRegisteredHost(Mac(1));
			mine.SetConsolePin(mine, "1234");
			settings.AddRegisteredHost(mine);
			RegisteredHost renamed(CHIAKI_TARGET_PS5_1, Mac(1), "Den", QByteArray("1a2b3c4d"), QByteArray(16, 'a'), 2, anna, QString(64, 'd'), "192.168.1.77");
			renamed.KeepAppFields(mine);
			settings.AddRegisteredHost(renamed);
			settings.UseAccount(ben);
			const RegisteredHost other = settings.GetRegisteredHost(Mac(1));
			QCOMPARE(other.GetServerNickname(), QString("Den"));
			QCOMPARE(other.GetLastAddress(), QString("192.168.1.77"));
			QCOMPARE(other.GetDeviceUid(), QString(64, 'd'));
			QVERIFY(other.GetConsolePin().isEmpty());
			QCOMPARE(KeyOf(other), 'c');
			settings.UseAccount(anna);
			QCOMPARE(settings.GetRegisteredHost(Mac(1)).GetConsolePin(), QString("1234"));
		}

		void WhatStartsAStreamChangesAccountsOnlyUntilTheEnd()
		{
			TwoAccounts();
			const auto left = [] { VersionBefore file; return Everything(file.settings); };
			Settings settings{QString()};
			const auto before = left();
			// One for the command line, though it is Ben's
			QCOMPARE(settings.GetConsoles().size(), 3);
			settings.SetAutoConnectHost(QByteArray::fromHex("020202020203"));
			QVERIFY(settings.GetAutoConnectHost().GetServerMAC() == HostMAC());
			QVERIFY(settings.UseAccountHere(settings.OtherAccountOf(settings.GetAutoConnectMac())));
			QCOMPARE(settings.Accounts().InUse(), ben);
			QVERIFY(settings.GetAutoConnectHost().GetServerMAC() == Mac(3));
			QCOMPARE(KeyOf(settings.GetRegisteredHost(Mac(1))), 'c');
			QCOMPARE(settings.GetPsnRefreshToken(), QString("ben-refresh"));
			QCOMPARE(settings.GetPsnAccountId(), SavedAccounts::Base64Of(ben));
			QCOMPARE(settings.GetPsnAppAccount(), ben);
			QCOMPARE(settings.OtherAccountOf(Mac(2)), anna);

			// What is saved meanwhile goes to the right places
			SavedAccount renewed = Account(ben, "ben");
			renewed.token = "renewed";
			QVERIFY(settings.SaveAccount(renewed));
			settings.AddRegisteredHost(Console(1, ben, 'n'));
			{
				Settings next{QString()};
				QCOMPARE(next.Accounts().InUse(), anna);
				QCOMPARE(next.GetPsnRefreshToken(), QString("anna-refresh"));
				QCOMPARE(next.Accounts().Find(ben)->token, QString("renewed"));
				QCOMPARE(Pairings(next), QString("1a:anna 1n:ben 2b:anna 3d:ben"));
				QCOMPARE(KeyOf(next.GetRegisteredHost(Mac(1))), 'a');
			}
			settings.AddRegisteredHost(Console(1, ben, 'c'));
			SavedAccount again = Account(ben, "ben");
			settings.SaveAccount(again);
			auto after = left();
			after.remove("settings/auto_connect_mac");
			QCOMPARE(after, before);

			// Chosen by a person it stays
			QVERIFY(settings.UseAccount(ben));
			QCOMPARE(Settings{QString()}.Accounts().InUse(), ben);
		}

		void SigningOutWhileAnotherIsUsedOnlyHere()
		{
			TwoAccounts();
			{
				Settings settings{QString()};
				settings.UseAccountHere(ben);
				settings.RemoveAccount(anna);
				QCOMPARE(settings.Accounts().InUse(), ben);
				QCOMPARE(Ids(settings), QList<quint64>{ben});
				QVERIFY(Secrets("anna").isEmpty());
			}
			TwoAccounts();
			Settings settings{QString()};
			settings.UseAccountHere(ben);
			settings.RemoveAccount(ben);
			QCOMPARE(settings.Accounts().InUse(), anna);
			QCOMPARE(settings.GetPsnRefreshToken(), QString("anna-refresh"));
		}

		void TheKeyOfACommandSaysWhoPlays()
		{
			TwoAccounts();
			Settings settings{QString()};
			const auto with_key = [](uint8_t last, quint64 account, const char *key) {
				return RegisteredHost(CHIAKI_TARGET_PS5_1, Mac(last), "Attic", QByteArray(key).leftJustified(16, '\0'), QByteArray(16, 'q'), 2, account, QString(), QString());
			};
			settings.AddRegisteredHost(with_key(4, ben, "bens"));
			settings.AddRegisteredHost(with_key(5, anna, "annas"));
			settings.AddRegisteredHost(with_key(5, ben, "bens5"));
			settings.UseAccountOfKey(QByteArray("unknown").leftJustified(16, '\0'));
			QCOMPARE(settings.Accounts().InUse(), anna);
			QCOMPARE(settings.AccountOfKey(QByteArray("unknown").leftJustified(16, '\0')), anna);
			// Anna is paired with it as well, so she stays
			settings.UseAccountOfKey(QByteArray("bens5").leftJustified(16, '\0'));
			QCOMPARE(settings.Accounts().InUse(), anna);
			QCOMPARE(settings.AccountOfKey(QByteArray("bens5").leftJustified(16, '\0')), ben);
			settings.UseAccountOfKey(QByteArray("bens").leftJustified(16, '\0'));
			QCOMPARE(settings.Accounts().InUse(), ben);
			QCOMPARE(Settings{QString()}.Accounts().InUse(), anna);
		}

		void DeletingAConsoleTakesEveryPairing()
		{
			TwoAccounts();
			Settings settings{QString()};
			settings.RemoveRegisteredHost(Mac(1));
			settings.UseAccount(ben);
			QVERIFY(!settings.IsConsoleKnown(Mac(1)));
			QCOMPARE(settings.GetAllPairings().size(), 2);

			settings.AddRegisteredHost(Console(2, ben, 'e'));
			settings.RemovePairing(Mac(2), ben);
			QCOMPARE(settings.OtherAccountOf(Mac(2)), anna);
			settings.RemovePairing(Mac(2), anna);
			QVERIFY(!settings.IsConsoleKnown(Mac(2)));
		}

		void WithOneAccountANewPairingReplacesTheOld()
		{
			OneAccount(anna, "anna");
			Settings settings{QString()};
			settings.AddRegisteredHost(Console(1, anna, 'a'));
			settings.AddRegisteredHost(Console(1, 77, 'b'));
			QCOMPARE(settings.GetAllPairings().size(), 1);
			QCOMPARE(KeyOf(settings.GetRegisteredHost(Mac(1))), 'b');
			// Only a console that is another account's is also kept beside the rows
			QCOMPARE(VersionBefore().settings.allKeys().filter("account_hosts").size(), 2);
			settings.AddRegisteredHost(Console(1, anna, 'c'));
			QVERIFY(VersionBefore().settings.allKeys().filter("account_hosts").isEmpty());
		}

		// Going back to the version before, and here again

		void TheVersionBeforeSeesTheAccountInUse()
		{
			TwoAccounts();
			VersionBefore old;
			QCOMPARE(old.Value("psn_account_id"), SavedAccounts::Base64Of(anna));
			QCOMPARE(old.Value("psn_online_id"), QString("anna"));
			QCOMPARE(old.Value("psn_auth_token"), QString("anna-token"));
			QCOMPARE(old.Value("psn_refresh_token"), QString("anna-refresh"));
			QCOMPARE(old.Value("psn_auth_token_expiry"), expiry);
			QCOMPARE(old.Value("psn_device_id"), QString("anna-device"));
			QCOMPARE(old.settings.value("settings/psn_app_account").toULongLong(), anna);
			QCOMPARE(old.Value("psn_app_refresh_token"), QString("anna-app-refresh"));
			QCOMPARE(old.settings.value("version").toInt(), 2);
			const auto consoles = old.Consoles();
			QCOMPARE(consoles.size(), 3);
			QCOMPARE(KeyOf(consoles[0]), 'a');
			QCOMPARE(KeyOf(consoles[2]), 'd');
			QCOMPARE(consoles[2].GetAccountId(), ben);
		}

		void ItSignedOut()
		{
			TwoAccounts();
			VersionBefore().SignOut();
			Settings settings{QString()};
			QCOMPARE(settings.Accounts().InUse(), ben);
			QCOMPARE(Ids(settings), QList<quint64>{ben});
			QCOMPARE(settings.Accounts().Find(ben), std::optional(Account(ben, "ben")));
			QCOMPARE(Pairings(settings), both_paired);
			QCOMPARE(KeyOf(settings.GetRegisteredHost(Mac(1))), 'c');
			QVERIFY(Secrets("anna").isEmpty());
		}

		void ItSignedInWithAnAccountThatWaited()
		{
			TwoAccounts();
			VersionBefore().SignIn(ben, "newest");
			Settings settings{QString()};
			SavedAccount expected = Account(ben, "ben");
			expected.token = "newest-token";
			expected.refresh_token = "newest-refresh";
			QCOMPARE(settings.Accounts().InUse(), ben);
			QCOMPARE(settings.Accounts().All(), QList<SavedAccount>{expected});
			QCOMPARE(Pairings(settings), both_paired);
		}

		void ItSignedInWithAnother()
		{
			TwoAccounts();
			VersionBefore().SignIn(cleo, "cleo");
			Settings settings{QString()};
			// Nothing of Anna's is taken for Cleo's
			const SavedAccount expected{.id = cleo, .token = "cleo-token", .token_expiry = expiry, .refresh_token = "cleo-refresh"};
			QCOMPARE(settings.Accounts().InUse(), cleo);
			QCOMPARE(settings.Accounts().Find(cleo), std::optional(expected));
			QCOMPARE(settings.Accounts().Find(ben), std::optional(Account(ben, "ben")));
			QVERIFY(!settings.Accounts().Holds(anna));
		}

		void ItDeletedTheProfile()
		{
			TwoAccounts();
			VersionBefore().DeleteProfile();
			Settings settings{QString()};
			QVERIFY(settings.Accounts().All().isEmpty());
			QVERIFY(settings.GetAllPairings().isEmpty());
			QVERIFY(Secrets("anna").isEmpty() && Secrets("ben").isEmpty());
		}

		void ItRenewedTheSignIn()
		{
			TwoAccounts();
			VersionBefore().settings.setValue("settings/psn_refresh_token", "renewed");
			Settings settings{QString()};
			QCOMPARE(settings.GetPsnRefreshToken(), QString("renewed"));
			settings.UseAccount(ben);
			QCOMPARE(settings.Accounts().Find(anna)->refresh_token, QString("renewed"));
		}

		void ItChangedTheConsoles()
		{
			TwoAccounts();
			{
				VersionBefore old;
				// Deleted 2 and registered 1 again, which has a new name
				old.SaveConsoles({Console(1, 0, 'n', "Den"), Console(3, 0, 'd')});
			}
			{
				Settings settings{QString()};
				QCOMPARE(KeyOf(settings.GetRegisteredHost(Mac(1))), 'n');
				QVERIFY(!settings.IsConsoleKnown(Mac(2)));
				settings.UseAccount(ben);
				QCOMPARE(KeyOf(settings.GetRegisteredHost(Mac(1))), 'c');
				QCOMPARE(settings.GetRegisteredHost(Mac(1)).GetServerNickname(), QString("Den"));
				settings.UseAccount(anna);
			}
			VersionBefore().SaveConsoles({Console(3, 0, 'd')});
			Settings settings{QString()};
			QCOMPARE(settings.GetAllPairings().size(), 1);
			settings.UseAccount(ben);
			QVERIFY(!settings.IsConsoleKnown(Mac(1)));
		}

		void ItDeletedTheFirstConsoleOrAddedOne()
		{
			// Every row moves, and what that version doesn't know stays at its place
			TwoAccounts();
			{
				VersionBefore old;
				auto consoles = old.Consoles();
				consoles.removeAt(0);
				old.SaveConsoles(consoles);
			}
			QCOMPARE(Pairings(Settings{QString()}), QString("2b:anna 3d:ben"));

			VersionBefore().settings.clear();
			TwoAccounts();
			{
				VersionBefore old;
				auto consoles = old.Consoles();
				consoles.prepend(Console(0, 0, 'z'));
				old.SaveConsoles(consoles);
			}
			QCOMPARE(Pairings(Settings{QString()}), "0z:anna " + both_paired);
		}

		void ItRegisteredAConsoleThatOnlyAnotherHad()
		{
			TwoAccounts();
			{
				VersionBefore old;
				auto consoles = old.Consoles();
				consoles[2] = Console(3, 0, 'n');
				old.SaveConsoles(consoles);
			}
			for(int i = 0; i < 2; i++)
			{
				Settings settings{QString()};
				QCOMPARE(Pairings(settings), QString("1a:anna 1c:ben 2b:anna 3d:ben 3n:anna"));
				QCOMPARE(KeyOf(settings.GetRegisteredHost(Mac(3))), 'n');
				settings.AddRegisteredHost(settings.GetRegisteredHost(Mac(3)));
			}
		}

		void BeingStoppedWhileSwitchingLosesNothing()
		{
			TwoAccounts();
			VersionBefore file;
			const auto start = Everything(file.settings);
			int stops = 0;
			for(bool stopped = true; stopped; stops++)
			{
				Restore(start);
				{
					Settings settings{QString()};
					stopped = StopsAfter(stops, [&] { settings.UseAccount(ben); });
				}
				Settings settings{QString()};
				QCOMPARE(settings.Accounts().All(), (QList<SavedAccount>{Account(anna, "anna"), Account(ben, "ben")}));
				QVERIFY(settings.Accounts().InUse() == anna || settings.Accounts().InUse() == ben);
				QCOMPARE(Pairings(settings), both_paired);
				QCOMPARE(KeyOf(settings.GetRegisteredHost(Mac(1))), settings.Accounts().InUse() == anna ? 'a' : 'c');
				settings.RemoveAccount(anna);
				QVERIFY2(Secrets("anna").isEmpty(), qPrintable(Secrets("anna").join(' ')));
				settings.RemoveAccount(ben);
				QVERIFY2(Secrets("ben").isEmpty(), qPrintable(Secrets("ben").join(' ')));
			}
			QVERIFY(stops > 30);
		}

		void BeingStoppedWhileSigningOutOrInLosesNoOther()
		{
			TwoAccounts();
			VersionBefore file;
			const auto start = Everything(file.settings);
			for(const quint64 gone : {anna, ben})
			{
				const QString name = gone == anna ? "anna" : "ben", other = gone == anna ? "ben" : "anna";
				int stops = 0;
				for(bool stopped = true; stopped; stops++)
				{
					Restore(start);
					{
						Settings settings{QString()};
						stopped = StopsAfter(stops, [&] { settings.RemoveAccount(gone); });
					}
					Settings settings{QString()};
					QCOMPARE(settings.Accounts().Find(gone == anna ? ben : anna), std::optional(Account(gone == anna ? ben : anna, other)));
					QCOMPARE(Pairings(settings), both_paired);
					// Whole or gone, whichever value was the last
					if(const auto left = settings.Accounts().Find(gone))
						QCOMPARE(*left, Account(gone, name));
					settings.RemoveAccount(gone);
					QVERIFY2(Secrets(name).isEmpty(), qPrintable(Secrets(name).join(' ')));
				}
				QVERIFY(stops > 5);
			}

			file.settings.clear();
			OneAccount(anna, "anna");
			{
				Settings settings{QString()};
				settings.AddRegisteredHost(Console(1, 0, 'a'));
			}
			const auto alone = Everything(file.settings);
			for(int stops = 0, stopped = true; stopped; stops++)
			{
				Restore(alone);
				{
					Settings settings{QString()};
					stopped = StopsAfter(stops, [&] { settings.SignedIn(Account(ben, "ben")); });
				}
				Settings settings{QString()};
				QCOMPARE(settings.Accounts().Find(anna), std::optional(Account(anna, "anna")));
				QCOMPARE(settings.GetAllPairings().size(), 1);
				settings.UseAccount(anna);
				QCOMPARE(KeyOf(settings.GetRegisteredHost(Mac(1))), 'a');
			}
		}

		void BeingStoppedWhileSavingAConsoleLosesNoOther()
		{
			TwoAccounts();
			VersionBefore file;
			const auto start = Everything(file.settings);
			for(int stops = 0, stopped = true; stopped; stops++)
			{
				Restore(start);
				{
					Settings settings{QString()};
					// At a new address, which every pairing of the console has
					const RegisteredHost moved(CHIAKI_TARGET_PS5_1, Mac(1), "Den", QByteArray("1a2b3c4d"), QByteArray(16, 'a'), 2, anna, QString(), "192.168.1.77");
					stopped = StopsAfter(stops, [&] { settings.AddRegisteredHost(moved); });
				}
				QCOMPARE(Pairings(Settings{QString()}), both_paired);
			}
		}

		void WhatItRegisteredStaysWithItsAccount()
		{
			const auto add = [](const RegisteredHost &host) {
				VersionBefore old;
				auto consoles = old.Consoles();
				consoles.append(host);
				old.SaveConsoles(consoles);
			};
			// It signed out after it, so nobody is in use when this version starts, which it does twice
			TwoAccounts();
			add(Console(9, 0, 'n'));
			VersionBefore().SignOut();
			for(int i = 0; i < 2; i++)
				QCOMPARE(Pairings(Settings{QString()}), both_paired + " 9n:anna");

			// Somebody else signs in after a start in between
			VersionBefore().settings.clear();
			TwoAccounts();
			{
				VersionBefore old;
				auto consoles = old.Consoles();
				consoles[0] = Console(1, 0, 'n');
				old.SaveConsoles(consoles);
			}
			{
				Settings settings{QString()};
			}
			VersionBefore().SignIn(ben, "newest");
			QCOMPARE(Pairings(Settings{QString()}), QString("1c:ben 1n:anna 2b:anna 3d:ben"));

			// The first console of all
			VersionBefore().settings.clear();
			OneAccount(anna, "anna");
			Settings{QString()}.SignedIn(Account(ben, "ben"));
			Settings{QString()}.UseAccount(anna);
			add(Console(9, 0, 'n'));
			VersionBefore().SignOut();
			QCOMPARE(Pairings(Settings{QString()}), QString("9n:anna"));
		}

		void ItRegisteredAgainWhatSomebodyWhoLeftHadToo()
		{
			// Anna is alone and has a console without an account beside one of Ben's
			OneAccount(anna, "anna");
			{
				Settings settings{QString()};
				settings.AddRegisteredHost(Console(1, 0, 'a'));
				settings.AddRegisteredHost(Console(2, ben, 'b'));
			}
			{
				VersionBefore old;
				auto consoles = old.Consoles();
				consoles[0] = Console(1, 0, 'n');
				old.SaveConsoles(consoles);
			}
			QCOMPARE(Pairings(Settings{QString()}), QString("1n:anna 2b:ben"));
		}

		void WhatItDeletedStaysDeleted()
		{
			TwoAccounts();
			{
				VersionBefore old;
				auto consoles = old.Consoles();
				consoles.removeAt(0);
				old.SaveConsoles(consoles);
			}
			{
				Settings settings{QString()};
			}
			{
				VersionBefore old;
				auto consoles = old.Consoles();
				consoles.prepend(Console(1, 0, 'n'));
				old.SaveConsoles(consoles);
			}
			QCOMPARE(Pairings(Settings{QString()}), QString("1n:anna 2b:anna 3d:ben"));
		}

		void ItRegisteredAConsoleAfterAStop()
		{
			TwoAccounts();
			VersionBefore().settings.setValue("settings/account_hosts/writing", true);
			{
				Settings settings{QString()};
			}
			{
				VersionBefore old;
				auto consoles = old.Consoles();
				consoles.append(Console(9, 0, 'n'));
				old.SaveConsoles(consoles);
			}
			QCOMPARE(Pairings(Settings{QString()}), both_paired + " 9n:anna");
		}

		void ItRegisteredAConsoleWhileAnotherAccountIsUsedHere()
		{
			// The two shouldn't be open together, but then it is still the file's account that has the console
			TwoAccounts();
			Settings settings{QString()};
			settings.UseAccountHere(ben);
			{
				VersionBefore old;
				auto consoles = old.Consoles();
				consoles.append(Console(9, 0, 'n'));
				old.SaveConsoles(consoles);
			}
			settings.AddRegisteredHost(Console(8, ben, 'h'));
			QCOMPARE(Pairings(settings), both_paired + " 8h:ben 9n:anna");
		}

		void ItSignedInWithAnotherWhenThereWasOne()
		{
			OneAccount(anna, "anna");
			{
				Settings settings{QString()};
			}
			VersionBefore().SignOut();
			VersionBefore().SignIn(ben, "ben");
			Settings settings{QString()};
			const SavedAccount expected{.id = ben, .token = "ben-token", .token_expiry = expiry, .refresh_token = "ben-refresh"};
			QCOMPARE(settings.Accounts().Find(ben), std::optional(expected));
			QVERIFY(Secrets("anna").isEmpty());
		}

		void ItSignedOutTheOnlyAccount()
		{
			OneAccount(anna, "anna");
			{
				Settings settings{QString()};
			}
			VersionBefore().SignOut();
			{
				Settings settings{QString()};
				QVERIFY(settings.GetPsnOnlineId().isEmpty());
			}
			QVERIFY2(Secrets("anna").isEmpty(), qPrintable(Secrets("anna").join(' ')));
			VersionBefore().SignIn(ben, "ben");
			QVERIFY(Settings{QString()}.GetPsnOnlineId().isEmpty());
		}

		void BeingStoppedWhileRegisteringAgainKeepsTheOwner()
		{
			TwoAccounts();
			VersionBefore file;
			const auto start = Everything(file.settings);
			for(int stops = 0, stopped = true; stopped; stops++)
			{
				Restore(start);
				{
					Settings settings{QString()};
					stopped = StopsAfter(stops, [&] { settings.AddRegisteredHost(Console(3, ben, 'n')); });
				}
				const QString got = Pairings(Settings{QString()});
				QVERIFY2(got == both_paired || got == "1a:anna 1c:ben 2b:anna 3n:ben", qPrintable(got));
			}
		}

		void BeingStoppedWithOneAccountLosesNoConsole()
		{
			// As the registry keeps it, where nothing is saved beside the rows
			OneAccount(anna, "anna");
			{
				Settings settings{QString()};
				for(const uint8_t console : {2, 4, 6})
					settings.AddRegisteredHost(Console(console, anna, static_cast<char>('a' + console)));
			}
			VersionBefore file;
			const auto start = Everything(file.settings);
			const QStringList all = Pairings(Settings{QString()}).split(' ');
			for(const uint8_t console : {1, 3, 5, 7, 2, 4, 6})
			{
				const bool add = console % 2;
				const QString changed = QString("%1%2:anna").arg(console).arg(QChar(add ? 'n' : 'a' + console));
				QStringList without = all;
				without.removeOne(changed);
				for(int stops = 0, stopped = true; stopped; stops++)
				{
					Restore(start);
					{
						Settings settings{QString()};
						stopped = StopsAfter(stops, [&] { add ? settings.AddRegisteredHost(Console(console, anna, 'n')) : settings.RemoveRegisteredHost(Mac(console)); });
					}
					// The version before finds them by address and by name, where the last one counts too
					QMap<QString, QString> by_address, by_name;
					for(const RegisteredHost &host : VersionBefore().Consoles())
					{
						by_address[host.GetServerMAC().ToString()] = QString("%1%2:anna").arg(host.GetServerMAC().GetMAC()[5]).arg(QChar(KeyOf(host)));
						by_name[host.GetServerNickname()] = host.GetServerNickname().mid(4) + KeyOf(host) + ":anna";
					}
					for(QStringList got : {Pairings(Settings{QString()}).split(' '), by_address.values(), by_name.values()})
					{
						const QString seen = QString("%1 stopped after %2: %3").arg(changed).arg(stops).arg(got.join(' '));
						const bool there = got.removeOne(changed);
						got.sort();
						QVERIFY2(got == without && (stopped || there == add), qPrintable(seen));
					}
				}
			}
		}

		// Where a released version left rows in between, what is deleted and what is new can be saved at once
		void BeingStoppedWhileConsolesComeAndGoKeepsTheRest()
		{
			OneAccount(anna, "anna");
			{
				Settings settings{QString()};
				for(const uint8_t console : {2, 4, 6})
					settings.AddRegisteredHost(Console(console, anna, static_cast<char>('a' + console)));
			}
			const auto start = Everything();
			const std::pair<QList<uint8_t>, QString> wanted[] = {{{1, 4, 6}, "4e:anna 6g:anna"}, {{4, 5, 6}, "4e:anna 6g:anna"}, {{2, 4, 7}, "2c:anna 4e:anna"}, {{1, 3, 6}, "6g:anna"}};
			for(const auto &[consoles, stay] : wanted)
				for(int stops = 0, stopped = true; stopped; stops++)
				{
					Restore(start);
					{
						VersionBefore file;
						SavedPairings pairings;
						pairings.Load(file.settings, anna, anna);
						for(const uint8_t old : {2, 4, 6})
							if(!consoles.contains(old))
								pairings.Remove(Mac(old));
						for(const uint8_t console : consoles)
							if(!pairings.registered.contains(Mac(console)))
								pairings.registered[Mac(console)] = Console(console, anna, 'n');
						stopped = StopsAfter(stops, [&] { pairings.Save(file.settings, false, anna); });
					}
					const QStringList got = Pairings(Settings{QString()}).split(' ');
					for(const QString &one : stay.split(' '))
						QVERIFY2(got.contains(one), qPrintable(QString("%1: %2").arg(stops).arg(got.join(' '))));
					for(const QString &one : got)
						QVERIFY2(one.endsWith("n:anna") || QString("2c:anna 4e:anna 6g:anna").contains(one), qPrintable(QString("%1: %2").arg(stops).arg(got.join(' '))));
				}
		}

		// No version writes them in another order, but somebody can have edited the file
		void BeingStoppedWithRowsInAnyOrderKeepsEveryKey()
		{
			for(QList<uint8_t> order : {QList<uint8_t>{6, 4, 2}, {4, 6, 2}})
				for(const uint8_t changed : {5, 2, 4})
				{
					VersionBefore().settings.clear();
					OneAccount(anna, "anna");
					QList<RegisteredHost> consoles;
					QStringList without;
					for(const uint8_t console : order)
					{
						consoles.append(Console(console, 0, static_cast<char>('a' + console)));
						if(console != changed)
							without.append(QString("%1%2").arg(console).arg(QChar('a' + console)));
					}
					without.sort();
					VersionBefore().SaveConsoles(consoles);
					const auto start = Everything();
					for(int stops = 0, stopped = true; stopped; stops++)
					{
						Restore(start);
						{
							Settings settings{QString()};
							stopped = StopsAfter(stops, [&] { changed % 2 ? settings.AddRegisteredHost(Console(changed, anna, 'n')) : settings.RemoveRegisteredHost(Mac(changed)); });
						}
						QMap<QString, QString> older;
						for(const RegisteredHost &host : VersionBefore().Consoles())
							older[host.GetServerMAC().ToString()] = QString("%1%2").arg(host.GetServerMAC().GetMAC()[5]).arg(QChar(KeyOf(host)));
						QStringList newer;
						const Settings settings{QString()};
						for(const RegisteredHost &host : settings.GetAllPairings())
							newer.append(QString("%1%2").arg(host.GetServerMAC().GetMAC()[5]).arg(QChar(KeyOf(host))));
						for(QStringList got : {newer, older.values()})
						{
							const QString seen = QString("%1 first, %2 changed, stopped after %3: %4").arg(order[0]).arg(changed).arg(stops).arg(got.join(' '));
							const bool there = got.removeOne(QString("%1%2").arg(changed).arg(QChar(changed % 2 ? 'n' : 'a' + changed)));
							got.sort();
							QVERIFY2(got == without && (stopped || there == bool(changed % 2)), qPrintable(seen));
						}
					}
				}
		}

		void BeingStoppedWhileSigningOutLeavesNoTokenWithoutAnAccount()
		{
			const auto tokens = [](VersionBefore &file) { return !file.Value("psn_refresh_token").isEmpty() || !file.Value("psn_auth_token").isEmpty(); };
			const auto check = [&](bool app_access, const std::function<void(Settings &)> &leave, const QString &way) {
				VersionBefore().settings.clear();
				OneAccount(anna, "anna");
				if(!app_access)
					for(const char *key : {"psn_device_id", "psn_app_account", "psn_app_token", "psn_app_token_expiry", "psn_app_refresh_token"})
						VersionBefore().settings.remove(QString("settings/") + key);
				const auto start = Everything();
				for(int stops = 0, stopped = true; stopped; stops++)
				{
					Restore(start);
					{
						Settings settings{QString()};
						stopped = StopsAfter(stops, [&] { leave(settings); });
					}
					VersionBefore file;
					const QByteArray at = QString("%1, stopped after %2").arg(way).arg(stops).toUtf8();
					QVERIFY2(!tokens(file) || !file.Value("psn_account_id").isEmpty(), at);
					Settings settings{QString()};
					// The first value says whose it all is, and the second signs out
					if(stops == 0)
					{
						QCOMPARE(settings.Accounts().Find(anna)->refresh_token, QString("anna-refresh"));
						continue;
					}
					QVERIFY2(Secrets("anna").isEmpty(), at + ": " + Secrets("anna").join(' ').toUtf8());
					// Both can also have been typed to register a PS4, so they stay together or go
					QVERIFY2(settings.GetPsnOnlineId().isEmpty() || !settings.GetPsnAccountId().isEmpty(), at);
				}
			};
			for(const bool app_access : {true, false})
			{
				check(app_access, [](Settings &settings) { settings.RemoveAccount(anna); }, "signed out");
				check(app_access, [](Settings &settings) { settings.ExpireAccount(anna, "anna-refresh"); }, "expired");
			}
		}

		// The same holds at every stop while accounts change places, sign out or expire among others
		void NoTokenIsEverThereWithoutAnAccount()
		{
			TwoAccounts();
			const auto start = Everything();
			const std::function<void(Settings &)> changes[] = {
				[](Settings &settings) { settings.UseAccount(ben); },
				[](Settings &settings) { settings.RemoveAccount(anna); },
				[](Settings &settings) { settings.RemoveAccount(ben); },
				[](Settings &settings) { settings.ExpireAccount(anna, "anna-refresh"); },
				[](Settings &settings) { settings.SignedIn(Account(cleo, "cleo")); }};
			for(const auto &change : changes)
				for(int stops = 0, stopped = true; stopped; stops++)
				{
					Restore(start);
					{
						Settings settings{QString()};
						stopped = StopsAfter(stops, [&] { change(settings); });
					}
					VersionBefore file;
					const QString id = file.Value("psn_account_id");
					for(const char *key : {"psn_refresh_token", "psn_auth_token"})
						if(const QString token = file.Value(key); !token.isEmpty())
							QVERIFY2(!id.isEmpty() && (key == QByteArray("psn_auth_token") || token.startsWith(NameOf(SavedAccounts::IdOf(id)) + "-")),
								qPrintable(QString("change %1, stopped after %2: %3 with '%4'").arg(&change - changes).arg(stops).arg(token, id)));
				}
		}

		// Stopped at any value of any change, after which a released version signs in somebody, before this one starts
		void NobodyGetsWhatIsSomebodyElses_data()
		{
			QTest::addColumn<bool>("several");
			QTest::addColumn<bool>("app_access");
			for(const bool several : {false, true})
				for(const bool app_access : {true, false})
					QTest::addRow("%s, %s", several ? "two accounts" : "one account", app_access ? "with app access" : "without") << several << app_access;
		}

		void NobodyGetsWhatIsSomebodyElses()
		{
			QFETCH(bool, several);
			QFETCH(bool, app_access);
			const auto person = [app_access](quint64 id) {
				SavedAccount account = Account(id, NameOf(id));
				if(!app_access)
				{
					account.app_token.clear();
					account.app_token_expiry = 0;
					account.app_refresh_token.clear();
				}
				return account;
			};
			{
				VersionBefore file;
				file.settings.setValue("version", 2);
				file.settings.sync();
				Settings settings{QString()};
				settings.SignedIn(person(anna));
				if(several)
				{
					settings.SignedIn(person(ben));
					settings.AddAccountById(44, QString());
					settings.UseAccount(anna);
				}
			}
			const auto start = Everything();
			using Accounts = QMap<quint64, SavedAccount>;
			const auto read = [] {
				Accounts accounts;
				const Settings settings{QString()};
				for(const SavedAccount &account : settings.Accounts().All())
					accounts[account.id] = account;
				return accounts;
			};
			const std::pair<const char *, std::function<void(Settings &)>> changes[] = {
				{"another signs in", [&](Settings &settings) { settings.SignedIn(person(cleo)); }},
				{"changed", [](Settings &settings) { settings.UseAccount(ben); }},
				{"changed to an ID", [](Settings &settings) { settings.UseAccount(44); }},
				{"signed out", [](Settings &settings) { settings.RemoveAccount(anna); }},
				{"the other signed out", [](Settings &settings) { settings.RemoveAccount(ben); }},
				{"expired", [](Settings &settings) { settings.ExpireAccount(anna, "anna-refresh"); }},
				{"signed in again", [&](Settings &settings) { settings.SignedIn(person(anna)); }},
				{"an ID renamed", [](Settings &settings) {
					settings.UseAccount(44);
					settings.ChangeAccount(44, [](SavedAccount &account) { account.name = "44"; return true; });
				}}};
			for(const auto &[way, change] : changes)
				for(int stops = 0, stopped = true; stopped; stops++)
				{
					Restore(start);
					{
						Settings settings{QString()};
						stopped = StopsAfter(stops, [&] { change(settings); });
					}
					const auto at_stop = Everything();
					const Accounts before = read();
					for(const quint64 next : {quint64(0), anna, ben, cleo})
					{
						const QString at = QString("%1, stopped after %2, then %3: ").arg(way).arg(stops).arg(next ? NameOf(next) : "nobody");
						Restore(at_stop);
						const quint64 replaced = SavedAccounts::IdOf(VersionBefore().Value("psn_account_id"));
						if(next)
						{
							VersionBefore old;
							old.SignIn(next, NameOf(next));
							old.settings.setValue("settings/psn_refresh_token", NameOf(next) + "-older");
						}
						const Accounts after = read();
						// Known limit, also without a stop: nothing says whose the name is until the change gets to it
						if(!several && !app_access && replaced && next != replaced && !at_stop.contains("settings/psn_accounts/in_use"))
							continue;
						for(const SavedAccount &account : after)
						{
							for(const QString &value : {account.name + "-", account.token, account.refresh_token, account.device_id, account.app_token, account.app_refresh_token})
								QVERIFY2(value.size() < 2 || value.startsWith(NameOf(account.id) + "-"), qPrintable(at + NameOf(account.id) + " has " + value));
							if(account.id == next)
								QCOMPARE(account.refresh_token, NameOf(next) + "-older");
						}
						QVERIFY2(!next || after.contains(next), qPrintable(at + "not there"));
						// Only the one whose place was taken goes, and who stays keeps everything
						if(several && strcmp(way, "signed out") && strcmp(way, "the other signed out"))
							for(const quint64 id : {anna, ben, quint64(44)})
								QVERIFY2(before.contains(id), qPrintable(at + NameOf(id) + " was gone before"));
						for(SavedAccount account : before)
						{
							const bool beside = at_stop.contains(QString("settings/psn_accounts/%1/refresh_token").arg(account.id));
							if(next && account.id != next && account.id == replaced && !beside)
								continue;
							QVERIFY2(after.contains(account.id), qPrintable(at + NameOf(account.id) + " is gone"));
							SavedAccount now = after[account.id];
							if(account.id == next)
							{
								account.token = now.token;
								account.token_expiry = now.token_expiry;
								account.refresh_token = now.refresh_token;
							}
							const QStringList has = {now.name, now.device_id, now.token, now.refresh_token, now.app_token, now.app_refresh_token};
							QVERIFY2(now == account, qPrintable(at + NameOf(account.id) + " lost something: " + has.join(' ')));
						}
						QVERIFY2(after.isEmpty() || SavedAccounts::IdOf(VersionBefore().Value("psn_account_id")), qPrintable(at));
					}
				}
		}

		// A released version takes the number of rows away first and puts it back last
		void TheOlderVersionBeingStoppedWhileItSavesLosesNoConsole()
		{
			TwoAccounts();
			const auto start = Everything();
			for(const bool by_hand : {false, true})
			{
				Restore(start);
				{
					VersionBefore old;
					old.settings.remove(by_hand ? "registered_hosts" : "registered_hosts/size");
				}
				QCOMPARE(Pairings(Settings{QString()}), both_paired);
				// The next start has them too, and the rows are whole again
				QCOMPARE(Pairings(Settings{QString()}), both_paired);
				QCOMPARE(VersionBefore().Consoles().size(), 3);
			}
			// Deleted one after the other, which leaves a zero
			Restore(start);
			VersionBefore().settings.setValue("registered_hosts/size", 0);
			QCOMPARE(Pairings(Settings{QString()}), QString());
			QCOMPARE(Pairings(Settings{QString()}), QString());
		}

		void AFileThatNeverHadConsolesStartsAsBefore()
		{
			OneAccount(anna, "anna");
			QVERIFY(!VersionBefore().settings.contains("registered_hosts/size"));
			const auto start = Everything();
			QCOMPARE(Pairings(Settings{QString()}), QString());
			for(const char *key : {"registered_hosts/size", "settings/account_hosts/writing", "settings/psn_accounts/in_use"})
				QCOMPARE(Everything().contains(key), start.contains(key));
			{
				// The second account is the first that says whose consoles are whose
				Settings settings{QString()};
				settings.SignedIn(Account(ben, "ben"));
				settings.AddRegisteredHost(Console(1, ben, 'c'));
			}
			QCOMPARE(Pairings(Settings{QString()}), QString("1c:ben"));
		}

		// Released versions move the consoles and leave what they don't know in its row
		void ADeviceAndAnAddressStayWithTheirConsole()
		{
			const auto console = [](uint8_t number) {
				const RegisteredHost host = Console(number, anna, static_cast<char>('a' + number));
				return RegisteredHost(host.GetTarget(), host.GetServerMAC(), host.GetServerNickname(), host.GetRPRegistKey(), host.GetRPKey(), host.GetRPKeyType(),
					anna, QString("device-%1").arg(number), QString("10.0.0.%1").arg(number));
			};
			OneAccount(anna, "anna");
			{
				Settings settings{QString()};
				for(const uint8_t number : {2, 4, 6})
					settings.AddRegisteredHost(console(number));
			}
			const auto start = Everything();
			for(const bool add : {true, false})
			{
				Restore(start);
				{
					VersionBefore old;
					auto consoles = old.Consoles();
					if(add)
						consoles.prepend(Console(1, 0, 'n'));
					else
						consoles.removeFirst();
					old.SaveConsoles(consoles);
				}
				const Settings settings{QString()};
				QCOMPARE(settings.GetRegisteredHosts().size(), add ? 4 : 2);
				for(const RegisteredHost &host : settings.GetRegisteredHosts())
				{
					const QString number = QString::number(host.GetServerMAC().GetMAC()[5]);
					QVERIFY2(host.GetDeviceUid().isEmpty() || host.GetDeviceUid() == "device-" + number, qPrintable(number + " has " + host.GetDeviceUid()));
					QVERIFY2(host.GetLastAddress().isEmpty() || host.GetLastAddress() == "10.0.0." + number, qPrintable(number + " is at " + host.GetLastAddress()));
				}
			}
			// Rows of before that don't say it are read as they are
			Restore(start);
			{
				VersionBefore old;
				for(const QString &key : old.settings.allKeys().filter("device_of"))
					old.settings.remove(key);
			}
			QCOMPARE(Settings{QString()}.GetRegisteredHost(Mac(4)).GetDeviceUid(), QString("device-4"));
		}

		void AStopLeavesNoDeviceWithAnotherConsole()
		{
			OneAccount(anna, "anna");
			{
				Settings settings{QString()};
				for(const uint8_t number : {2, 4, 6, 8})
				{
					settings.AddRegisteredHost(Console(number, anna, static_cast<char>('a' + number)));
					settings.ChangePairing(*settings.GetPairing(Mac(number), anna), [number](RegisteredHost &host) { host.SetDeviceUid(QString("device-%1").arg(number)); });
				}
			}
			{
				VersionBefore old;
				auto consoles = old.Consoles();
				consoles.removeFirst();
				old.SaveConsoles(consoles);
			}
			const auto start = Everything();
			const auto pin = [] {
				Settings settings{QString()};
				RegisteredHost host = settings.GetRegisteredHost(Mac(6));
				host.SetConsolePin(host, "1234");
				settings.AddRegisteredHost(host);
			};
			int writes = 0;
			for(bool stopped = true; stopped; writes++)
			{
				Restore(start);
				stopped = StopsAfter(writes, pin);
				const Settings settings{QString()};
				QCOMPARE(settings.GetRegisteredHosts().size(), 3);
				for(const RegisteredHost &host : settings.GetRegisteredHosts())
				{
					const QString number = QString::number(host.GetServerMAC().GetMAC()[5]);
					QVERIFY2(host.GetDeviceUid().isEmpty() || host.GetDeviceUid() == "device-" + number,
						qPrintable(QString("%1 has %2 after %3 writes").arg(number, host.GetDeviceUid()).arg(writes)));
				}
			}
			QVERIFY(writes > 5);
		}

		// What a released version registers takes the place of a pairing that doesn't say whose it is
		void APairingWithoutAnAccountIsTheOneInUse()
		{
			TwoAccounts();
			{
				VersionBefore file;
				SavedPairings pairings;
				pairings.registered[Mac(1)] = Console(1, 0, 'o');
				pairings.others.append(Console(1, ben, 'c'));
				pairings.Save(file.settings, true, 0);
				// As it was saved while nobody was in use
				const QString zero = "settings/account_hosts/" + Mac(1).ToString() + "-0", own = "settings/account_hosts/" + Mac(1).ToString() + '-' + QString::number(anna);
				QVERIFY(file.settings.contains(own));
				file.settings.remove(own);
				{
					QSettings nobody(folder->filePath("nobody.ini"), QSettings::IniFormat);
					pairings.Save(nobody, true, 0);
					file.settings.setValue(zero, nobody.value(zero));
					QVERIFY(nobody.contains(zero));
				}
				file.SaveConsoles({Console(1, 0, 'n')});
			}
			QCOMPARE(Pairings(Settings{QString()}), QString("1c:ben 1n:anna"));
		}

		// What a released version registered or deleted is only in its rows until this one has saved it
		void BeingStoppedWhileTakingOverLosesNothingOfIt()
		{
			TwoAccounts();
			{
				VersionBefore old;
				auto consoles = old.Consoles();
				consoles[0] = Console(1, 0, 'n');
				consoles.removeAt(1);
				consoles.append(Console(9, 0, 'm'));
				old.SaveConsoles(consoles);
			}
			const auto start = Everything();
			for(int stops = 0, stopped = true; stopped; stops++)
			{
				Restore(start);
				stopped = StopsAfter(stops, [&] { Settings settings{QString()}; });
				QVERIFY2(Pairings(Settings{QString()}) == "1c:ben 1n:anna 3d:ben 9m:anna", qPrintable(QString("%1: %2").arg(stops).arg(Pairings(Settings{QString()}))));
			}
		}

		void NoMarkStaysWithOneAccount()
		{
			OneAccount(anna, "anna");
			{
				Settings settings{QString()};
				settings.AddRegisteredHost(Console(1, anna, 'a'));
			}
			VersionBefore().settings.setValue("settings/account_hosts/writing", true);
			QCOMPARE(Pairings(Settings{QString()}), QString("1a:anna"));
			QVERIFY(VersionBefore().settings.allKeys().filter("account_hosts").isEmpty());
		}

		void ASignInWithoutAnIdCanBeSignedOut()
		{
			for(const QString &id : {QString(), QString("garbage")})
			{
				{
					VersionBefore old;
					old.SignIn(anna, "anna");
					old.settings.setValue("settings/psn_account_id", id);
				}
				Settings settings{QString()};
				QCOMPARE(settings.Accounts().InUse(), 0u);
				QCOMPARE(settings.GetPsnRefreshToken(), QString("anna-refresh"));
				// Renewed as ever
				SavedAccount account = *settings.Accounts().Find(0);
				account.refresh_token = "anna-renewed";
				QVERIFY(settings.SaveAccount(account));
				QCOMPARE(Settings{QString()}.GetPsnRefreshToken(), QString("anna-renewed"));
				QCOMPARE(VersionBefore().Value("psn_account_id"), id);
				settings.RemoveAccount(0);
				QVERIFY(Secrets("anna").isEmpty());
			}
		}

		void ALateSaveDoesNotBringAnAccountBack()
		{
			TwoAccounts();
			Settings settings{QString()};
			settings.RemoveAccount(ben);
			QVERIFY(!settings.SaveAccount(Account(ben, "ben")));
			QVERIFY(!settings.Accounts().Holds(ben));
		}

		// Several copies of the app

		void AnotherCopyChangesTheAccount()
		{
			TwoAccounts();
			Settings open{QString()};
			QSignalSpy changed(&open, &Settings::AccountInUseChanged);
			RunOther("--switch");
			SavedAccount renewed = Account(anna, "anna");
			renewed.refresh_token = "anna-newest";
			QVERIFY(open.SaveAccount(renewed));
			// This one goes on with the account it had, and the next start has the one that was chosen
			QCOMPARE(open.Accounts().InUse(), anna);
			QCOMPARE(open.GetPsnRefreshToken(), QString("anna-newest"));
			QCOMPARE(KeyOf(open.GetRegisteredHost(Mac(1))), 'a');
			QVERIFY(changed.isEmpty());
			Settings next{QString()};
			QCOMPARE(next.Accounts().InUse(), ben);
			QCOMPARE(next.Accounts().Find(ben), std::optional(Account(ben, "ben")));
			QCOMPARE(next.Accounts().Find(anna), std::optional(renewed));
			QCOMPARE(Pairings(next), both_paired);
		}

		void AnotherCopySignsTheAccountOut()
		{
			TwoAccounts();
			Settings open{QString()};
			QSignalSpy changed(&open, &Settings::AccountInUseChanged);
			RunOther("--sign-out");
			open.AddRegisteredHost(Console(3, ben, 'd'));
			QCOMPARE(open.Accounts().InUse(), ben);
			QCOMPARE(changed.size(), 1);
			QCOMPARE(KeyOf(open.GetRegisteredHost(Mac(1))), 'c');
		}

		void AnotherCopySignsInAndRegisters()
		{
			OneAccount(anna, "anna");
			Settings{QString()}.AddRegisteredHost(Console(1, 0, 'a'));
			Settings open{QString()};
			RunOther("--sign-in");
			// A stream saw the console at its address
			open.AddRegisteredHost(Console(1, 0, 'a'));
			QCOMPARE(Pairings(Settings{QString()}), QString("1a:anna 1c:ben"));
		}

		void ACopyKeepsTheAccountThatTookAnothersPlace()
		{
			TwoAccounts();
			Settings open{QString()};
			open.RemoveAccount(anna);
			RunOther("--cleo");
			open.AddRegisteredHost(Console(5, ben, 'x'));
			QCOMPARE(open.Accounts().InUse(), ben);
			QCOMPARE(Settings{QString()}.Accounts().InUse(), cleo);
		}

		void TheAccountUsedHereComesBeforeTheFirst()
		{
			TwoAccounts();
			Settings settings{QString()};
			settings.AddAccount(Account(cleo, "cleo"));
			settings.UseAccountHere(cleo);
			settings.RemoveAccount(anna);
			QCOMPARE(settings.Accounts().InUse(), cleo);
			QCOMPARE(settings.Accounts().InFile(), cleo);
		}

		void ARefusalIsAboutTheSignInItWasAskedWith()
		{
			for(const bool several : {true, false})
			{
				VersionBefore().settings.clear();
				if(several)
					TwoAccounts();
				else
					OneAccount(anna, "anna");
				Settings open{QString()};
				RunOther("--renew");
				QVERIFY(!open.HasSignIn(anna, "anna-refresh"));
				QVERIFY(!open.ExpireAccount(anna, "anna-refresh"));
				QCOMPARE(open.GetPsnRefreshToken(), QString("anna-renewed"));
				QCOMPARE(Settings{QString()}.GetPsnRefreshToken(), QString("anna-renewed"));
				QVERIFY(open.ExpireAccount(anna, "anna-renewed"));
				// Alone it is signed out
				QCOMPARE(open.Accounts().Holds(anna), several);
			}
		}

		void ASightingDoesNotUndoWhatAnotherCopyDid()
		{
			TwoAccounts();
			Settings open{QString()};
			const auto first = open.GetPairing(Mac(1), anna), second = open.GetPairing(Mac(2), anna);
			RunOther("--register");
			RunOther("--delete");
			const auto see = [](RegisteredHost &host) { host.SetDeviceUid("seen"); };
			QVERIFY(!open.ChangePairing(*first, see));
			QVERIFY(!open.ChangePairing(*second, see));
			QCOMPARE(Pairings(Settings{QString()}), QString("1c:ben 1n:anna 3d:ben"));
			QVERIFY(open.ChangePairing(*open.GetPairing(Mac(1), anna), see));
			QCOMPARE(Settings{QString()}.GetPairing(Mac(1), anna)->GetDeviceUid(), QString("seen"));
		}

		void ACopyWaitsForAnotherThatIsWriting()
		{
			for(const bool starts : {true, false})
			{
				VersionBefore().settings.clear();
				TwoAccounts();
				std::optional<Settings> open;
				if(!starts)
					open.emplace(QString());
				QProcess other;
				other.start(QCoreApplication::applicationFilePath(), {"--slow", folder->path()});
				QVERIFY(other.waitForReadyRead());
				if(starts)
					open.emplace(QString());
				QCOMPARE(open->IsConsoleKnown(Mac(20)), starts);
				open->AddRegisteredHost(Console(10, anna));
				QVERIFY(other.state() == QProcess::NotRunning || other.waitForFinished());
				QCOMPARE(Pairings(Settings{QString()}), QString("10k:anna 1a:anna 1c:ben 20k:anna 2b:anna 3d:ben"));
			}
		}

		void ACopyThatHangsIsWaitedForOnce()
		{
			TwoAccounts();
			Settings open{QString()};
			QProcess other;
			other.start(QCoreApplication::applicationFilePath(), {"--hang", folder->path()});
			QVERIFY(other.waitForReadyRead());
			QElapsedTimer timer;
			timer.start();
			open.AddRegisteredHost(Console(5, anna));
			QVERIFY(timer.restart() >= 900);
			for(uint8_t i = 6; i < 10; i++)
				open.AddRegisteredHost(Console(i, anna));
			QVERIFY(timer.elapsed() < 900);
			other.kill();
			QVERIFY(other.waitForFinished());
			// Had again, so the next one that is busy is waited for
			open.AddRegisteredHost(Console(10, anna));
			QProcess slow;
			slow.start(QCoreApplication::applicationFilePath(), {"--slow", folder->path()});
			QVERIFY(slow.waitForReadyRead());
			open.AddRegisteredHost(Console(11, anna));
			QVERIFY(open.IsConsoleKnown(Mac(20)));
			QVERIFY(slow.state() == QProcess::NotRunning || slow.waitForFinished());
		}

		void CopiesThatSaveAtOnceLoseNothing()
		{
			OneAccount(anna, "anna");
			Settings{QString()}.AddRegisteredHost(Console(1, anna));
			QList<QProcess *> others;
			const auto end = qScopeGuard([&] { qDeleteAll(others); });
			for(const int first : {20, 30, 40})
			{
				others.append(new QProcess);
				others.last()->start(QCoreApplication::applicationFilePath(), {QString("--%1").arg(first), folder->path()});
			}
			Settings settings{QString()};
			for(int i = 0; i < 5; i++)
				settings.AddRegisteredHost(Console(static_cast<uint8_t>(10 + i), anna));
			for(QProcess *other : others)
				QVERIFY(other->state() == QProcess::NotRunning || other->waitForFinished());
			QCOMPARE(Settings{QString()}.GetRegisteredHosts().size(), 21);
		}

		// Changes in any order

		void AnyOrderOfChangesLosesNothing_data()
		{
			QTest::addColumn<bool>("with_main");
			QTest::addColumn<bool>("stops");
			QTest::addColumn<int>("copies");
			QTest::newRow("one copy") << false << false << 1;
			QTest::newRow("stopped") << false << true << 1;
			QTest::newRow("main between") << true << false << 1;
			QTest::newRow("main between, stopped") << true << true << 1;
			QTest::newRow("two copies") << false << false << 2;
			QTest::newRow("two copies, stopped") << false << true << 2;
		}

		void AnyOrderOfChangesLosesNothing()
		{
			QFETCH(bool, with_main);
			QFETCH(bool, stops);
			QFETCH(int, copies);
			struct Pairing { int console; quint64 account; };
			struct State { QMap<quint64, QString> tokens; QMap<char, Pairing> pairings; };
			const auto read = [] {
				State state;
				Settings settings{QString()};
				for(const SavedAccount &account : settings.Accounts().All())
				{
					state.tokens[account.id] = account.refresh_token;
					for(const QString &value : {account.name + "-", account.token, account.refresh_token, account.device_id, account.app_token, account.app_refresh_token})
						if(value.size() > 1 && !value.startsWith(NameOf(account.id) + "-"))
							state.tokens[account.id] = "mixed with " + value;
				}
				for(const RegisteredHost &host : settings.GetAllPairings())
					state.pairings[KeyOf(host)] = {host.GetServerMAC().GetMAC()[5], host.GetAccountId()};
				return state;
			};
			const quint64 accounts[] = {anna, ben, cleo};
			for(int seed = 1; seed <= 2; seed++)
			{
				init();
				std::mt19937 random(seed);
				const auto pick = [&random](int count) { return static_cast<int>(random() % count); };
				std::vector<std::unique_ptr<QProcess>> running(copies);
				const auto start = [&](std::unique_ptr<QProcess> &copy) {
					copy = std::make_unique<QProcess>();
					copy->start(QCoreApplication::applicationFilePath(), {"--walk", folder->path()});
				};
				const auto close = [](std::unique_ptr<QProcess> &copy) {
					copy->closeWriteChannel();
					copy->waitForFinished();
				};
				std::ranges::for_each(running, start);
				State before;
				QStringList log;
				for(int step = 1; step <= 40; step++)
				{
					State wanted = before;
					const quint64 account = accounts[pick(3)];
					const int console = 1 + pick(3);
					const char key = static_cast<char>('0' + step);
					const QString number = QString::number(step);
					bool stopped = false, registered = false;
					const auto drop = [&wanted](const std::function<bool(const Pairing &)> &which) {
						wanted.pairings.removeIf([&](auto pairing) { return which(pairing.value()); });
					};
					if(with_main && !pick(3))
					{
						std::ranges::for_each(running, close);
						VersionBefore main;
						const quint64 now = SavedAccounts::IdOf(main.Value("psn_account_id"));
						// It keeps the last of each
						QMap<HostMAC, RegisteredHost> each;
						for(const RegisteredHost &host : main.Consoles())
							each[host.GetServerMAC()] = host;
						auto consoles = each.values();
						const auto row = std::ranges::find_if(consoles, [&](const RegisteredHost &host) { return host.GetServerMAC() == Mac(static_cast<uint8_t>(console)); });
						const int what = pick(4);
						if(what == 0)
						{
							main.SignIn(account, NameOf(account));
							main.settings.setValue("settings/psn_refresh_token", NameOf(account) + "-refresh" + number);
							wanted.tokens.remove(now);
							wanted.tokens[account] = NameOf(account) + "-refresh" + number;
						}
						else if(what == 1)
						{
							main.SignOut();
							wanted.tokens.remove(now);
						}
						else if(what == 2)
						{
							registered = true;
							const RegisteredHost host = Console(static_cast<uint8_t>(console), 0, key);
							if(row == consoles.end())
								consoles.append(host);
							else
							{
								// It knows one pairing of each console, which this replaces where it is the same account's
								const char old = KeyOf(*row);
								if(wanted.tokens.size() < 2 || wanted.pairings.value(old).account == now)
									wanted.pairings.remove(old);
								*row = host;
							}
							drop([&](const Pairing &pairing) { return pairing.console == console && pairing.account == now; });
							std::ranges::sort(consoles, {}, [](const RegisteredHost &one) { return one.GetServerMAC().GetValue(); });
							main.SaveConsoles(consoles);
							wanted.pairings[key] = {console, now};
						}
						else if(row != consoles.end())
						{
							consoles.erase(row);
							main.SaveConsoles(consoles);
							drop([&](const Pairing &pairing) { return pairing.console == console; });
						}
						main.settings.sync();
						log.append(QString("main %1 %2 %3 %4").arg(what).arg(NameOf(account)).arg(console).arg(key));
						std::ranges::for_each(running, start);
					}
					else
					{
						static const char *const changes[] = {"sign-in", "renew", "use", "use-here", "sign-out", "register", "register", "see", "delete", "start"};
						const QString what = changes[pick(std::size(changes))];
						const bool held = wanted.tokens.contains(account);
						if(what == "register" && !held)
							continue;
						if(what == "sign-in" || (what == "renew" && held))
							wanted.tokens[account] = NameOf(account) + "-refresh" + number;
						else if(what == "sign-out")
							wanted.tokens.remove(account);
						else if(what == "register" && held)
						{
							registered = true;
							drop([&](const Pairing &pairing) { return pairing.console == console && (pairing.account == account || !pairing.account); });
							wanted.pairings[key] = {console, account};
						}
						else if(what == "delete")
							drop([&](const Pairing &pairing) { return pairing.console == console; });
						auto &copy = running[pick(copies)];
						const int writes = stops && !pick(3) ? pick(40) : -1;
						const QString line = QString("%1 %2 %3 %4 %5").arg(writes).arg(what).arg(account).arg(console).arg(what == "register" ? static_cast<int>(key) : step);
						log.append(line);
						copy->write(line.toUtf8() + "\n");
						while(!copy->canReadLine() && copy->waitForReadyRead()) {}
						const QString said_back = QString::fromUtf8(copy->readLine());
						const QStringList answer = said_back.trimmed().split(' ');
						stopped = said_back.isEmpty();
						if(stopped)
						{
							copy->waitForFinished();
							QCOMPARE(copy->exitCode(), 9);
							start(copy);
						}
						else if(answer[0] != "0")
							QVERIFY2(answer.size() < 2 || answer[1].startsWith(NameOf(answer[0].toULongLong()) + "-"), qPrintable(log.join('\n')));
					}

					// As the next start has it, with the file left as it is
					const QString file = VersionBefore().settings.fileName();
					QTemporaryDir look;
					QVERIFY(QDir(look.path()).mkpath("ChiakiAccountsTest"));
					QFile::copy(file, look.filePath("ChiakiAccountsTest/Test.ini"));
					QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, look.path());
					const State seen = read();
					QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder->path());

					const auto said = [&](const QString &wrong) { return QString("seed %1: %2 after\n%3").arg(seed).arg(wrong, log.join('\n')).toUtf8(); };
					for(const quint64 id : accounts)
					{
						const QString is = seen.tokens.value(id);
						QVERIFY2(is == wanted.tokens.value(id) || (stopped && is == before.tokens.value(id)), said(QString("%1 has '%2'").arg(NameOf(id), is)));
					}
					for(char each = '0'; each <= '0' + step; each++)
					{
						const bool is = seen.pairings.contains(each), was = before.pairings.contains(each), should = wanted.pairings.contains(each);
						const Pairing expected = should ? wanted.pairings[each] : before.pairings.value(each);
						if(is)
							QVERIFY2(!expected.account || !seen.pairings[each].account || wanted.tokens.size() < 2 || expected.account == seen.pairings[each].account,
								said(QString("key %1 is %2's").arg(each).arg(NameOf(seen.pairings[each].account))));
						if(is == should || (stopped && is == was))
							continue;
						// With one account a console has one pairing, and main replaces that of somebody who left
						if(registered && expected.console == console && (is ? !wanted.tokens.contains(expected.account) : wanted.tokens.size() < 2))
							continue;
						QFAIL(said(QString("key %1 is %2").arg(each).arg(is ? "back" : "lost")));
					}
					before = seen;
				}
				std::ranges::for_each(running, close);
			}
		}

		// Export and import

		void AnExportHasNoOtherSignIn()
		{
			TwoAccounts();
			const QString path = folder->filePath("export.ini");
			Settings settings{QString()};
			settings.SetAccountPicture(anna, "https://example.com/anna.png");
			QVERIFY(settings.ExportSettings(path));
			QFile file(path);
			QVERIFY(file.open(QIODevice::ReadOnly));
			const QByteArray text = file.readAll();
			QVERIFY(text.contains("anna-refresh"));
			for(const char *secret : {"ben-refresh", "ben-token", "ben-app", "ben-device", "anna-app", "anna-device", "psn_accounts", "psn_account_info", "example.com"})
				QVERIFY2(!text.contains(secret), secret);
			// The consoles' keys always were in it
			QVERIFY(text.contains("account_hosts"));
		}

		void AnExportHasTheAccountThatIsSeenHere()
		{
			TwoAccounts();
			const QString path = folder->filePath("export.ini");
			Settings settings{QString()};
			settings.UseAccountHere(ben);
			QVERIFY(settings.ExportSettings(path));
			QSettings file(path, QSettings::IniFormat);
			QCOMPARE(file.value("settings/psn_refresh_token").toString(), QString("ben-refresh"));
			QCOMPARE(file.value("settings/psn_account_id").toString(), SavedAccounts::Base64Of(ben));
			QCOMPARE(file.value("settings/psn_online_id").toString(), QString("ben"));
			QCOMPARE(file.value("registered_hosts/1/rp_key").toByteArray(), QByteArray(16, 'c'));
			QCOMPARE(VersionBefore().Value("psn_refresh_token"), QString("anna-refresh"));
		}

		void AnImportLeavesTheAccountsThatAreHere()
		{
			const QString path = folder->filePath("export.ini");
			{
				OneAccount(cleo, "cleo");
				Settings settings{QString()};
				settings.AddRegisteredHost(Console(9, 0, 'z'));
				QVERIFY(settings.ExportSettings(path));
				settings.RemoveRegisteredHost(Mac(9));
				settings.RemoveAccount(cleo);
			}
			TwoAccounts();
			{
				Settings settings{QString()};
				QVERIFY(settings.ImportSettings(path));
			}
			Settings settings{QString()};
			QCOMPARE(settings.Accounts().InUse(), cleo);
			QCOMPARE(settings.Accounts().All().size(), 3);
			QCOMPARE(settings.Accounts().Find(anna), std::optional(Account(anna, "anna")));
			QCOMPARE(settings.Accounts().Find(ben), std::optional(Account(ben, "ben")));
			QCOMPARE(settings.GetRegisteredHosts().size(), 1);
			settings.UseAccount(anna);
			// It was Cleo's console
			QVERIFY(settings.GetRegisteredHosts().isEmpty());
			QCOMPARE(settings.OtherAccountOf(Mac(9)), cleo);
		}

		void WithOneAccountAnImportReplacesItAsEver()
		{
			const QString path = folder->filePath("export.ini");
			{
				OneAccount(cleo, "cleo");
				QVERIFY(Settings{QString()}.ExportSettings(path));
			}
			OneAccount(anna, "anna");
			QVERIFY(Settings{QString()}.ImportSettings(path));
			Settings settings{QString()};
			QCOMPARE(Ids(settings), QList<quint64>{cleo});
			QCOMPARE(settings.GetPsnRefreshToken(), QString("cleo-refresh"));
			QVERIFY(settings.GetPsnAppRefreshToken().isEmpty());
		}

		void AnExportOfTheVersionBeforeBringsNoOtherAccount()
		{
			// It copies every key there is
			TwoAccounts();
			const QString path = folder->filePath("export.ini");
			{
				VersionBefore old;
				QSettings file(path, QSettings::IniFormat);
				for(const QString &key : old.settings.allKeys())
					file.setValue(key, old.settings.value(key));
				file.setValue("settings/this_profile", "");
				old.settings.clear();
			}
			QVERIFY(Settings{QString()}.ImportSettings(path));
			Settings settings{QString()};
			QCOMPARE(Ids(settings), QList<quint64>{anna});
			QVERIFY(Secrets("ben").isEmpty());
		}

		void AnImportWithoutASignInLeavesTheOneInUse()
		{
			const QString path = folder->filePath("export.ini");
			QVERIFY(Settings{QString()}.ExportSettings(path));
			TwoAccounts();
			Settings{QString()}.UseAccount(ben);
			QVERIFY(Settings{QString()}.ImportSettings(path));
			Settings settings{QString()};
			QCOMPARE(settings.Accounts().InUse(), ben);
			QCOMPARE(Ids(settings), (QList<quint64>{anna, ben}));
		}

		void EachProfileHasItsOwnAccounts()
		{
			TwoAccounts();
			Settings other("Other");
			QVERIFY(other.Accounts().All().isEmpty());
			other.SignedIn(Account(cleo, "cleo"));
			QCOMPARE(Ids(Settings{QString()}), (QList<quint64>{anna, ben}));
		}

		// What the core saves

		void OnlyWhatTheCoreChangedIsTaken()
		{
			const SavedAccount base = Account(anna, "anna");
			SavedAccount renewed = base, saved = base;
			renewed.token = "web token";
			renewed.refresh_token = "web refresh";
			saved.app_token = "core app";
			const SavedAccount merged = MergedSignIn(base, saved, renewed);
			QCOMPARE(merged.refresh_token, QString("web refresh"));
			QCOMPARE(merged.token, QString("web token"));
			QCOMPARE(merged.app_token, QString("core app"));
			QCOMPARE(MergedSignIn({}, base, {.id = anna}), base);

			// The core renewed only the access token, and somebody else the whole sign-in and the device
			SavedAccount newer = base, access = base;
			newer.refresh_token = "newest";
			newer.token = "newest token";
			newer.device_id = "newest device";
			access.token = "core token";
			QCOMPARE(MergedSignIn(base, access, newer), newer);
			QCOMPARE(MergedSignIn(base, access, base).token, QString("core token"));
		}
};

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	QSettings::setDefaultFormat(QSettings::IniFormat);
	QCoreApplication::setOrganizationName("ChiakiAccountsTest");
	QCoreApplication::setApplicationName("Test");
	if(const QStringList args = app.arguments(); args.size() == 3 && args[1].startsWith("--"))
		return OtherCopy(args);
	SavedAccountsTest test;
	return QTest::qExec(&test, argc, argv);
}

#include "savedaccounts_test.moc"
