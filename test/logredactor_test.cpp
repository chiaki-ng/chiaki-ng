// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "errorreport.h"
#include "loghistory.h"
#include "logredactor.h"

#include <QDir>
#include <QTemporaryDir>
#include <QtTest>

static const LogRedactor redactor(QByteArray(16, 7));

static QString Redact(const QString &line)
{
	return redactor.Redact(line);
}

// From the Swift app's LogRedactorTests, and this app's own lines
class LogRedactorTest : public QObject
{
	Q_OBJECT

	private:
		static void Hides(const QString &line, const QStringList &secrets)
		{
			const QString redacted = Redact(line);
			for(const QString &secret : secrets)
				QVERIFY2(!redacted.contains(secret, Qt::CaseInsensitive), qPrintable(redacted));
			QCOMPARE(Redact(redacted), redacted);
		}

		static void Keeps(const QString &line)
		{
			QCOMPARE(Redact(line), line);
		}

	private slots:
		void patternsAreValid()
		{
			QVERIFY(LogRedactor::PatternsValid());
		}

		void networkIdentifiersGetTheSameTags()
		{
			const QString line = "Local play: \"Living room PS5\" MAC 0011223344ff at 192.168.20.111:9295, discovery; "
				"public 203.0.113.9 link fe80::1c2b:3d4e:5f60:7a8b";
			Hides(line, {"Living room", "0011223344ff", "192.168.20.111", "203.0.113.9", "fe80::1c2b"});
			const QString redacted = Redact(line);
			for(const char *part : {"\"[console#", "[hex#", "[lan-ip#", "]:9295", "[ip#", "[ip6#"})
				QVERIFY2(redacted.contains(part), qPrintable(redacted));
			QCOMPARE(Redact("192.168.20.111"), Redact("192.168.20.111"));
			QVERIFY(Redact("192.168.20.111") != Redact("192.168.20.112"));
			QVERIFY(LogRedactor(QByteArray(16, 9)).Redact("10.0.0.2") != Redact("10.0.0.2"));
			QCOMPARE(redactor.Tag("ip", "192.168.20.111"), "[ip#a5faf4ce]");
		}

		void timesLoopbackAndShortValuesStay()
		{
			Keeps("1970-01-01T00:00:00.000Z [INFO] [Example.swift:42 connect()] bound 127.0.0.1:9295 and 0.0.0.0, "
				"stage=2 elapsed=1200 ms, id abcdef12…, seq 00:00:01");
			QVERIFY(Redact("pad aa:bb:cc:dd:ee:ff").startsWith("pad [mac#"));
		}

		void secretsTokensAndHomeFolders()
		{
			const QString jwt = "eyJhbGciOiJIUzI1NiJ9.eyJzdWIiOiIxMjM0NTY3ODkwIn0.SflKxwRJSMeKKF2QT4fwpMeJf36POk6yJV_adQssw5c";
			const QString redacted = Redact("Authorization: Bearer " + jwt + " npsso=abcDEF123 \"refresh_token\": \"zzz\" {\"name\": \"ok\"} "
				"folder /Users/player/Library/Logs/chiaki-ng account 1234567890123456789 "
				"session 9b2c4d6e-1f3a-4b5c-8d7e-0f1a2b3c4d5e blob QUJDREVGR0hJSktMTU5PUFFSU1RVVldYWVowMTIzNDU2Nzg5YWJjZGVm");
			for(const char *part : {"Bearer [redacted]", "npsso=[redacted]", "\"refresh_token\": \"[redacted]\"", "{\"name\": \"ok\"}",
				"folder /Users/[user]/Library/Logs/chiaki-ng", "account [id#", "session [uuid#", "blob [blob#"})
				QVERIFY2(redacted.contains(part), qPrintable(redacted));
			QVERIFY(!redacted.contains("eyJ"));
			QVERIFY(!redacted.contains("QUJDREVG"));
			QCOMPARE(Redact("got " + jwt + " back"), "got [token] back");
			QVERIFY(Redact("https://auth.api.sonyentertainmentnetwork.com/2.0/oauth/authorize?code=abc&x=1").contains("code=[redacted]&x=1"));
			Keeps("/Applications/chiaki-ng.app/Contents/Frameworks/libchiaki-native-core-component.dylib");
			QCOMPARE(Redact("/home/player/.local C:\\Users\\player\\AppData"), "/home/[user]/.local C:\\Users\\[user]\\AppData");
		}

