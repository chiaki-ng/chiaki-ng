// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "corestores.h"

#include <libchiaking/platform/stock_providers.hpp>

#include <QTemporaryDir>
#include <QTest>

using libchiaking::AccountId;
using libchiaking::consoles::ConsoleName;
using libchiaking::consoles::Firmware;
using libchiaking::consoles::HardwareId;
using libchiaking::consoles::SavedConsole;
using libchiaking::consoles::SavedPairing;

namespace
{
	const QByteArray mac = QByteArray::fromHex("aabbccddeeff");
	const QByteArray regist_key = QByteArray("0123abcd\0\0\0\0\0\0\0\0", 16);
	const QByteArray rp_key = QByteArray::fromHex("00112233445566778899aabbccddeeff");
	constexpr quint64 default_account = 0x1122334455667788;
	constexpr quint64 placeholder_account = 0x99;

	class FakeRecords final : public CoreRecords
	{
		public:
			QList<StoredConsole> consoles;
			QList<StoredHomeUser> home_users;
			std::optional<StoredSignIn> sign_in;

			QList<StoredConsole> LoadConsoles() override { return consoles; }
			void SaveConsole(const StoredConsole &console) override
			{
				RemovePairing(console.mac, console.account);
				consoles.append(console);
			}
			void RemovePairing(const QByteArray &mac, quint64 account) override
			{
				consoles.removeIf([&](const StoredConsole &c) { return c.mac == mac && (c.account ? c.account : default_account) == (account ? account : default_account); });
			}
			void RemoveConsole(const QByteArray &mac) override
			{
				consoles.removeIf([&](const StoredConsole &c) { return c.mac == mac; });
			}
			QList<StoredSignIn> LoadSignIns() override { return sign_in ? QList{*sign_in} : QList<StoredSignIn>(); }
			void SaveSignIn(const StoredSignIn &saved) override { sign_in = saved; }
			QList<StoredHomeUser> LoadHomeUsers() override { return home_users; }
			void SaveHomeUser(const StoredHomeUser &user) override { home_users.append(user); }
			void RemoveHomeUser(quint64 account) override
			{
				home_users.removeIf([&](const StoredHomeUser &u) { return u.account == account; });
			}
			quint64 DefaultAccount() override { return default_account; }
			quint64 PlaceholderAccount() override { return placeholder_account; }
	};

	StoredConsole StoredPS5()
	{
		StoredConsole stored;
		stored.mac = mac;
		stored.target = 1000100;
		stored.nickname = "Living room";
		stored.regist_key = regist_key;
		stored.rp_key = rp_key;
		stored.rp_key_type = 2;
		return stored;
	}
}

class CoreStoresTest : public QObject
{
	Q_OBJECT

	private slots:
		void LoadsAConsoleSavedByAnOlderVersion()
		{
			FakeRecords records;
			records.consoles.append(StoredPS5());
			CoreConsoleStore store(records);

			const auto saved = store.load_saved_consoles();

			QVERIFY(saved.has_value());
			QCOMPARE(saved->consoles.size(), 1u);
			QCOMPARE(saved->pairings.size(), 1u);
			QCOMPARE(saved->consoles[0].hardware_id.text(), HardwareId::parse("aa:bb:cc:dd:ee:ff")->text());
			QVERIFY(saved->consoles[0].firmware.generation() == libchiaking::consoles::Generation::ps5);
			QCOMPARE(saved->consoles[0].name.text(), std::string("Living room"));
			QVERIFY(saved->pairings[0].account == AccountId{default_account});
			QCOMPARE(saved->pairings[0].keys.key_type(), 2u);
			QVERIFY(std::ranges::equal(saved->pairings[0].keys.remote_play_key(),
				std::span(reinterpret_cast<const std::byte *>(rp_key.constData()), 16)));
		}

		void KeepsTheRecordedAccount()
		{
			FakeRecords records;
			StoredConsole stored = StoredPS5();
			stored.account = 42;
			records.consoles.append(stored);
			CoreConsoleStore store(records);

			QVERIFY(store.load_saved_consoles()->pairings[0].account == AccountId{42});
		}

