// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

package com.metallic.chiaki.discovery

import com.metallic.chiaki.lib.DiscoveryHost
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow

class ManualHostProbes<P>(
	private val start: (host: String, onHosts: (List<DiscoveryHost>) -> Unit) -> P?,
	private val stop: (P) -> Unit)
{
	private class Running<P>
	{
		var probe: P? = null
		/** Guarded by [lock]. */
		var live = true
	}

	private val probes = mutableMapOf<String, Running<P>>()
	private val lock = Any()

	private val _states = MutableStateFlow<Map<String, DiscoveryHost>>(mapOf())
	/** Keyed by the address as entered, not the one the reply came from. */
	val states: StateFlow<Map<String, DiscoveryHost>> get() = _states.asStateFlow()

	fun run(hosts: Set<String>)
	{
		(probes.keys - hosts).forEach { host ->
			probes.remove(host)?.let { stopProbe(it) }
			synchronized(lock) { _states.value -= host }
		}
		(hosts - probes.keys).forEach { host ->
			// The service only reports changes, so a stale state of a console that stays silent would never clear.
			synchronized(lock) { _states.value -= host }
			val running = Running<P>()
			running.probe = start(host) { replies ->
				synchronized(lock) {
					if(running.live)
						_states.value = replies.firstOrNull()?.let { _states.value + (host to it) } ?: (_states.value - host)
				}
			} ?: return@forEach
			probes[host] = running
		}
	}

	fun stopAll(clearStates: Boolean)
	{
		probes.values.forEach { stopProbe(it) }
		probes.clear()
		if(clearStates)
			synchronized(lock) { _states.value = mapOf() }
	}

	private fun stopProbe(running: Running<P>)
	{
		synchronized(lock) { running.live = false }
		running.probe?.let(stop)
	}
}