		void sessionDescriptionsKeepPortsAndTypes()
		{
			// Escaped line ends, as in a logged JSON text
			const QString sdp = QString("{\"sdp\": \"v=0|o=- 4611 2 IN IP4 127.0.0.1|c=IN IP4 203.0.113.9|"
				"a=candidate:1 1 udp 2122260223 192.168.1.5 54321 typ host|"
				"a=candidate:2 1 UDP 1686052607 198.51.100.7 61000 typ srflx raddr 192.168.1.5 rport 54321|"
				"a=candidate:3 1 udp 41885439 2001:db8:5::17 3478 typ relay raddr 2001:db8:9:1::2 rport 61001|"
				"c=IN IP6 2001:DB8::AB|a=fingerprint:sha-256 AB:CD:EF:01:23:45:67:89:AB:CD:EF:01:23:45:67:89:"
				"AB:CD:EF:01:23:45:67:89:AB:CD:EF:01:23:45:67:89|a=mid:0|a=sctp-port:5000|\"}").replace("|", "\\r\\n");
			Hides(sdp, {"203.0.113.9", "192.168.1.5", "198.51.100.7", "2001:db8:5::17", "2001:db8:9:1::2", "DB8::AB"});
			const QString redacted = Redact(sdp);
			for(const char *part : {"c=IN IP4 [ip#", "c=IN IP6 [ip6#", "] 54321 typ host", "] 61000 typ srflx raddr [lan-ip#", "] rport 54321",
				"] 3478 typ relay raddr [ip6#", "] rport 61001", "IN IP4 127.0.0.1", "a=mid:0\\r\\na=sctp-port:5000",
				"a=fingerprint:sha-256 AB:CD:EF:01:23:45:67:89:AB:CD:EF:01:23:45:67:89:AB:CD"})
				QVERIFY2(redacted.contains(part), qPrintable(redacted));
		}

		void otherWaysToWriteAddresses()
		{
			QCOMPARE(Redact("peer ::ffff:203.0.113.9 and ::FFFF:192.168.1.5"), "peer " + Redact("203.0.113.9") + " and " + Redact("192.168.1.5"));
			QVERIFY(Redact("nat64 64:ff9b::198.51.100.7").startsWith("nat64 [ip6#"));
			Hides("nat64 64:ff9b::198.51.100.7", {"198.51"});
			Keeps("::ffff:127.0.0.1");
			const QString bracketed = Redact("selected [2001:db8::1]:5000 <-> 198.51.100.7:61000");
			QVERIFY(bracketed.startsWith("selected [[ip6#") && bracketed.contains("]]:5000 <-> [ip#") && bracketed.endsWith("]:61000"));
			QVERIFY(Redact("connected to 203.0.113.9.").endsWith("]."));
			Hides("connected to 203.0.113.9.", {"203.0.113.9"});
			Hides("via fe80::1c2b:3d4e:5f60:7a8b.", {"fe80"});
			Hides("turn:203.0.113.9:3478?transport=udp", {"203.0.113.9"});
			Hides("zone fe80::1%en0", {"fe80::1"});
		}

