// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "language.h"
#include "settings.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

static const QStringList catalogues = {":/test"};

class LanguageTest : public QObject
{
	Q_OBJECT

	private:
		QTemporaryDir folder;

	private slots:
		void initTestCase()
		{
			// The app's own settings would otherwise be read and written
			QSettings::setDefaultFormat(QSettings::IniFormat);
			for(const auto format : {QSettings::IniFormat, QSettings::NativeFormat})
				for(const auto scope : {QSettings::UserScope, QSettings::SystemScope})
					QSettings::setPath(format, scope, folder.path());
			QCoreApplication::setOrganizationName("ChiakiLanguageTest");
			QCoreApplication::setApplicationName("ChiakiLanguageTest");
		}

		void cleanup()
		{
			for(auto *translator : QCoreApplication::instance()->findChildren<QTranslator *>())
				delete translator;
			QLocale::setDefault(QLocale::c());
		}

		void findsTheCatalogues()
		{
			QCOMPARE(Language::Available(catalogues), (QStringList{"de", "pt_BR"}));
			QVERIFY(Language::Available({":/nothing"}).isEmpty());
			QCOMPARE(Language::Name("de"), "Deutsch");
			QVERIFY(Language::Name("pt_BR").startsWith("Português") && Language::Name("pt_BR").contains("Brasil"));
		}

		void loadsTheChosenOne()
		{
			QCOMPARE(Language::Load("pt_BR", catalogues), "pt_BR");
			QCOMPARE(Settings::GetChiakiControllerButtonName(CHIAKI_CONTROLLER_BUTTON_CROSS), "Cross in pt_BR");
			// Not translated yet
			QCOMPARE(Settings::GetChiakiControllerButtonName(CHIAKI_CONTROLLER_BUTTON_BOX), "Square");
		}

		void aRegionUsesItsLanguage()
		{
			QCOMPARE(Language::Load("de_AT", catalogues), "de");
		}

		void englishAndUnknownLanguagesStayEnglish()
		{
			QVERIFY(Language::Load("en", catalogues).isEmpty());
			QVERIFY(Language::Load("en_GB", catalogues).isEmpty());
			QVERIFY(Language::Load("xx", catalogues).isEmpty());
			QCOMPARE(Settings::GetChiakiControllerButtonName(CHIAKI_CONTROLLER_BUTTON_CROSS), "Cross");
		}

		void savedKeysDontDependOnTheLanguage()
		{
			Settings settings{QString()};
			settings.SetControllerButtonMapping(CHIAKI_CONTROLLER_BUTTON_CROSS, Qt::Key_X);
			QCOMPARE(QSettings().value("keymap/cross").toString(), "X");
			QCOMPARE(Language::Load("de", catalogues), "de");
			QCOMPARE(settings.GetControllerMapping().value(CHIAKI_CONTROLLER_BUTTON_CROSS), Qt::Key_X);
			settings.SetControllerButtonMapping(CHIAKI_CONTROLLER_BUTTON_CROSS, Qt::Key_Y);
			QCOMPARE(QSettings().value("keymap/cross").toString(), "Y");
			// The names shown are newer than the ones the keys were saved under
			settings.SetControllerButtonMapping(CHIAKI_CONTROLLER_BUTTON_MOON, Qt::Key_Z);
			QCOMPARE(QSettings().value("keymap/moon").toString(), "Z");
			settings.ClearKeyMapping();
			QVERIFY(!QSettings().contains("keymap/cross") && !QSettings().contains("keymap/moon"));
		}
};

QTEST_GUILESS_MAIN(LanguageTest)

#include "language_test.moc"
