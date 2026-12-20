// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_PARTYVOICECORE_H
#define CHIAKI_PARTYVOICECORE_H

#include "partyinvites.h"
#include "partyvoice.h"
#include "sharedsound.h"

#include <functional>
#include <memory>

class CoreLibrary;
class Settings;

// The app's party voice chat: the core's voice chats with the sound of this computer.
// The two functions give what is open right now, as both change with the profile.
std::unique_ptr<PartyVoiceChat> MakePartyVoice(std::function<CoreLibrary *()> core, std::function<Settings *()> settings, std::shared_ptr<SharedSound> sound);
PartyInvites::Account InvitingAccount(CoreLibrary *core);

#endif // CHIAKI_PARTYVOICECORE_H
