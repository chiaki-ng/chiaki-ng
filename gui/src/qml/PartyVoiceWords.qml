import QtQuick

import org.streetpea.chiaking

// What the screens say about a party voice chat and who is in it.
Item {
    visible: false
    readonly property var voice: Chiaki.partyVoice

    readonly property string note: {
        switch (voice.phase) {
        case "asking": return qsTr("Waiting for microphone access");
        case "joining": return voice.kind === "new" ? qsTr("Starting a party") : voice.kind === "rejoin" ? qsTr("Rejoining your party") : qsTr("Joining the party");
        case "connecting": return qsTr("Connecting to the party's voice chat");
        case "live": return voice.hasMicrophone ? qsTr("In voice chat on this device") : qsTr("In voice chat on this device. No microphone was found, so you only listen.");
        case "leaving": return qsTr("Leaving the voice chat");
        }
        return "";
    }
    // Who hears the person right now, so only while a voice chat runs
    readonly property string channelNote: {
        if (!voice.running)
            return "";
        const live = voice.phase === "live";
        const notes = [];
        if (voice.channel === "game") {
            notes.push(live ? qsTr("The party can't hear you, and you still hear it.") : qsTr("The party won't hear you."));
            if (Chiaki.session)
                notes.push(Chiaki.session.muted ? qsTr("The stream's microphone is muted, so the game doesn't hear you either.") : qsTr("The game hears you through the stream's microphone."));
        } else {
            if (live)
                notes.push(!voice.hasMicrophone ? qsTr("Without a microphone the party can't hear you.")
                    : voice.muted ? qsTr("The party can't hear you while you're muted.") : qsTr("The party hears you."));
            notes.push(qsTr("The stream's microphone stays off while you're in party voice."));
        }
        return notes.join(" ");
    }
    readonly property string muteNote: voice.channel === "game"
        ? qsTr("Sets your microphone in the party for when you switch back to Party chat")
        : qsTr("Mutes or unmutes you in the party")
    readonly property var channels: [qsTr("Party chat"), qsTr("Game chat")]
    readonly property string muteText: voice.muted ? qsTr("Unmute") : qsTr("Mute")

    function nameOf(member) {
        return member.you ? qsTr("You") : Chiaki.settings.streamerMode || !member.name ? qsTr("Party member") : member.name;
    }
    function stateOf(member) {
        const state = member.mutedByYou ? qsTr("Muted by you") : member.muted ? qsTr("Muted")
            : member.talking ? qsTr("Talking") : member.heard || member.you ? qsTr("Connected") : qsTr("Not connected");
        return member.mutedYou ? state + " · " + qsTr("Muted you") : state;
    }
    function iconOf(member) {
        return member.mutedByYou ? "speaker-off" : member.muted ? "mic-off" : member.talking ? "talking" : "person";
    }

    // Beside the stream's microphone while a voice chat decides about it
    function streamNote(session) {
        if (session.voiceChannel === "game")
            return session.muted ? "" : qsTr("Your voice is reaching the game. The party can't hear you.");
        if (session.voiceChannel !== "party")
            return "";
        return qsTr("Party voice has the microphone, and this mutes and unmutes you there. The game hears nothing until you choose Game chat under Voice Chat.") + " "
            + (session.afterVoice === "on" ? qsTr("The stream's microphone turns on when you leave party voice.")
                : session.afterVoice === "muted" ? qsTr("The stream's microphone comes back muted when you leave party voice.")
                : qsTr("The stream's microphone stays off after you leave party voice."));
    }
}