		void MapsEveryTargetToItsFirmware_data()
		{
			QTest::addColumn<int>("target");
			QTest::addColumn<int>("family");
			QTest::newRow("ps4 8") << 800 << static_cast<int>(Firmware::Family::ps4_8);
			QTest::newRow("ps4 9") << 900 << static_cast<int>(Firmware::Family::ps4_9);
			QTest::newRow("ps4 10") << 1000 << static_cast<int>(Firmware::Family::ps4_10);
			QTest::newRow("ps4 unknown") << 0 << static_cast<int>(Firmware::Family::ps4_10);
			QTest::newRow("ps5 unknown") << 1000000 << static_cast<int>(Firmware::Family::ps5_1);
			QTest::newRow("ps5 1") << 1000100 << static_cast<int>(Firmware::Family::ps5_1);
		}

		void MapsEveryTargetToItsFirmware()
		{
			QFETCH(int, target);
			QFETCH(int, family);
			FakeRecords records;
			StoredConsole stored = StoredPS5();
			stored.target = target;
			records.consoles.append(stored);
			CoreConsoleStore store(records);

			QCOMPARE(static_cast<int>(store.load_saved_consoles()->consoles[0].firmware.family()), family);
		}

		void SkipsARowWithBrokenKeys()
		{
			FakeRecords records;
			StoredConsole stored = StoredPS5();
			stored.rp_key.chop(1);
			records.consoles.append(stored);
			CoreConsoleStore store(records);

			QVERIFY(store.load_saved_consoles()->consoles.empty());
		}

		void FallsBackToTheGenerationNameForAnUnusableNickname()
		{
			FakeRecords records;
			StoredConsole stored = StoredPS5();
			stored.nickname = QString();
			records.consoles.append(stored);
			CoreConsoleStore store(records);

			QCOMPARE(store.load_saved_consoles()->consoles[0].name.text(), std::string("PS5"));
		}

		void DropsAnAddressThatConsoleCannotUse()
		{
			FakeRecords records;
			StoredConsole stored = StoredPS5();
			stored.target = 1000;
			stored.address = "fe80::1";
			records.consoles.append(stored);
			CoreConsoleStore store(records);

			QVERIFY(!store.load_saved_consoles()->consoles[0].last_address.has_value());
		}

		void WritesARowOnlyOnceBothHalvesArrive()
		{
			FakeRecords records;
			CoreConsoleStore store(records);
			const HardwareId id = *HardwareId::parse("aa:bb:cc:dd:ee:ff");
			const auto bytes = [](const QByteArray &b) { return std::span<const std::byte, 16>(reinterpret_cast<const std::byte *>(b.constData()), 16); };

			QVERIFY(store.save(SavedConsole{id, Firmware{Firmware::Family::ps5_1}, *ConsoleName::create("Den", ConsoleName::Source::pairing)}).has_value());
			QVERIFY(records.consoles.isEmpty());

			QVERIFY(store.save(SavedPairing{AccountId{7}, id, *libchiaking::consoles::PairingKeys::create(bytes(regist_key), bytes(rp_key), 2)}).has_value());
			QCOMPARE(records.consoles.size(), 1);
			const StoredConsole &row = records.consoles[0];
			QCOMPARE(row.mac, mac);
			QCOMPARE(row.target, 1000100);
			QCOMPARE(row.nickname, QString("Den"));
			QCOMPARE(row.regist_key, regist_key);
			QCOMPARE(row.rp_key, rp_key);
			QCOMPARE(row.rp_key_type, 2u);
			QCOMPARE(row.account, 7u);
			QVERIFY(row.new_pairing);
		}

		void ARenameKeepsThePairing()
		{
			FakeRecords records;
			records.consoles.append(StoredPS5());
			CoreConsoleStore store(records);
			auto saved = store.load_saved_consoles();
			SavedConsole renamed = saved->consoles[0];
			renamed.name = *ConsoleName::create("Bedroom", ConsoleName::Source::renamed);

			QVERIFY(store.save(renamed).has_value());

			QCOMPARE(records.consoles.size(), 1);
			QCOMPARE(records.consoles[0].nickname, QString("Bedroom"));
			QVERIFY(!records.consoles[0].new_pairing);
			QCOMPARE(records.consoles[0].regist_key, regist_key);
			QVERIFY(records.consoles[0].renamed);

			// Loaded again, the chosen name still outranks the one the console gives itself
			CoreConsoleStore reloaded(records);
			auto again = reloaded.load_saved_consoles();
			QCOMPARE(again->consoles[0].name.source(), ConsoleName::Source::renamed);
			QVERIFY(!ConsoleName::create("PS5-123", ConsoleName::Source::discovered)->replaces(again->consoles[0].name));
		}

