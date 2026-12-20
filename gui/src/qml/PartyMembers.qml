import QtQuick

import org.streetpea.chiaking

// Who is in the party's voice chat. A member keeps their row while others come, go and talk, so that a control on
// it keeps the focus.
ListModel {
    id: model

    function sync(members = Chiaki.partyVoice.members) {
        for (let i = count - 1; i >= 0; --i) {
            if (!members.some(member => member.id === get(i).memberId))
                remove(i);
        }
        members.forEach((member, at) => {
            const row = {memberId: member.id, name: member.name, you: member.you, heard: member.heard, talking: member.talking,
                muted: member.muted, mutedByYou: member.mutedByYou, mutedYou: member.mutedYou};
            let from = at;
            while (from < count && get(from).memberId !== member.id)
                from++;
            if (from >= count) {
                insert(at, row);
                return;
            }
            if (from !== at)
                move(from, at, 1);
            set(at, row);
        });
    }
}
