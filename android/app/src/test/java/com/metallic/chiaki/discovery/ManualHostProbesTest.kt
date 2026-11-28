// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

package com.metallic.chiaki.discovery

import com.metallic.chiaki.lib.DiscoveryHost
import org.junit.Assert.*
import org.junit.Test

class ManualHostProbesTest
{
	private class FakeProbe(val host: String, val onHosts: (List<DiscoveryHost>) -> Unit)
	{
		var stopped = false
	}

	private val started = mutableListOf<FakeProbe>()
	private var failStart = false
	private var replyWhileStarting: DiscoveryHost? = null
	private val probes = ManualHostProbes(
		start = { host, onHosts ->
			if(failStart)
				null
			else
			{
				replyWhileStarting?.let { onHosts(listOf(it)) }
				FakeProbe(host, onHosts).also { started.add(it) }
			}
		},
		stop = { it.stopped = true })

	private fun reply(state: DiscoveryHost.State) =
		DiscoveryHost(state, 997U, "192.0.2.10", null, "00030010", "TestConsole", null, "020000000001", null, null)

	private fun running() = started.filter { !it.stopped }.map { it.host }.toSet()

	@Test
	fun run_startsOneProbePerHost()
	{
		probes.run(setOf("192.0.2.10", "console.example.net"))
		assertEquals(setOf("192.0.2.10", "console.example.net"), running())
		assertEquals(2, started.size)
	}

	@Test
	fun run_again_keepsRunningProbes()
	{
		probes.run(setOf("192.0.2.10"))
		probes.run(setOf("192.0.2.10"))
		assertEquals(1, started.size)
	}

	@Test
	fun reply_setsState_andEmptyReplyClearsIt()
	{
		probes.run(setOf("192.0.2.10"))
		started.single().onHosts(listOf(reply(DiscoveryHost.State.STANDBY)))
		assertEquals(DiscoveryHost.State.STANDBY, probes.states.value["192.0.2.10"]?.state)
		started.single().onHosts(listOf())
		assertFalse("192.0.2.10" in probes.states.value)
	}

	@Test
	fun run_withoutHost_stopsItsProbe_andDropsItsState()
	{
		probes.run(setOf("192.0.2.10", "console.example.net"))
		started.first { it.host == "192.0.2.10" }.onHosts(listOf(reply(DiscoveryHost.State.READY)))
		probes.run(setOf("console.example.net"))
		assertEquals(setOf("console.example.net"), running())
		assertEquals(mapOf<String, DiscoveryHost>(), probes.states.value)
	}

	@Test
	fun stopAll_keepingStates_keepsLastKnownState()
	{
		probes.run(setOf("192.0.2.10"))
		started.single().onHosts(listOf(reply(DiscoveryHost.State.READY)))
		probes.stopAll(clearStates = false)
		assertEquals(setOf<String>(), running())
		assertEquals(DiscoveryHost.State.READY, probes.states.value["192.0.2.10"]?.state)
	}

	@Test
	fun stopAll_clearingStates_dropsAll()
	{
		probes.run(setOf("192.0.2.10"))
		started.single().onHosts(listOf(reply(DiscoveryHost.State.READY)))
		probes.stopAll(clearStates = true)
		assertEquals(mapOf<String, DiscoveryHost>(), probes.states.value)
	}

	@Test
	fun restart_dropsStaleState_untilConsoleAnswersAgain()
	{
		probes.run(setOf("192.0.2.10"))
		started.single().onHosts(listOf(reply(DiscoveryHost.State.READY)))
		probes.stopAll(clearStates = false)
		probes.run(setOf("192.0.2.10"))
		assertEquals(2, started.size)
		assertFalse("192.0.2.10" in probes.states.value)
	}

	@Test
	fun failedStart_isRetriedOnNextRun()
	{
		failStart = true
		probes.run(setOf("192.0.2.10"))
		assertEquals(0, started.size)
		failStart = false
		probes.run(setOf("192.0.2.10"))
		assertEquals(setOf("192.0.2.10"), running())
	}

	@Test
	fun replyAfterStopAll_isIgnored()
	{
		probes.run(setOf("192.0.2.10"))
		probes.stopAll(clearStates = true)
		started.single().onHosts(listOf(reply(DiscoveryHost.State.READY)))
		assertEquals(mapOf<String, DiscoveryHost>(), probes.states.value)
	}

	@Test
	fun replyAfterHostRemoved_isIgnored()
	{
		probes.run(setOf("192.0.2.10"))
		probes.run(setOf())
		started.single().onHosts(listOf(reply(DiscoveryHost.State.READY)))
		assertEquals(mapOf<String, DiscoveryHost>(), probes.states.value)
	}

	@Test
	fun replyFromProbeBeforeRestart_isIgnored()
	{
		probes.run(setOf("192.0.2.10"))
		probes.stopAll(clearStates = false)
		probes.run(setOf("192.0.2.10"))
		started[0].onHosts(listOf(reply(DiscoveryHost.State.READY)))
		assertFalse("192.0.2.10" in probes.states.value)
		started[1].onHosts(listOf(reply(DiscoveryHost.State.STANDBY)))
		assertEquals(DiscoveryHost.State.STANDBY, probes.states.value["192.0.2.10"]?.state)
	}

	// The service thread starts inside start() and only reports changes, so its first reply must not be lost.
	@Test
	fun replyBeforeStartReturns_isKept()
	{
		replyWhileStarting = reply(DiscoveryHost.State.STANDBY)
		probes.run(setOf("192.0.2.10"))
		assertEquals(DiscoveryHost.State.STANDBY, probes.states.value["192.0.2.10"]?.state)
	}
}
