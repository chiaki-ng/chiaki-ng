import QtQuick
import QtQuick.Layouts

import org.streetpea.chiaking

// One of the app's line icons, in any colour and sharp at any size. The names are the files in res/ui.
Image {
    property string name
    property color color: Theme.text
    property int size: 20

    function hex(value) {
        return Math.round(value * 255).toString(16).padStart(2, "0");
    }

    width: size
    height: size
    Layout.preferredWidth: size
    Layout.preferredHeight: size
    source: name.length > 0 ? "image://svg/icon-%1#%2%3%4%5".arg(name).arg(hex(color.a)).arg(hex(color.r)).arg(hex(color.g)).arg(hex(color.b)) : ""
    sourceSize: Qt.size(size * 2, size * 2)
}
