// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

package com.metallic.chiaki.common

import com.metallic.chiaki.lib.GyroAim
import org.junit.Assert.*
import org.junit.Test
import java.io.File
import javax.xml.parsers.DocumentBuilderFactory

class GyroAimSettingsTest
{
	@Test
	fun activation_matchesNativeEnum()
	{
		// ChiakiGyroAimActivation in lib/include/chiaki/gyroaim.h
		assertEquals(0, GyroAimActivation.OFF.nativeValue)
		assertEquals(1, GyroAimActivation.ALWAYS.nativeValue)
		assertEquals(2, GyroAimActivation.WHILE_L2.nativeValue)
		assertEquals(3, GyroAimActivation.WHILE_L1.nativeValue)
	}

	@Test
	fun activation_unknownValue_isOff()
	{
		assertEquals(GyroAimActivation.WHILE_L2, GyroAimActivation.of("l2"))
		assertEquals(GyroAimActivation.OFF, GyroAimActivation.of("sideways"))
		assertEquals(GyroAimActivation.OFF, GyroAimActivation.of(null))
	}

	@Test
	fun gyroAim_convertsPercentages()
	{
		assertEquals(
			GyroAim(activation = 2, sensitivity = 1.5f, antiDeadzone = 0.2f, invertY = true),
			GyroAimSettings.gyroAim(GyroAimActivation.WHILE_L2, sensitivityPercent = 150, antiDeadzonePercent = 20, invertY = true))
	}

	@Test
	fun gyroAim_clampsOutOfRangeValues()
	{
		val low = GyroAimSettings.gyroAim(GyroAimActivation.ALWAYS, sensitivityPercent = 0, antiDeadzonePercent = -5, invertY = false)
		assertEquals(GyroAimSettings.SENSITIVITY_MIN / 100f, low.sensitivity)
		assertEquals(0f, low.antiDeadzone)

		val high = GyroAimSettings.gyroAim(GyroAimActivation.ALWAYS, sensitivityPercent = 10000, antiDeadzonePercent = 90, invertY = false)
		assertEquals(GyroAimSettings.SENSITIVITY_MAX / 100f, high.sensitivity)
		assertEquals(GyroAimSettings.ANTI_DEADZONE_MAX / 100f, high.antiDeadzone)
	}

	@Test
	fun sliderRanges_matchLimits()
	{
		val android = "http://schemas.android.com/apk/res/android"
		val app = "http://schemas.android.com/apk/res-auto"
		val document = DocumentBuilderFactory.newInstance().apply { isNamespaceAware = true }
			.newDocumentBuilder().parse(File("src/main/res/xml/preferences.xml"))
		val sliders = document.getElementsByTagName("SeekBarPreference").let { nodes ->
			(0 until nodes.length).map { nodes.item(it) as org.w3c.dom.Element }
				.associateBy { it.getAttributeNS(app, "key") }
		}
		val sensitivity = sliders.getValue("@string/preferences_gyro_aim_sensitivity_key")
		assertEquals(GyroAimSettings.SENSITIVITY_MIN.toString(), sensitivity.getAttributeNS(app, "min"))
		assertEquals(GyroAimSettings.SENSITIVITY_MAX.toString(), sensitivity.getAttributeNS(android, "max"))
		val antiDeadzone = sliders.getValue("@string/preferences_gyro_aim_anti_deadzone_key")
		assertEquals(GyroAimSettings.ANTI_DEADZONE_MAX.toString(), antiDeadzone.getAttributeNS(android, "max"))
	}
}
