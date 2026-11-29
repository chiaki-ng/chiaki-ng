// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

package com.metallic.chiaki.main

import com.metallic.chiaki.common.DiscoveredDisplayHost
import com.metallic.chiaki.common.MacAddress
import com.metallic.chiaki.common.ManualDisplayHost
import com.metallic.chiaki.common.ManualHost
import com.metallic.chiaki.common.RegisteredHost
import com.metallic.chiaki.common.ext.hexToByteArray
import com.metallic.chiaki.lib.DiscoveryHost
import com.metallic.chiaki.lib.Target
import org.junit.Assert.*
import org.junit.Test

class DisplayHostsTest
{
	private val registered = RegisteredHost(id = 7, target = Target.PS5_1, apSsid = null, apBssid = null, apKey = null, apName = null,
		serverMac = MacAddress("020000000001".hexToByteArray()!!), serverNickname = "TestConsole", rpRegistKey = ByteArray(16), rpKeyType = 0, rpKey = ByteArray(16))

	private fun reply(state: DiscoveryHost.State, addr: String = "192.0.2.10") =
		DiscoveryHost(state, 997U, addr, null, "00030010", "TestConsole", "PS5", "020000000001", null, null)

	@Test
	fun manualHost_withoutReply_hasNoDiscoveryState()
	{
		val hosts = buildDisplayHosts(listOf(ManualHost(1, "192.0.2.10", 7)), listOf(registered), listOf(), mapOf())
		val host = hosts.single() as ManualDisplayHost
		assertNull(host.discoveredHost)
		assertFalse(host.isStandby)
	}

	@Test
	fun manualHost_withStandbyReply_isStandby()
	{
		val hosts = buildDisplayHosts(listOf(ManualHost(1, "192.0.2.10", 7)), listOf(registered), listOf(),
			mapOf("192.0.2.10" to reply(DiscoveryHost.State.STANDBY)))
		val host = hosts.single() as ManualDisplayHost
		assertEquals(DiscoveryHost.State.STANDBY, host.discoveredHost?.state)
		assertTrue(host.isStandby)
		assertEquals(registered, host.registeredHost)
		assertEquals("192.0.2.10", host.host)
	}

	@Test
	fun manualHost_keepsConfiguredAddress_whenReplyComesFromResolvedAddress()
	{
		val hosts = buildDisplayHosts(listOf(ManualHost(1, "console.example.net", 7)), listOf(registered), listOf(),
			mapOf("console.example.net" to reply(DiscoveryHost.State.READY, addr = "192.0.2.20")))
		val host = hosts.single() as ManualDisplayHost
		assertEquals("console.example.net", host.host)
		assertEquals(DiscoveryHost.State.READY, host.discoveredHost?.state)
	}

	@Test
	fun unregisteredManualHost_takesNameAndTypeFromReply()
	{
		val hosts = buildDisplayHosts(listOf(ManualHost(1, "192.0.2.10", null)), listOf(), listOf(),
			mapOf("192.0.2.10" to reply(DiscoveryHost.State.READY)))
		val host = hosts.single() as ManualDisplayHost
		assertEquals("TestConsole", host.name)
		assertEquals("020000000001", host.id)
		assertTrue(host.isPS5)
	}

	@Test
	fun discoveredHost_isLinkedByMac_andListedBeforeManualHosts()
	{
		val hosts = buildDisplayHosts(listOf(ManualHost(1, "192.0.2.10", 7)), listOf(registered),
			listOf(reply(DiscoveryHost.State.STANDBY)), mapOf())
		assertEquals(2, hosts.size)
		val discovered = hosts[0] as DiscoveredDisplayHost
		assertEquals(registered, discovered.registeredHost)
		assertTrue(discovered.isStandby)
		assertTrue(hosts[1] is ManualDisplayHost)
	}
}
