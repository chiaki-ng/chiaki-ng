// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_INVITATIONLIST_H
#define CHIAKI_INVITATIONLIST_H

#include <algorithm>
#include <cstddef>
#include <set>
#include <string>
#include <vector>

// Which of the invitations PSN lists to show: those with a notification that wasn't dismissed here. A list asked
// for before a dismissal still has it, and the same friend inviting again makes a new notification.
template<typename Invitation>
std::vector<std::size_t> KeptInvitations(const std::vector<Invitation> &invitations, const std::set<std::string> &dismissed)
{
	std::vector<std::size_t> kept;
	for(std::size_t i = 0; i < invitations.size(); i++)
	{
		const auto &ids = invitations[i].notification_ids;
		if(ids.empty() || std::any_of(ids.begin(), ids.end(), [&](const std::string &id) { return !dismissed.contains(id); }))
			kept.push_back(i);
	}
	return kept;
}

#endif // CHIAKI_INVITATIONLIST_H