		void versionsTimesAndHexThatAreNoAddresses()
		{
			Keeps("2026-10-30T04:50:11.120047+00:00 version 1.2.3 build v10.2.3-rc1 partyVersion 4.0.1 "
				"at 12:34:56 or 12:34:56.789, 23:59:59. release 13.60.0 seq 00:00:01 "
				"frame 0x0070 ack 0x2470 type 0070 counter 4c47 offset 280 length 288 prefix 01 00 1c 01 81 1c "
				"std::move Foo::bar a=mid:0 a=msid:0 0 ratio 1.5.2 rtt 0.25 ms");
			Keeps("v 1.2.3.4.5");
			Keeps("[2026-12-18 10:11:12:000123] [I] Controller 0 opened: \"DualSense Wireless Controller\"");
		}

		void thisAppsOwnLines_data()
		{
			QTest::addColumn<QString>("line");
			QTest::addColumn<QString>("secret");
			QTest::newRow("regist key") << "Regist Key: 1a2b3c4d" << "1a2b3c4d";
			QTest::newRow("RP-RegistKey") << "RP-RegistKey: 1a2b3c4d" << "1a2b3c4d";
			QTest::newRow("regist_key") << "regist_key = 1a2b3c4d" << "1a2b3c4d";
			QTest::newRow("account") << "Account ID: AbCdEfGhIjk=" << "AbCdEfGhIjk";
			QTest::newRow("account json") << "{\"accountId\": 1234567}" << "1234567";
			QTest::newRow("npsso") << "NPSSO: shortvalue" << "shortvalue";
			QTest::newRow("online id") << "online id: player_one" << "player_one";
			QTest::newRow("duid") << "duid: 00ab" << "00ab";
			QTest::newRow("pin") << "login pin: 1234" << "1234";
			QTest::newRow("session") << "Session ID abcDEF+/12==" << "abcDEF";
			QTest::newRow("registration pin") << "PIN 12345678" << "12345678";
			QTest::newRow("plain MAC") << "mac 001122334455" << "001122334455";
			QTest::newRow("profile") << "Current Profile:  \"Den\"" << "Den";
			QTest::newRow("console name") << "console name: Den PS5" << "Den";
			QTest::newRow("nickname") << "Couldn't find PSN host with the requested nickname:  \"Den\"" << "Den";
			QTest::newRow("name json") << "{\"nickName\":\"Den\"}" << "Den";
			QTest::newRow("authorization code") << "authorization code: v3.Ab" << "v3.Ab";
			QTest::newRow("dump") << "    0  de ad be ef 01 02 03 04 41 42 43 44 45 46 47 48  ........ABCDEFGH" << "de ad";
			QTest::newRow("dump text") << "    0  de ad be ef 01 02 03 04 41 42 43 44 45 46 47 48  ........ABCDEFGH" << "ABCDEFGH";
		}

		void thisAppsOwnLines()
		{
			QFETCH(QString, line);
			QFETCH(QString, secret);
			Hides(line, {secret});
		}

		void pathsWithASpaceInTheName()
		{
			LogRedactor knowing(QByteArray(16, 7));
			knowing.AddHome("C:/Users/John Smith");
			QCOMPARE(knowing.Redact("Logging to file C:/Users/John Smith/AppData/Roaming/x.log"), "Logging to file C:/Users/[user]/AppData/Roaming/x.log");
			QCOMPARE(knowing.Redact("C:\\Users\\John Smith\\AppData"), "C:\\Users\\[user]\\AppData");
			QCOMPARE(knowing.Redact("\"C:\\\\Users\\\\John Smith\\\\AppData\""), "\"C:\\\\Users\\\\[user]\\\\AppData\"");
			QCOMPARE(knowing.Redact("file:///C:/Users/John%20Smith/x"), "file:///C:/Users/[user]/x");
			LogRedactor unusual(QByteArray(16, 7));
			unusual.AddHome("/data/people/anna");
			QCOMPARE(unusual.Redact("/data/people/anna/x /data/people/annabel"), "/data/people/[user]/x /data/people/annabel");
			// The home of root, as which packages are built in containers, has no name in it
			if(!QFileInfo(QFileInfo(QDir::homePath()).path()).isRoot())
				QCOMPARE(LogRedactor::Shared().Redact(QDir::homePath() + "/x"), QFileInfo(QDir::homePath()).path() + "/[user]/x");
		}

