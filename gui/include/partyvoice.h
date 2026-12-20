// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_PARTYVOICE_H
#define CHIAKI_PARTYVOICE_H

#include "partyvisits.h"
#include "partyvoicemachine.h"

#include <QObject>
#include <QVariantList>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

// Party voice chat for the screens. Runs on the main thread; one at a time, whichever screen started it, and on
// through streams that start and end.
class PartyVoiceChat : public QObject
{
	Q_OBJECT
	Q_PROPERTY(bool available READ Available NOTIFY AvailableChanged)
	// "off", "asking" for the microphone, "joining", "connecting", "live", "leaving" or "ended"
	Q_PROPERTY(QString phase READ Phase NOTIFY Changed)
	// From the first step until it has ended
	Q_PROPERTY(bool busy READ Busy NOTIFY Changed)
	// Joining or in it, so that Mute and the rest do something
	Q_PROPERTY(bool running READ Running NOTIFY Changed)
	// Why the last one ended, in words, or empty
	Q_PROPERTY(QString problem READ Problem NOTIFY Changed)
	// It ended by itself, and nobody has looked at the reason yet. A stream that starts again still has it to show
	Q_PROPERTY(bool endedInStream READ EndedInStream NOTIFY Changed)
	// What is left to say over the picture: how it ended, or that a console has it. The state of the stream's
	// microphone belongs beside it
	Q_PROPERTY(QString streamNotice READ StreamNotice NOTIFY Changed)
	Q_PROPERTY(QString partyId READ PartyId NOTIFY Changed)
	// "existing", "new" or "rejoin", of the running one or of the one that ended last
	Q_PROPERTY(QString kind READ Kind NOTIFY Changed)
	Q_PROPERTY(bool canRejoin READ CanRejoin NOTIFY Changed)
	Q_PROPERTY(bool muted READ Muted NOTIFY Changed)
	// Where the microphone goes: "party" or "game"
	Q_PROPERTY(QString channel READ Channel WRITE SetChannel NOTIFY Changed)
	// Each with "id", "name", "you", "heard", "talking", "muted", "mutedByYou" and "mutedYou"
	Q_PROPERTY(QVariantList members READ Members NOTIFY MembersChanged)
	// False when there is no microphone to record from, while the others are heard
	Q_PROPERTY(bool hasMicrophone READ HasMicrophone NOTIFY Changed)

	public:
		// What is asked of the app to go to a party, for the account that is signed in right now
		struct Account
		{
			QString id;
			// party is empty to start a new one
			std::function<PartyVisits::Open(const std::string &party)> open;
		};
		using SignedIn = std::function<std::optional<Account>()>;
		// Asks for the microphone and calls back on the main thread, at once or later
		using AskMicrophone = std::function<void(std::function<void(bool granted)>)>;

		PartyVoiceChat(std::shared_ptr<VoiceSound> sound, SignedIn signed_in, AskMicrophone ask_microphone, QObject *parent = nullptr);

		void SetAvailable(bool available);
		bool Available() const { return available; }
		QString Phase() const;
		bool Busy() const { return machine.Busy(); }
		bool Running() const { return machine.Running(); }
		QString Problem() const;
		bool EndedInStream() const { return ended_in_stream; }
		QString StreamNotice() const { return stream_notice; }
		QString PartyId() const { return QString::fromStdString(machine.PartyId()); }
		QString Kind() const;
		bool CanRejoin() const { return !machine.StartedParty().empty(); }
		bool Muted() const { return machine.MicrophoneMuted(); }
		QString Channel() const;
		void SetChannel(const QString &channel);
		QVariantList Members() const { return members; }
		bool HasMicrophone() const { return has_microphone; }
		void SetHasMicrophone(bool has);

		// The one way into a party that exists, by its id, from wherever it was found
		Q_INVOKABLE void join(const QString &party);
		Q_INVOKABLE void startParty();
		Q_INVOKABLE void rejoin();
		Q_INVOKABLE void leave();
		Q_INVOKABLE void toggleMute();
		Q_INVOKABLE void toggleMemberMute(const QString &member);
		Q_INVOKABLE void dismiss();
		Q_INVOKABLE void streamNoticeRead();
		// The user has had the chance to read how it ended: the message was up for its time, the Voice Chat tab was
		// left or the notifications show it
		Q_INVOKABLE void reasonSeen() { reason_seen = true; }

		// The user starts a stream, which has nothing to do with a voice chat whose end they have seen. Otherwise it
		// starts muted and says so. One that starts again after a lost connection doesn't come here
		void NewStream();
		// The party had the microphone until the voice chat ended by itself, and somebody may still talk to it. Or it
		// moved to the console, which hears the stream's microphone, and the user was muted in the party. The stream that runs then and those that follow it stay muted until the user turns the microphone on
		bool KeepsStreamMuted() const { return keeps_stream_muted; }
		void StreamUnmuted();
		// What a stream does with its microphone once this is over
		AfterVoice ForStream() const;
		// What the microphone of a stream follows
		std::optional<VoiceChannel> StreamChannel() const { return machine.StreamChannel(); }
		// A console of the account is asked to join that party. Until it has, the voice chat here may end
		void ConsoleJoins(const QString &party);
		// It is in that party now, which takes the voice chat over
		void ConsoleJoined(const QString &party);
		bool HandsOver(const QString &party) const { return machine.HandsOver(party.toStdString()); }
		// The account it was joined with, or empty
		QString JoinedAs() const { return account_id; }
		// That account signs out: leaves, and forgets the party it started. An empty id means whichever it is
		// When nobody asked for that, such as when PlayStation refuses the sign-in, it counts as an end by itself, and
		// what is said about that stays, as does the rule for the stream's microphone. They also stay when it had ended
		// by itself before and nobody has seen that yet
		void AccountLeaves(const QString &account = QString(), bool asked = true);
		// How long a stream may take to end when the app quits. Less while a voice chat leaves as well, of whichever
		// account, whose connection can take a few seconds more to close
		int StreamLeaveWaitMs() const { return visits.Busy() ? 3000 : 5000; }
		// Leaves, and calls back once nothing uses the core any more: at once when that is so already
		// asked is as for AccountLeaves(), which can follow
		void Finish(std::function<void()> finished, bool asked = true);
		// The same for when there is no time left to come back
		void FinishNow(std::chrono::milliseconds patience = PartyVisits::patience);

	signals:
		void AvailableChanged();
		void Changed();
		void MembersChanged();
		void StreamChannelChanged();

	private:
		void Carry(const PartyVoiceMachine::Commands &commands);
		void EndWithAccount();
		void Update();

		PartyVoiceMachine machine;
		SignedIn signed_in;
		AskMicrophone ask_microphone;
		bool available = false;
		bool has_microphone = true;
		bool ended_in_stream = false;
		bool reason_seen = false;
		bool keeps_stream_muted = false;
		// The user's mute in the party, also once that is over
		bool muted_in_party = false;
		// The party a console was asked to join while the voice chat ran in it
		QString moving;
		bool moved = false;
		QString stream_notice;
		// Why it ended, where the machine doesn't know or has forgotten it
		QString kept_reason;
		bool ends_by_itself = false;
		uint64_t next_visit = 0;
		std::optional<Account> account;
		QString account_id;
		QVariantList members;
		std::optional<VoiceChannel> stream_channel;
		std::vector<std::function<void()>> when_finished;
		PartyVisits visits;
};

#endif // CHIAKI_PARTYVOICE_H
