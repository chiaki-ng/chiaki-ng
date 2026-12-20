// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "controllerpreferences.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

static const QString dualsense = "0x054c:0x0ce6";
static const QString xbox = "0x045e:0x0b13";

class ControllerPreferencesTest : public QObject
{
	Q_OBJECT

	private:
		QTemporaryDir folder;

	private slots:
		void everyControllersSettingsApply()
		{
			ControllerTuning every;
			every.sticks = {0.12f, true, true};
			every.light_bar = 0x112233;
			every.haptics = 1.5f;
			const ControllerTuning own = ControllerPreferences().Over(every);
			QCOMPARE(own.sticks.dead_zone, 0.12f);
			QVERIFY(own.sticks.invert_right_y && own.sticks.swap);
			QCOMPARE(own.light_bar, 0x112233);
			QCOMPARE(own.haptics, 1.5f);
			// The strength of true haptics never applied to rumble in their place
			QCOMPARE(own.haptic_rumble, 1.0f);
			QCOMPARE(own.rumble, 1.0f);
		}

		void ownSettingsWin()
		{
			ControllerTuning every;
			every.sticks = {0.12f, true, true};
			every.light_bar = 0x112233;
			ControllerPreferences preferences;
			preferences.dead_zone = 0;
			preferences.invert_right_stick = false;
			preferences.light_bar = -1;
			preferences.haptic_strength = 50;
			preferences.rumble_strength = 25;
			preferences.trigger_strength = TriggerStrength::Weak;
			const ControllerTuning own = preferences.Over(every);
			QCOMPARE(own.sticks.dead_zone, 0.0f);
			QVERIFY(!own.sticks.invert_right_y && own.sticks.swap);
			QCOMPARE(own.light_bar, -1);
			QCOMPARE(own.haptics, 0.5f);
			QCOMPARE(own.haptic_rumble, 0.5f);
			QCOMPARE(own.rumble, 0.25f);
			QCOMPARE(own.triggers, TriggerStrength::Weak);
		}

		void savesEachControllerApart()
		{
			const QString file = folder.filePath("preferences.ini");
			{
				QSettings settings(file, QSettings::IniFormat);
				ControllerPreferences::Save(settings, dualsense, "dead_zone", 15);
				ControllerPreferences::Save(settings, dualsense, "swap_sticks", false);
				ControllerPreferences::Save(settings, xbox, "nickname", "Blue one");
				ControllerPreferences::Save(settings, xbox, "unknown", 1);
			}
			QSettings settings(file, QSettings::IniFormat);
			QCOMPARE(settings.allKeys().size(), 3);
			const auto all = ControllerPreferences::LoadAll(settings);
			QCOMPARE(all.keys(), (QStringList{xbox, dualsense}));
			QCOMPARE(all[dualsense].dead_zone, std::optional(15));
			QCOMPARE(all[dualsense].swap_sticks, std::optional(false));
			QVERIFY(!all[dualsense].invert_right_stick);
			QCOMPARE(all[xbox].nickname, "Blue one");
			QCOMPARE(all[xbox].rumble_strength, 100);

			ControllerPreferences::Save(settings, dualsense, "dead_zone", {});
			QVERIFY(!ControllerPreferences::LoadMap(settings, dualsense).contains("dead_zone"));
			ControllerPreferences::Save(settings, xbox, "nickname", "  ");
			ControllerPreferences::Clear(settings, dualsense);
			QVERIFY(settings.allKeys().isEmpty());
		}

		void keepsBadValuesInRange()
		{
			const ControllerPreferences preferences = ControllerPreferences::From({{"dead_zone", 900}, {"rumble_strength", -5},
				{"trigger_strength", 12}, {"light_bar", "red"}, {"haptic_strength", 9999}});
			QCOMPARE(preferences.dead_zone, std::optional(50));
			QCOMPARE(preferences.rumble_strength, 0);
			QCOMPARE(preferences.trigger_strength, TriggerStrength::Off);
			QVERIFY(!preferences.light_bar);
			QCOMPARE(preferences.haptic_strength, std::optional(240));
		}

		void triggersNeverPassThePS5s()
		{
			QCOMPARE(LimitTriggers(0x03, TriggerStrength::Strong), uint8_t(0x03));
			QCOMPARE(LimitTriggers(0x03, TriggerStrength::Medium), uint8_t(0x63));
			QCOMPARE(LimitTriggers(0x92, TriggerStrength::Medium), uint8_t(0x92));
			QCOMPARE(LimitTriggers(0x60, TriggerStrength::Weak), uint8_t(0x90));
			QCOMPARE(LimitTriggers(0xF0, TriggerStrength::Strong), uint8_t(0xF0));
			QCOMPARE(LimitTriggers(0x00, TriggerStrength::Off), uint8_t(0xF0));
		}
};

QTEST_GUILESS_MAIN(ControllerPreferencesTest)

#include "controllerpreferences_test.moc"
