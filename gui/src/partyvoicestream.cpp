// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "partyvoicestream.h"
#include "partyvoice.h"
#include "streamsession.h"

void FollowPartyVoice(StreamSession *session, PartyVoiceChat *voice)
{
	const auto follow = [session, voice] {
		session->SetVoiceChannel(voice->StreamChannel(), voice->Muted(), voice->ForStream());
	};
	follow();
	// Also when only the mute changes, which the lamp of a DualSense shows
	QObject::connect(voice, &PartyVoiceChat::Changed, session, follow);
	QObject::connect(session, &StreamSession::PartyMutePressed, voice, &PartyVoiceChat::toggleMute);
	QObject::connect(session, &StreamSession::MutedChanged, voice, [session, voice] {
		if(!session->GetMuted())
			voice->StreamUnmuted();
	});
}