		void namesInAudioDevices_data()
		{
			QTest::addColumn<QString>("line");
			QTest::addColumn<QStringList>("secrets");
			QTest::addColumn<QString>("kept");
			QTest::newRow("possessive") << "Audio Device 'Anna Smith's AirPods Pro' opened with 2 channels @ 48000 Hz" << QStringList{"Anna", "Smith"} << " AirPods Pro' opened with 2 channels @ 48000 Hz";
			QTest::newRow("curly") << QString::fromUtf8("Microphone 'Anna\xe2\x80\x99s Microphone' opened for 1 channels") << QStringList{"Anna"} << " Microphone' opened for 1 channels";
			QTest::newRow("German") << "Failed to open Audio Output Device 'AirPods von Anna': No such device" << QStringList{"Anna"} << "Device 'AirPods [name#";
			QTest::newRow("unquoted") << "Could not open SDL Audio Device Annas DualSense for haptics output: busy" << QStringList{"Annas"} << " DualSense for haptics output: busy";
		}

		void namesInAudioDevices()
		{
			QFETCH(QString, line);
			QFETCH(QStringList, secrets);
			QFETCH(QString, kept);
			Hides(line, secrets);
			QVERIFY2(Redact(line).contains(kept), qPrintable(Redact(line)));
			Keeps("Haptics Audio Device 'Speakers (2- DualSense Wireless Controller)' opened with 4 channels @ 48000 Hz");
		}

		void jsonInsideOfAText()
		{
			Hides("body {\\\"refresh_token\\\":\\\"abc-def\\\",\\\"x\\\":1}", {"abc-def"});
			Hides("body {\\\"accountId\\\":1234567}", {"1234567"});
			Hides("{\"password\":\"ab\\\"cdef\"}", {"cdef"});
			// Cut off, as the core does with long answers
			Hides("{\"a\":1,\"refresh_token\":\"abc-d", {"abc-d"});
			Hides("redirect?x%3D1%26npsso%3DabcDEF123%26y", {"abcDEF123"});
			QVERIFY(Redact("body {\\\"accountId\\\":\\\"me-too\\\",\\\"rate\\\":60}").endsWith(",\\\"rate\\\":60}"));
		}

		void usefulTextStays()
		{
			for(const char *line : {"refresh_rate=59.94 refreshRate=120", "{\"refreshRate\": 120, \"session_state\": \"ready\"}", "session_state=ready",
				"session id mismatch between peers", "registered=true registered_hosts=2", "[2026-12-18 10:11:12:123] [I] x", "[2026-12-18 10:11:12.123] [I] x"})
				Keeps(line);
			Hides("session=abc refresh=def session_id=ghi sessionKey=jkl regist_key=mno", {"abc", "def", "ghi", "jkl", "mno"});
		}

		void fullAddressesAreHidden()
		{
			Hides("link 2001:db8:1:2:3:4:5:6 and 2001:db8::5", {"2001:db8"});
		}

		// The time that the app writes itself is no address
		void capturedLinesKeepTheirTime()
		{
			LogHistory::CaptureMessages();
			qWarning("a line from the app");
			const QString line = LogHistory::Shared().Lines().last();
			qInstallMessageHandler(nullptr);
			QVERIFY2(line.endsWith("] [W] a line from the app"), qPrintable(line));
			QCOMPARE(Redact(line), line);
		}

		void namesAreHiddenAsWords()
		{
			LogRedactor knowing(QByteArray(16, 7));
			knowing.AddKnownName("profile", "Ann");
			knowing.AddKnownName("profile", "PS5");
			const QString redacted = knowing.Redact("Ann announces chiaki-Ann.conf for a PS5");
			QVERIFY(redacted.startsWith("[profile#") && redacted.contains(" announces chiaki-[profile#") && redacted.endsWith("].conf for a PS5"));
		}

