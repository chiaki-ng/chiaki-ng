import QtQuick

import org.streetpea.chiaking

import "settings" as S

DialogView {
    id: dialog
    title: qsTr("Display Settings")
    buttonVisible: false
    recover: () => page.recover()

    DialogPage {
        id: page

        S.SettingCombo {
            title: qsTr("Color range of the screen")
            defaultText: qsTr("Auto")
            comboWidth: 480
            model: [qsTr("Auto"), qsTr("ITU-R Rec. BT.601 NTSC (Standard Gamut)"), qsTr("ITU-R Rec. BT.601 PAL (Standard Gamut)"), qsTr("ITU-R Rec. BT.709 (Standard Gamut)"), qsTr("ITU-R Rec. BT.470 M (Standard Gamut)"), qsTr("EBU Tech. 3213-E (Standard Gamut)"), qsTr("ITU-R Rec. BT.2020 (Wide Gamut)"), qsTr("Apple RGB (Wide Gamut)"), qsTr("Adobe RGB (Wide Gamut)"), qsTr("ProPhoto RGB (Wide Gamut)"), qsTr("CIE 1931 RGB primaries (Wide Gamut)"), qsTr("DCI-P3 (Wide Gamut)"), qsTr("DCI-P3 with D65 white point (Wide Gamut)"), qsTr("Panasonic V-Gamut (Wide Gamut)"), qsTr("Sony S-Gamut (Wide Gamut)"), qsTr("Traditional film primaries with Illuminant C (Wide Gamut)"), qsTr("ACES Primaries #0 (Wide Gamut)"), qsTr("ACES Primaries #1 (Wide Gamut)")]
            currentIndex: Chiaki.settings.displayTargetPrim
            onActivated: (index) => Chiaki.settings.displayTargetPrim = index
        }

        S.SettingCombo {
            title: qsTr("Gamma or HDR curve of the screen")
            defaultText: qsTr("Auto")
            comboWidth: 480
            model: [qsTr("Auto"), qsTr("ITU-R Rec. BT.1886 (SDR)"), qsTr("IEC 61966-2-4 sRGB (SDR)"), qsTr("Linear light content (SDR)"), qsTr("Pure power gamma 1.8 (SDR)"), qsTr("Pure power gamma 2.0 (SDR)"), qsTr("Pure power gamma 2.2 (SDR)"), qsTr("Pure power gamma 2.4 (SDR)"), qsTr("Pure power gamma 2.6 (SDR)"), qsTr("Pure power gamma 2.8 (SDR)"), qsTr("ProPhoto RGB (SDR)"), qsTr("Digital Cinema Distribution Master (SDR)"), qsTr("ITU-R BT.2100 PQ / SMPTE ST2048 (HDR)"), qsTr("ITU-R BT.2100 HLG / ARIB STD-B67 (HDR)"), qsTr("Panasonic V-Log (HDR)"), qsTr("Sony S-Log1 (HDR)"), qsTr("Sony S-Log2 (HDR)")]
            currentIndex: Chiaki.settings.displayTargetTrc
            onActivated: (index) => Chiaki.settings.displayTargetTrc = index
        }

        S.SettingCombo {
            id: targetPeakChoice
            title: qsTr("Peak brightness of the screen")
            defaultText: qsTr("Auto")
            model: [qsTr("Auto"), qsTr("Numeric Value")]
            currentIndex: Chiaki.settings.displayTargetPeak == 0 ? 0 : 1
            onActivated: (index) => Chiaki.settings.displayTargetPeak = index === 0 ? 0 : 1000
        }

        S.SettingSlider {
            visible: targetPeakChoice.currentIndex === 1
            title: qsTr("Peak brightness")
            defaultText: qsTr("%1 nits").arg(1000)
            from: 10
            to: 10000
            stepSize: 10
            value: Chiaki.settings.displayTargetPeak
            valueText: qsTr("%1 nits").arg(Chiaki.settings.displayTargetPeak)
            onMoved: (value) => Chiaki.settings.displayTargetPeak = value
        }

        S.SettingCombo {
            id: targetContrastChoice
            title: qsTr("Contrast of the screen")
            defaultText: qsTr("Auto")
            model: [qsTr("Auto"), qsTr("Infinity"), qsTr("Numeric Value")]
            currentIndex: Chiaki.settings.displayTargetContrast === 0 ? 0 : Chiaki.settings.displayTargetContrast === -1 ? 1 : 2
            onActivated: (index) => Chiaki.settings.displayTargetContrast = [0, -1, 1000][index]
        }

        S.SettingSlider {
            id: contrast
            visible: targetContrastChoice.currentIndex === 2
            title: qsTr("Contrast")
            defaultText: "1000"
            // Fine steps where little makes a difference and coarse ones further up
            readonly property var steps: {
                const list = [];
                for (let decade = 10; decade < 1000000; decade *= 10)
                    for (const step of [1, 1.5, 2, 3, 5, 7])
                        list.push(decade * step);
                return list.concat(1000000);
            }
            // A value from elsewhere stays what it is, and the next step is the one beside it
            function place(contrast) {
                const above = steps.findIndex(step => step >= contrast);
                if (above < 0)
                    return steps.length - 1;
                return above === 0 || steps[above] === contrast ? above : above - 0.5;
            }
            from: 0
            to: steps.length - 1
            stepSize: 1
            value: place(Chiaki.settings.displayTargetContrast)
            valueText: Chiaki.settings.displayTargetContrast
            onMoved: (value) => Chiaki.settings.displayTargetContrast = steps[Math.round(value)]
        }
    }
}