		void ThePlaceholderAccountIsNeverSaved()
		{
			FakeRecords records;
			records.consoles.append(StoredPS5());
			CoreConsoleStore store(records);
			auto saved = store.load_saved_consoles();
			SavedPairing pairing = saved->pairings[0].clone();
			pairing.account = AccountId{placeholder_account};

			QVERIFY(store.save(pairing).has_value());

			QCOMPARE(records.consoles[0].account, 0u);
		}

		void KeepsTheAddressAndDeviceAcrossASave()
		{
			FakeRecords records;
			StoredConsole stored = StoredPS5();
			stored.address = "192.168.1.20";
			stored.device_uid = QString(64, 'a');
			records.consoles.append(stored);
			CoreConsoleStore store(records);
			auto saved = store.load_saved_consoles();

			QCOMPARE(saved->consoles[0].last_address->text(), std::string("192.168.1.20"));
			QVERIFY(saved->pairings[0].device_uid.has_value());
			QVERIFY(store.save(saved->consoles[0]).has_value());

			QCOMPARE(records.consoles[0].address, QString("192.168.1.20"));
			QCOMPARE(records.consoles[0].device_uid, QString(64, 'a'));
		}

		void RemovesThePairingOfTheOwningAccountOnly()
		{
			FakeRecords records;
			records.consoles.append(StoredPS5());
			CoreConsoleStore store(records);
			const auto saved = store.load_saved_consoles();
			const HardwareId id = saved->consoles[0].hardware_id;

			QVERIFY(store.remove_pairing(AccountId{1}, id).has_value());
			QCOMPARE(records.consoles.size(), 1);

			QVERIFY(store.remove_pairing(AccountId{default_account}, id).has_value());
			QVERIFY(records.consoles.isEmpty());
		}

		void AConsoleIsPairedForSeveralAccounts()
		{
			FakeRecords records;
			StoredConsole mine = StoredPS5(), other = StoredPS5();
			other.account = 42;
			other.rp_key = QByteArray(16, 'o');
			records.consoles = {mine, other, other};
			CoreConsoleStore consoles(records);
			CoreCredentialStore credentials(records);
			CoreDatacenterStore datacenters;
			QTemporaryDir directory;
			libchiaking::platform::DefaultStorageProvider cached(directory.path().toStdString());
			auto opened = libchiaking::ChiakiNg::open({credentials, consoles, datacenters, nullptr, cached});
			QVERIFY(opened.has_value());
			const auto remembered = opened->consoles().remember_saved();
			QVERIFY(remembered.has_value());
			QCOMPARE(remembered->rejected, 0u);
			QCOMPARE(remembered->consoles.size(), 1u);
			QCOMPARE(remembered->consoles[0]->paired_accounts().size(), 2u);

			// A new name is saved without mixing up the keys
			records.consoles.removeLast();
			auto renamed = consoles.load_saved_consoles()->consoles[0];
			renamed.name = *ConsoleName::create("Bedroom", ConsoleName::Source::renamed);
			QVERIFY(consoles.save(renamed).has_value());
			QCOMPARE(records.consoles.size(), 2);
			for(const StoredConsole &stored : records.consoles)
			{
				QCOMPARE(stored.nickname, QString("Bedroom"));
				QCOMPARE(stored.rp_key, stored.account == 42 ? QByteArray(16, 'o') : rp_key);
			}

			QVERIFY(consoles.remove_pairing(AccountId{42}, renamed.hardware_id).has_value());
			QCOMPARE(records.consoles.size(), 1);
			QCOMPARE(records.consoles[0].account, default_account);
		}

		void HomeUsersRoundTrip()
		{
			FakeRecords records;
			CoreCredentialStore store(records);

			QVERIFY(store.save(libchiaking::users::SavedHomeUser{AccountId{9}, "someone"}).has_value());
			const auto users = store.load_home_users();

			QCOMPARE(users->size(), 1u);
			QVERIFY((*users)[0].account == AccountId{9});
			QCOMPARE((*users)[0].name, std::string("someone"));

			QVERIFY(store.remove(AccountId{9}).has_value());
			QVERIFY(store.load_home_users()->empty());
		}

