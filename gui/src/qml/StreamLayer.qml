import QtQuick

// Something that can be open over the stream. It only says whether it is; StreamLayers decides the rest.
QtObject {
    id: layer
    required property StreamLayers layers
    property string name
    property bool open: false
    // Higher ones cover lower ones; of equals the one opened last is on top
    property real rank: 0
    property int order: 0
    readonly property bool onTop: layers.top === layer
    // Its window, where it has one of its own
    property var window: null
    // The item its controls are in
    property Item scope: null
    property var focusInitial: () => {}
    // The control to come back to once nothing covers it any more
    property Item remembered: null

    onOpenChanged: layers.change(layer)
    Component.onCompleted: layers.add(layer)
}
