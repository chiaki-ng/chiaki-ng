// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_PARTYVOICESTREAM_H
#define CHIAKI_PARTYVOICESTREAM_H

class PartyVoiceChat;
class StreamSession;

// Has the microphone of a new stream follow the voice chat, and how the one before ended, for as long as it exists.
// Before the stream starts, so that it never has the microphone for a moment. The mute button reaches the party.
void FollowPartyVoice(StreamSession *session, PartyVoiceChat *voice);

#endif // CHIAKI_PARTYVOICESTREAM_H
