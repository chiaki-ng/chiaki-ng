// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

package com.metallic.chiaki.main

import com.metallic.chiaki.common.DiscoveredDisplayHost
import com.metallic.chiaki.common.DisplayHost
import com.metallic.chiaki.common.ManualDisplayHost
import com.metallic.chiaki.common.ManualHost
import com.metallic.chiaki.common.RegisteredHost
import com.metallic.chiaki.discovery.serverMac
import com.metallic.chiaki.lib.DiscoveryHost

fun buildDisplayHosts(
	manualHosts: List<ManualHost>,
	registeredHosts: List<RegisteredHost>,
	discoveredHosts: List<DiscoveryHost>,
	manualHostReplies: Map<String, DiscoveryHost>): List<DisplayHost>
{
	val macRegisteredHosts = registeredHosts.associateBy { it.serverMac }
	val idRegisteredHosts = registeredHosts.associateBy { it.id }
	return discoveredHosts.map {
		DiscoveredDisplayHost(it.serverMac?.let { mac -> macRegisteredHosts[mac] }, it)
	} +
	manualHosts.map {
		ManualDisplayHost(it.registeredHost?.let { id -> idRegisteredHosts[id] }, it, manualHostReplies[it.host])
	}
}
