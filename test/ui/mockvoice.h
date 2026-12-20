// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_TEST_MOCKVOICE_H
#define CHIAKI_TEST_MOCKVOICE_H

#include "partyvoice.h"

#include <memory>

// The app's own party voice chat, with a party that exists nowhere and without any sound
class MockVoice
{
	public:
		MockVoice();

		// With as many members besides the user, the first of whom talks
		void Say(libchiaking::party::VoiceChatStage stage, int members = 2, bool long_names = false);
		void Fail(libchiaking::party::VoiceChatProblem problem);

		struct Party;
		std::shared_ptr<Party> party;
		PartyVoiceChat voice;
};

#endif // CHIAKI_TEST_MOCKVOICE_H
