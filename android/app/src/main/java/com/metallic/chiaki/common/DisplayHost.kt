// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

package com.metallic.chiaki.common

import com.metallic.chiaki.lib.DiscoveryHost

sealed class DisplayHost
{
	abstract val registeredHost: RegisteredHost?
	abstract val host: String
	abstract val name: String?
	abstract val id: String?
	abstract val isPS5: Boolean
	abstract val discoveredHost: DiscoveryHost?

	val isRegistered get() = registeredHost != null
	val isStandby get() = discoveredHost?.state == DiscoveryHost.State.STANDBY
}

class DiscoveredDisplayHost(
	override val registeredHost: RegisteredHost?,
	override val discoveredHost: DiscoveryHost
): DisplayHost()
{
	override val host get() = discoveredHost.hostAddr ?: ""
	override val name get() = discoveredHost.hostName ?: registeredHost?.serverNickname
	override val id get() = discoveredHost.hostId ?: registeredHost?.serverMac?.toString()
	override val isPS5 get() = discoveredHost.isPS5

	override fun equals(other: Any?): Boolean =
		if(other !is DiscoveredDisplayHost)
			false
		else
			other.discoveredHost == discoveredHost && other.registeredHost == registeredHost

	override fun hashCode() = 31 * (registeredHost?.hashCode() ?: 0) + discoveredHost.hashCode()

	override fun toString() = "DiscoveredDisplayHost{${registeredHost}, ${discoveredHost}}"
}

class ManualDisplayHost(
	override val registeredHost: RegisteredHost?,
	val manualHost: ManualHost,
	override val discoveredHost: DiscoveryHost? = null
): DisplayHost()
{
	override val host get() = manualHost.host
	override val name get() = registeredHost?.serverNickname ?: discoveredHost?.hostName
	override val id get() = registeredHost?.serverMac?.toString() ?: discoveredHost?.hostId
	override val isPS5: Boolean get() = registeredHost?.target?.isPS5 ?: discoveredHost?.isPS5 ?: false

	override fun equals(other: Any?): Boolean =
		if(other !is ManualDisplayHost)
			false
		else
			other.manualHost == manualHost && other.registeredHost == registeredHost && other.discoveredHost == discoveredHost

	override fun hashCode() = 31 * (31 * (registeredHost?.hashCode() ?: 0) + manualHost.hashCode()) + (discoveredHost?.hashCode() ?: 0)

	override fun toString() = "ManualDisplayHost{${registeredHost}, ${manualHost}, ${discoveredHost}}"
}