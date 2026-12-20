import QtQuick

// Rows for a list that is made again whenever something in it changes. The rows that are still in it stay, and
// with them the focus. A row finds its entry with entries[rowKey]
Repeater {
    id: rows
    property var list: []
    // What tells one entry from another
    property string key
    property var entries: ({})

    model: ListModel { }
    onListChanged: update()
    Component.onCompleted: update()

    function update() {
        const next = {};
        const wanted = [];
        for (const entry of list) {
            const name = String(entry[key]);
            if (!(name in next))
                wanted.push(name);
            next[name] = entry;
        }
        for (let i = model.count - 1; i >= 0; --i) {
            if (!(model.get(i).rowKey in next))
                model.remove(i);
        }
        entries = next;
        for (let i = 0; i < wanted.length; ++i) {
            let at = i;
            while (at < model.count && model.get(at).rowKey !== wanted[i])
                ++at;
            if (at === model.count)
                model.insert(i, {rowKey: wanted[i]});
            else if (at !== i)
                model.move(at, i, 1);
        }
    }
}