		void AnAppSignInBecomesARemotePlayUser()
		{
			FakeRecords records;
			records.sign_in = StoredSignIn{42, "someone", "access", 4102444800000, "refresh", QString()};
			CoreCredentialStore store(records);
			CoreConsoleStore consoles(records);
			CoreDatacenterStore datacenters;
			QTemporaryDir directory;
			libchiaking::platform::DefaultStorageProvider cached(directory.path().toStdString());

			auto opened = libchiaking::ChiakiNg::open({store, consoles, datacenters, nullptr, cached});
			QVERIFY(opened.has_value());
			const auto users = opened->users().welcome_back();

			QVERIFY(users.has_value());
			QCOMPARE(users->rejected, 0u);
			QCOMPARE(users->users.size(), 1u);
			QVERIFY(users->users[0]->has_psn_account());
			QVERIFY(!users->users[0]->is_off_psn());
			QCOMPARE(users->users[0]->online_id(), std::string("someone"));
			// The core gives a sign-in without a device id one, which it saves straight away
			QVERIFY(records.sign_in.has_value());
			QCOMPARE(records.sign_in->token, QString("access"));
			QCOMPARE(records.sign_in->refresh_token, QString("refresh"));
			QCOMPARE(records.sign_in->token_expires_ms, 4102444800000);
			QVERIFY(!records.sign_in->device_id.isEmpty());
		}

		void AnExpiredAppTokenAloneIsNoAppAccess()
		{
			StoredSignIn sign_in;
			sign_in.app_token = "app";
			sign_in.app_token_expires_ms = QDateTime::currentMSecsSinceEpoch() - 1000;
			QVERIFY(!sign_in.HasAppAccess());
			sign_in.app_token_expires_ms += 60000;
			QVERIFY(sign_in.HasAppAccess());
			sign_in.app_token_expires_ms = 0;
			sign_in.app_refresh_token = "refresh";
			QVERIFY(sign_in.HasAppAccess());
		}

		void AppAccessOutlivesTheAppAndTheNpssoIsNotSaved()
		{
			using libchiaking::users::SavedSignIn;
			FakeRecords records;
			CoreCredentialStore store(records);
			SavedSignIn signed_in{AccountId{42}, "someone", libchiaking::users::Npsso{"the-npsso"}};
			const SavedSignIn::Time expires{std::chrono::milliseconds{4102444800123}};
			signed_in.store.emplace(libchiaking::users::AppToken{"app"}, expires);
			signed_in.store_refresh.emplace(libchiaking::users::AppRefreshToken{"app-refresh"});

			QVERIFY(store.save(signed_in).has_value());
			QVERIFY(records.sign_in->HasAppAccess());
			const auto users = store.load_saved_users();

			QCOMPARE(users->size(), 1u);
			const auto &loaded = users->front();
			QVERIFY(loaded.store && loaded.store->token.view() == "app");
			QVERIFY(loaded.store->expires_at == expires);
			QVERIFY(loaded.store_refresh && loaded.store_refresh->token.view() == "app-refresh");
			QVERIFY(loaded.npsso.view() != "the-npsso");
		}

		void ALibraryOpensOnTheseStores()
		{
			// The core has to accept what the stores hand back, not just compile against them
			FakeRecords records;
			records.consoles.append(StoredPS5());
			records.home_users.append({default_account, "chiaki-ng"});
			CoreConsoleStore consoles(records);
			CoreCredentialStore credentials(records);
			CoreDatacenterStore datacenters;
			QTemporaryDir directory;
			libchiaking::platform::DefaultStorageProvider cached(directory.path().toStdString());

			auto opened = libchiaking::ChiakiNg::open({credentials, consoles, datacenters, nullptr, cached});
			QVERIFY(opened.has_value());
			const auto users = opened->users().welcome_back();
			const auto remembered = opened->consoles().remember_saved();

			QVERIFY(users.has_value());
			QCOMPARE(users->rejected, 0u);
			QCOMPARE(users->users.size(), 1u);
			QVERIFY(remembered.has_value());
			QCOMPARE(remembered->rejected, 0u);
			QCOMPARE(remembered->consoles.size(), 1u);
			QVERIFY(remembered->consoles[0]->is_paired_with(*users->users[0]));
		}
};

QTEST_GUILESS_MAIN(CoreStoresTest)
#include "corestores_test.moc"