		void knownNamesAreHidden()
		{
			LogRedactor knowing(QByteArray(16, 7));
			knowing.AddKnown("console", "Den PS5");
			knowing.AddKnown("console", "PS5");
			const QString redacted = knowing.Redact("Waking den ps5, a PS5");
			QVERIFY(redacted.startsWith("Waking [console#"));
			// Too short to take out of every line
			QVERIFY(redacted.endsWith(", a PS5"));
		}

		void reportHoldsEveryLogWithoutSecrets()
		{
			QTemporaryDir folder;
			const auto write = [&](const QString &name, const QByteArray &text) {
				QFile file(folder.filePath(name));
				QVERIFY(file.open(QIODevice::WriteOnly));
				file.write(text);
			};
			write("chiaki_session_2026-01-02_00-00-00-000000.log", "second 203.0.113.9\n");
			write("chiaki_session_2026-01-01_00-00-00-000000.log", "first npsso=abc\n");
			write("other.log", "not ours\n");
			const QDateTime now(QDate(2026, 1, 3), QTime(1, 2, 3), QTimeZone::UTC);
			QStringList files = ErrorReport::LogFiles(folder.path());
			QCOMPARE(files.size(), 2);
			files.append(folder.filePath("gone.log"));
			const QString text = ErrorReport::Render({{"App", "2.0"}, {"Folder", "/home/player/x"}}, {"recent 10.0.0.2"}, files, now, redactor);
			QVERIFY(text.startsWith("chiaki-ng error report\nGenerated: 2026-01-03T01:02:03Z\nApp: 2.0\nFolder: /home/[user]/x\n"));
			QVERIFY(text.indexOf("first npsso=[redacted]") > 0 && text.indexOf("first") < text.indexOf("second [ip#"));
			QVERIFY(text.contains("recent [lan-ip#") && text.contains("===== gone.log =====\n(no file)\n"));
			QVERIFY(!text.contains("203.0.113.9") && !text.contains("npsso=abc") && !text.contains("not ours"));

			const QString path = ErrorReport::Save(text, folder.filePath("new/folder"), now);
			QCOMPARE(QFileInfo(path).fileName(), "chiaki-ng-error-report-2026-01-03_01-02-03.txt");
			QFile saved(path);
			QVERIFY(saved.open(QIODevice::ReadOnly));
			QCOMPARE(QString::fromUtf8(saved.readAll()), text);
			QVERIFY(ErrorReport::Save(text, folder.filePath("other.log/no"), now).isEmpty());
		}

		void longLogsKeepTheirEnd()
		{
			QTemporaryDir folder;
			const QString path = folder.filePath("chiaki_session_long.log");
			QFile file(path);
			QVERIFY(file.open(QIODevice::WriteOnly));
			for(int i = 0; i < 60000; i++)
				file.write("a line that fills the log with words, number " + QByteArray::number(i) + '\n');
			file.close();
			const QString text = ErrorReport::Render({}, {}, {path}, QDateTime::currentDateTime(), redactor);
			QVERIFY(text.contains("(only the end)\na line") && text.contains("number 59999") && !text.contains("number 5\n"));
		}

		void historyKeepsTheLastLines()
		{
			LogHistory history;
			quint64 total = 0;
			for(int i = 0; i < 3000; i++)
				history.Add(QString::number(i));
			QVERIFY(history.Lines().size() >= LogHistory::most_lines && history.Lines().size() <= LogHistory::most_lines + 200);
			QCOMPARE(history.Lines().last(), "2999");
			QCOMPARE(history.Since(2998, total), (QStringList{"2998", "2999"}));
			QCOMPARE(total, quint64(3000));
			QVERIFY(history.Since(3000, total).isEmpty());
		}
};

QTEST_GUILESS_MAIN(LogRedactorTest)

#include "logredactor_test.moc"
