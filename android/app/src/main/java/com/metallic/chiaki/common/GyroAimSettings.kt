// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

package com.metallic.chiaki.common

import androidx.annotation.StringRes
import com.metallic.chiaki.R
import com.metallic.chiaki.lib.GyroAim

enum class GyroAimActivation(val value: String, @StringRes val title: Int, val nativeValue: Int)
{
	OFF("off", R.string.preferences_gyro_aim_activation_off, 0),
	ALWAYS("always", R.string.preferences_gyro_aim_activation_always, 1),
	WHILE_L2("l2", R.string.preferences_gyro_aim_activation_l2, 2),
	WHILE_L1("l1", R.string.preferences_gyro_aim_activation_l1, 3);

	companion object
	{
		fun of(value: String?) = values().firstOrNull { it.value == value } ?: OFF
	}
}

object GyroAimSettings
{
	const val SENSITIVITY_MIN = 10
	const val SENSITIVITY_MAX = 400
	const val SENSITIVITY_DEFAULT = 100
	const val ANTI_DEADZONE_MAX = 50
	const val ANTI_DEADZONE_DEFAULT = 15

	fun gyroAim(activation: GyroAimActivation, sensitivityPercent: Int, antiDeadzonePercent: Int, invertY: Boolean) = GyroAim(
		activation = activation.nativeValue,
		sensitivity = sensitivityPercent.coerceIn(SENSITIVITY_MIN, SENSITIVITY_MAX) / 100f,
		antiDeadzone = antiDeadzonePercent.coerceIn(0, ANTI_DEADZONE_MAX) / 100f,
		invertY = invertY)
}
