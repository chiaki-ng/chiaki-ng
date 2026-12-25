// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "updatecheck.h"

#include <QJsonDocument>
#include <QSignalSpy>
#include <QTest>

class UpdateCheckTest : public QObject
{
	Q_OBJECT

	static QByteArray Releases()
	{
		// Newest first, as GitHub lists them
		return "["
			"{\"tag_name\": \"weekly-canary-release-0123abc\", \"prerelease\": true, \"draft\": false, \"html_url\": \"https://example/weekly\"},"
			"{\"tag_name\": \"v2.1.0\", \"prerelease\": false, \"draft\": true, \"html_url\": \"https://example/draft\"},"
			"{\"tag_name\": \"v2.0.0-rc1\", \"prerelease\": true, \"draft\": false, \"html_url\": \"https://example/rc1\"},"
			"{\"tag_name\": \"v2.0.0-beta\", \"prerelease\": true, \"draft\": false, \"html_url\": \"https://example/beta\"},"
			"{\"tag_name\": \"v1.10.1\", \"prerelease\": false, \"draft\": false, \"html_url\": \"https://example/1.10.1\"},"
			"{\"tag_name\": \"v1.10.0\", \"prerelease\": false, \"draft\": false, \"html_url\": \"https://example/1.10.0\"}"
			"]";
	}

	private slots:
		void versionsAreOrderedWithTagsBeforeTheRelease()
		{
			QVERIFY(UpdateCheck::CompareVersions("1.10.1", "v1.9.9") > 0);
			QVERIFY(UpdateCheck::CompareVersions("2.0.0-beta", "1.10.1") > 0);
			QVERIFY(UpdateCheck::CompareVersions("2.0.0-beta", "2.0.0") < 0);
			QVERIFY(UpdateCheck::CompareVersions("2.0.0-beta", "2.0.0-beta2") < 0);
			QVERIFY(UpdateCheck::CompareVersions("2.0.0-beta2", "2.0.0-rc1") < 0);
			QVERIFY(UpdateCheck::CompareVersions("2.0.0-rc1", "2.0.0") < 0);
			QCOMPARE(UpdateCheck::CompareVersions("v2.0.0-beta", "2.0.0-beta"), 0);
			QVERIFY(UpdateCheck::CompareVersions("1.10.0", "1.9.0") > 0);
		}

		void weeklyBuildsAndDraftsNeverCount()
		{
			const QJsonArray list = QJsonDocument::fromJson(Releases()).array();
			const auto releases = UpdateCheck::Newest(list, false);
			QVERIFY(releases);
			QCOMPARE(releases->version, QStringLiteral("1.10.1"));
			const auto betas = UpdateCheck::Newest(list, true);
			QVERIFY(betas);
			QCOMPARE(betas->version, QStringLiteral("2.0.0-rc1"));
			QCOMPARE(betas->url, QStringLiteral("https://example/rc1"));
		}

		void aBetaHearsOfTheNextOneOnlyWithBetas()
		{
			UpdateCheck check;
			check.Answer(Releases(), "2.0.0-beta", true);
			QCOMPARE(check.state(), QStringLiteral("available"));
			QCOMPARE(check.latestVersion(), QStringLiteral("2.0.0-rc1"));
			// Without betas, 1.10.1 is the newest release, which is older
			check.Answer(Releases(), "2.0.0-beta", false);
			QCOMPARE(check.state(), QStringLiteral("latest"));
			QCOMPARE(check.latestVersion(), QStringLiteral("2.0.0-beta"));
		}

		void anOldReleaseHearsOfANewOne()
		{
			UpdateCheck check;
			QSignalSpy changed(&check, &UpdateCheck::changed);
			check.Answer(Releases(), "1.10.0", false);
			QCOMPARE(check.state(), QStringLiteral("available"));
			QCOMPARE(check.latestVersion(), QStringLiteral("1.10.1"));
			QCOMPARE(check.releaseUrl(), QStringLiteral("https://example/1.10.1"));
			QCOMPARE(changed.size(), 1);
			check.Answer(Releases(), "1.10.1", false);
			QCOMPARE(check.state(), QStringLiteral("latest"));
		}

		void otherTagFormsCompareAndAnUnknownVersionIsNeverTold()
		{
			QVERIFY(UpdateCheck::CompareVersions("2.0.0-beta.1", "2.0.0-beta.2") < 0);
			QVERIFY(UpdateCheck::CompareVersions("2.0.0-rc-2", "2.0.0") < 0);
			UpdateCheck check;
			check.Answer(Releases(), "my-own-build", true);
			QCOMPARE(check.state(), QStringLiteral("latest"));
		}

		void resettingForgetsTheAnswer()
		{
			UpdateCheck check;
			check.Answer(Releases(), "2.0.0-beta", true);
			QCOMPARE(check.state(), QStringLiteral("available"));
			check.reset();
			QCOMPARE(check.state(), QStringLiteral("idle"));
			QVERIFY(check.releaseUrl().isEmpty());
		}

		void anAnswerThatIsntAListFails()
		{
			UpdateCheck check;
			check.Answer("{\"message\": \"API rate limit exceeded\"}", "1.10.1", false);
			QCOMPARE(check.state(), QStringLiteral("failed"));
			check.Answer("not json", "1.10.1", false);
			QCOMPARE(check.state(), QStringLiteral("failed"));
		}
};

QTEST_GUILESS_MAIN(UpdateCheckTest)
#include "updatecheck_test.moc"
