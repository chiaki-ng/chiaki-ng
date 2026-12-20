import QtQuick

import org.streetpea.chiaking

// A controller's button as it looks: a shape or letter in a circle, or an arm of the D-pad
Item {
    id: glyph
    // "cross", "circle", "square", "triangle", "up", "down", "left", "right" or a letter
    property string symbol
    property color color: Theme.text
    readonly property bool arm: ["up", "down", "left", "right"].includes(symbol)

    implicitWidth: 20
    implicitHeight: 20
    visible: symbol.length > 0
    onSymbolChanged: canvas.requestPaint()
    onColorChanged: canvas.requestPaint()

    Canvas {
        id: canvas
        anchors.fill: parent
        onPaint: {
            const context = getContext("2d");
            context.reset();
            context.scale(width / 20, height / 20);
            context.strokeStyle = glyph.color;
            context.fillStyle = glyph.color;
            context.lineWidth = 1.5;
            context.lineJoin = "round";
            if (glyph.arm) {
                context.beginPath();
                context.moveTo(7, 1.5);
                for (const [x, y] of [[13, 1.5], [13, 7], [18.5, 7], [18.5, 13], [13, 13], [13, 18.5], [7, 18.5], [7, 13], [1.5, 13], [1.5, 7], [7, 7]])
                    context.lineTo(x, y);
                context.closePath();
                context.stroke();
                const [x, y, width, height] = {up: [7, 1.5, 6, 6.5], down: [7, 12, 6, 6.5], left: [1.5, 7, 6.5, 6], right: [12, 7, 6.5, 6]}[glyph.symbol];
                context.fillRect(x, y, width, height);
                return;
            }
            context.beginPath();
            context.arc(10, 10, 9, 0, 2 * Math.PI);
            context.stroke();
            context.beginPath();
            switch (glyph.symbol) {
            case "cross":
                context.moveTo(6.5, 6.5);
                context.lineTo(13.5, 13.5);
                context.moveTo(13.5, 6.5);
                context.lineTo(6.5, 13.5);
                break;
            case "circle":
                context.arc(10, 10, 4.4, 0, 2 * Math.PI);
                break;
            case "square":
                context.rect(6.3, 6.3, 7.4, 7.4);
                break;
            case "triangle":
                context.moveTo(10, 4.9);
                context.lineTo(14.4, 12.5);
                context.lineTo(5.6, 12.5);
                context.closePath();
                break;
            }
            context.stroke();
        }
    }

    Text {
        anchors.centerIn: parent
        visible: glyph.symbol.length === 1
        textFormat: Text.PlainText
        text: visible ? glyph.symbol : ""
        font.pixelSize: 11
        font.weight: Font.Bold
        color: glyph.color
    }
}
