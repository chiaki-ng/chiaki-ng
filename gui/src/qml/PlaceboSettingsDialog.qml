import QtQuick
import QtQuick.Layouts

import org.streetpea.chiaking

import "settings" as S

DialogView {
    id: dialog
    property string options_url: ""
    property var colorMappingOpener: () => root.showPlaceboColorMappingDialog()
    title: qsTr("Custom Quality")
    buttonVisible: false

    function openDocumentation() {
        if (!options_url)
            options_url = Chiaki.openPlaceboOptionsLink();
        link.selectAll();
        link.copy();
    }

    recover: () => pages.children[bar.currentIndex]?.recover()
    Keys.onPressed: (event) => bar.handleKey(event)

    Item {
        TextEdit {
            id: link
            visible: false
            text: dialog.options_url
        }

        DialogTabs {
            id: bar
            dialog: dialog
            anchors.leftMargin: dialog.side
            anchors.rightMargin: dialog.side
            names: [qsTr("Config"), qsTr("Scaling"), qsTr("Deinterlace"), qsTr("Debanding"), qsTr("Sigmoidization"), qsTr("Color"), qsTr("Peak Detection"), qsTr("Color Mapping")]
        }

        StackLayout {
            id: pages
            anchors {
                top: bar.bottom
                left: parent.left
                right: parent.right
                bottom: parent.bottom
                topMargin: 10
            }
            currentIndex: bar.currentIndex
            // Also changes while the closed dialog is taken apart
            onCurrentIndexChanged: if (enabled) children[currentIndex]?.enter()

            DialogPage {
                // Config
                S.SettingButton {
                    title: qsTr("Documentation of these options")
                    detail: options_url ? qsTr("If no page opened, open the copied link in a web browser") : ""
                    text: options_url ? qsTr("Copy Link") : qsTr("Open")
                    onClicked: dialog.openDocumentation()
                }

                S.SettingButton {
                    title: qsTr("Save these options to a file")
                    text: qsTr("Export")
                    onClicked: Chiaki.settings.exportPlaceboSettings()
                }

                S.SettingButton {
                    title: qsTr("Read these options from a file")
                    text: qsTr("Import")
                    onClicked: Chiaki.settings.importPlaceboSettings()
                }
            }

            DialogPage {
                // Scaling
                S.SettingCombo {
                    title: qsTr("Upscaler")
                    defaultText: qsTr("EwaLanczos")
                    model: [qsTr("Custom"), qsTr("Nearest"), qsTr("Bilinear"), qsTr("Oversample"), qsTr("Bicubic"), qsTr("Gaussian"), qsTr("Catmull Rom"), qsTr("Lanczos"), qsTr("EwaLanczos"), qsTr("EwaLanczosSharp"), qsTr("EwaLanczosSharpest"), qsTr("FSR"), qsTr("FSRCNNX x2 8-0-4-1"), qsTr("FSRCNNX x2 16-0-4-1")]
                    currentIndex: Chiaki.settings.placeboUpscaler
                    onActivated: (index) => Chiaki.settings.placeboUpscaler = index
                }

                S.SettingCombo {
                    title: qsTr("Plane Upscaler")
                    defaultText: qsTr("Chosen Upscaler")
                    model: [qsTr("Chosen Upscaler"), qsTr("Nearest"), qsTr("Bilinear"), qsTr("Oversample"), qsTr("Bicubic"), qsTr("Gaussian"), qsTr("Catmull Rom"), qsTr("Lanczos"), qsTr("EwaLanczos"), qsTr("EwaLanczosSharp"), qsTr("EwaLanczosSharpest")]
                    currentIndex: Chiaki.settings.placeboPlaneUpscaler
                    onActivated: (index) => Chiaki.settings.placeboPlaneUpscaler = index
                }

                S.SettingCombo {
                    title: qsTr("Downscaler")
                    defaultText: qsTr("Hermite")
                    model: [qsTr("Custom"), qsTr("Box"), qsTr("Hermite"), qsTr("Bilinear"), qsTr("Bicubic"), qsTr("Gaussian"), qsTr("Catmull Rom"), qsTr("Mitchell"), qsTr("Lanczos")]
                    currentIndex: Chiaki.settings.placeboDownscaler
                    onActivated: (index) => Chiaki.settings.placeboDownscaler = index
                }

                S.SettingCombo {
                    title: qsTr("Plane Downscaler")
                    defaultText: qsTr("Chosen Downscaler")
                    model: [qsTr("Chosen Downscaler"), qsTr("Box"), qsTr("Hermite"), qsTr("Bilinear"), qsTr("Bicubic"), qsTr("Gaussian"), qsTr("Catmull Rom"), qsTr("Mitchell"), qsTr("Lanczos")]
                    currentIndex: Chiaki.settings.placeboPlaneDownscaler
                    onActivated: (index) => Chiaki.settings.placeboPlaneDownscaler = index
                }

                S.SettingSlider {
                    title: qsTr("Anti-ringing Strength")
                    defaultText: "0.00"
                    from: 0.00
                    to: 1.00
                    stepSize: 0.01
                    value: Chiaki.settings.placeboAntiringingStrength
                    valueText: Chiaki.settings.placeboAntiringingStrength.toFixed(2)
                    onMoved: (value) => Chiaki.settings.placeboAntiringingStrength = value
                }
            }

            DialogPage {
                // Deinterlace
                S.SettingCheck {
                    title: qsTr("Enable Deinterlace")
                    defaultText: qsTr("Off")
                    checked: Chiaki.settings.placeboDeinterlaceEnabled
                    onToggled: (checked) => Chiaki.settings.placeboDeinterlaceEnabled = checked
                }

                S.SettingCombo {
                    visible: Chiaki.settings.placeboDeinterlaceEnabled
                    title: qsTr("Preset")
                    defaultText: qsTr("Default")
                    model: [qsTr("Default")]
                    currentIndex: Chiaki.settings.placeboDeinterlacePreset
                    onActivated: (index) => Chiaki.settings.placeboDeinterlacePreset = index
                }

                S.SettingCombo {
                    visible: Chiaki.settings.placeboDeinterlaceEnabled
                    title: qsTr("Algorithm")
                    defaultText: qsTr("Yadif")
                    model: [qsTr("Weave"), qsTr("Bob"), qsTr("Yadif"), qsTr("Bwdif")]
                    currentIndex: Chiaki.settings.placeboDeinterlaceAlgorithm
                    onActivated: (index) => Chiaki.settings.placeboDeinterlaceAlgorithm = index
                }

                S.SettingCheck {
                    visible: Chiaki.settings.placeboDeinterlaceEnabled
                    title: qsTr("Skip spatial check")
                    defaultText: qsTr("Off")
                    checked: Chiaki.settings.placeboDeinterlaceSkipSpatial
                    onToggled: (checked) => Chiaki.settings.placeboDeinterlaceSkipSpatial = checked
                }
            }

            DialogPage {
                // Debanding
                S.SettingCheck {
                    title: qsTr("Enable Debanding")
                    defaultText: qsTr("On")
                    checked: Chiaki.settings.placeboDebandEnabled
                    onToggled: (checked) => Chiaki.settings.placeboDebandEnabled = checked
                }

                S.SettingCombo {
                    visible: Chiaki.settings.placeboDebandEnabled
                    title: qsTr("Deband Preset")
                    defaultText: qsTr("Custom")
                    model: [qsTr("Custom"), qsTr("Default")]
                    currentIndex: Chiaki.settings.placeboDebandPreset
                    onActivated: (index) => Chiaki.settings.placeboDebandPreset = index
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboDebandEnabled && (Chiaki.settings.placeboDebandPreset == 0)
                    title: qsTr("Deband Iterations")
                    defaultText: "1"
                    from: 0
                    to: 16
                    stepSize: 1
                    value: Chiaki.settings.placeboDebandIterations
                    onMoved: (value) => Chiaki.settings.placeboDebandIterations = value
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboDebandEnabled && (Chiaki.settings.placeboDebandPreset == 0)
                    title: qsTr("Deband Threshold")
                    defaultText: "3.0"
                    from: 0.0
                    to: 1000.0
                    stepSize: 0.1
                    value: Chiaki.settings.placeboDebandThreshold
                    valueText: Chiaki.settings.placeboDebandThreshold.toFixed(1)
                    onMoved: (value) => Chiaki.settings.placeboDebandThreshold = value
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboDebandEnabled && (Chiaki.settings.placeboDebandPreset == 0)
                    title: qsTr("Deband Radius")
                    defaultText: "16.0"
                    from: 0.0
                    to: 1000.0
                    stepSize: 0.1
                    value: Chiaki.settings.placeboDebandRadius
                    valueText: Chiaki.settings.placeboDebandRadius.toFixed(1)
                    onMoved: (value) => Chiaki.settings.placeboDebandRadius = value
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboDebandEnabled && (Chiaki.settings.placeboDebandPreset == 0)
                    title: qsTr("Deband Grain")
                    defaultText: "4.0"
                    from: 0.0
                    to: 1000.0
                    stepSize: 0.1
                    value: Chiaki.settings.placeboDebandGrain
                    valueText: Chiaki.settings.placeboDebandGrain.toFixed(1)
                    onMoved: (value) => Chiaki.settings.placeboDebandGrain = value
                }
            }

            DialogPage {
                // Sigmoidization
                S.SettingCheck {
                    title: qsTr("Enable Sigmoidization")
                    defaultText: qsTr("On")
                    checked: Chiaki.settings.placeboSigmoidEnabled
                    onToggled: (checked) => Chiaki.settings.placeboSigmoidEnabled = checked
                }

                S.SettingCombo {
                    visible: Chiaki.settings.placeboSigmoidEnabled
                    title: qsTr("Sigmoid Preset")
                    defaultText: qsTr("Custom")
                    model: [qsTr("Custom"), qsTr("Default")]
                    currentIndex: Chiaki.settings.placeboSigmoidPreset
                    onActivated: (index) => Chiaki.settings.placeboSigmoidPreset = index
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboSigmoidEnabled && (Chiaki.settings.placeboSigmoidPreset == 0)
                    title: qsTr("Sigmoid Center")
                    defaultText: "0.75"
                    from: 0.00
                    to: 1.00
                    stepSize: 0.01
                    value: Chiaki.settings.placeboSigmoidCenter
                    valueText: Chiaki.settings.placeboSigmoidCenter.toFixed(2)
                    onMoved: (value) => Chiaki.settings.placeboSigmoidCenter = value
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboSigmoidEnabled && (Chiaki.settings.placeboSigmoidPreset == 0)
                    title: qsTr("Sigmoid Slope")
                    defaultText: "6.5"
                    from: 1.0
                    to: 20.0
                    stepSize: 0.1
                    value: Chiaki.settings.placeboSigmoidSlope
                    valueText: Chiaki.settings.placeboSigmoidSlope.toFixed(1)
                    onMoved: (value) => Chiaki.settings.placeboSigmoidSlope = value
                }
            }

            DialogPage {
                // Color
                S.SettingCheck {
                    title: qsTr("Enable Color Adjustment")
                    defaultText: qsTr("On")
                    checked: Chiaki.settings.placeboColorAdjustmentEnabled
                    onToggled: (checked) => Chiaki.settings.placeboColorAdjustmentEnabled = checked
                }

                S.SettingCombo {
                    visible: Chiaki.settings.placeboColorAdjustmentEnabled
                    title: qsTr("Color Adjustment Preset")
                    defaultText: qsTr("Custom")
                    model: [qsTr("Custom"), qsTr("Neutral")]
                    currentIndex: Chiaki.settings.placeboColorAdjustmentPreset
                    onActivated: (index) => Chiaki.settings.placeboColorAdjustmentPreset = index
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboColorAdjustmentEnabled && (Chiaki.settings.placeboColorAdjustmentPreset == 0)
                    title: qsTr("Brightness")
                    defaultText: "0.00"
                    from: -1.00
                    to: 1.00
                    stepSize: 0.01
                    value: Chiaki.settings.placeboColorAdjustmentBrightness
                    valueText: Chiaki.settings.placeboColorAdjustmentBrightness.toFixed(2)
                    onMoved: (value) => Chiaki.settings.placeboColorAdjustmentBrightness = value
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboColorAdjustmentEnabled && (Chiaki.settings.placeboColorAdjustmentPreset == 0)
                    title: qsTr("Contrast")
                    defaultText: "1.0"
                    from: 0.0
                    to: 100.0
                    stepSize: 0.1
                    value: Chiaki.settings.placeboColorAdjustmentContrast
                    valueText: Chiaki.settings.placeboColorAdjustmentContrast.toFixed(1)
                    onMoved: (value) => Chiaki.settings.placeboColorAdjustmentContrast = value
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboColorAdjustmentEnabled && (Chiaki.settings.placeboColorAdjustmentPreset == 0)
                    title: qsTr("Saturation")
                    defaultText: "1.0"
                    from: 0.0
                    to: 100.0
                    stepSize: 0.1
                    value: Chiaki.settings.placeboColorAdjustmentSaturation
                    valueText: Chiaki.settings.placeboColorAdjustmentSaturation.toFixed(1)
                    onMoved: (value) => Chiaki.settings.placeboColorAdjustmentSaturation = value
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboColorAdjustmentEnabled && (Chiaki.settings.placeboColorAdjustmentPreset == 0)
                    title: qsTr("Hue")
                    defaultText: "0.00"
                    from: 0.00
                    to: 6.28
                    stepSize: 0.01
                    value: Chiaki.settings.placeboColorAdjustmentHue
                    valueText: Chiaki.settings.placeboColorAdjustmentHue.toFixed(2)
                    onMoved: (value) => Chiaki.settings.placeboColorAdjustmentHue = value
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboColorAdjustmentEnabled && (Chiaki.settings.placeboColorAdjustmentPreset == 0)
                    title: qsTr("Gamma")
                    defaultText: "1.0"
                    from: 0.0
                    to: 100.0
                    stepSize: 0.1
                    value: Chiaki.settings.placeboColorAdjustmentGamma
                    valueText: Chiaki.settings.placeboColorAdjustmentGamma.toFixed(1)
                    onMoved: (value) => Chiaki.settings.placeboColorAdjustmentGamma = value
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboColorAdjustmentEnabled && (Chiaki.settings.placeboColorAdjustmentPreset == 0)
                    title: qsTr("Temperature")
                    defaultText: "0.000"
                    from: -1.143
                    to: 5.286
                    stepSize: 0.001
                    value: Chiaki.settings.placeboColorAdjustmentTemperature
                    valueText: Chiaki.settings.placeboColorAdjustmentTemperature.toFixed(3)
                    onMoved: (value) => Chiaki.settings.placeboColorAdjustmentTemperature = value
                }
            }

            DialogPage {
                // Peak Detection
                S.SettingCheck {
                    title: qsTr("Enable HDR Peak Detection")
                    defaultText: qsTr("On")
                    checked: Chiaki.settings.placeboPeakDetectionEnabled
                    onToggled: (checked) => Chiaki.settings.placeboPeakDetectionEnabled = checked
                }

                S.SettingCombo {
                    visible: Chiaki.settings.placeboPeakDetectionEnabled
                    title: qsTr("Peak Detection Preset")
                    defaultText: qsTr("High Quality")
                    model: [qsTr("Custom"), qsTr("Default"), qsTr("High Quality")]
                    currentIndex: Chiaki.settings.placeboPeakDetectionPreset
                    onActivated: (index) => Chiaki.settings.placeboPeakDetectionPreset = index
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboPeakDetectionEnabled && (Chiaki.settings.placeboPeakDetectionPreset == 0)
                    title: qsTr("Peak Smoothing Period")
                    defaultText: "20.0"
                    from: 0.0
                    to: 1000.0
                    stepSize: 0.1
                    value: Chiaki.settings.placeboPeakDetectionPeakSmoothingPeriod
                    valueText: Chiaki.settings.placeboPeakDetectionPeakSmoothingPeriod.toFixed(1)
                    onMoved: (value) => Chiaki.settings.placeboPeakDetectionPeakSmoothingPeriod = value
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboPeakDetectionEnabled && (Chiaki.settings.placeboPeakDetectionPreset == 0)
                    title: qsTr("Scene Threshold Low")
                    defaultText: "1.0"
                    from: 0.0
                    to: 100.0
                    stepSize: 0.1
                    value: Chiaki.settings.placeboPeakDetectionSceneThresholdLow
                    valueText: Chiaki.settings.placeboPeakDetectionSceneThresholdLow.toFixed(1)
                    onMoved: (value) => Chiaki.settings.placeboPeakDetectionSceneThresholdLow = value
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboPeakDetectionEnabled && (Chiaki.settings.placeboPeakDetectionPreset == 0)
                    title: qsTr("Scene Threshold High")
                    defaultText: "3.0"
                    from: 0.0
                    to: 100.0
                    stepSize: 0.1
                    value: Chiaki.settings.placeboPeakDetectionSceneThresholdHigh
                    valueText: Chiaki.settings.placeboPeakDetectionSceneThresholdHigh.toFixed(1)
                    onMoved: (value) => Chiaki.settings.placeboPeakDetectionSceneThresholdHigh = value
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboPeakDetectionEnabled && (Chiaki.settings.placeboPeakDetectionPreset == 0)
                    title: qsTr("Peak Percentile")
                    defaultText: "99.995"
                    from: 0.0
                    to: 100.0
                    stepSize: 0.001
                    value: Chiaki.settings.placeboPeakDetectionPeakPercentile
                    valueText: Chiaki.settings.placeboPeakDetectionPeakPercentile.toFixed(3)
                    onMoved: (value) => Chiaki.settings.placeboPeakDetectionPeakPercentile = value
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboPeakDetectionEnabled && (Chiaki.settings.placeboPeakDetectionPreset == 0)
                    title: qsTr("Black Cutoff")
                    defaultText: "1.0"
                    from: 0.0
                    to: 100.0
                    stepSize: 0.1
                    value: Chiaki.settings.placeboPeakDetectionBlackCutoff
                    valueText: Chiaki.settings.placeboPeakDetectionBlackCutoff.toFixed(1)
                    onMoved: (value) => Chiaki.settings.placeboPeakDetectionBlackCutoff = value
                }

                S.SettingCheck {
                    visible: Chiaki.settings.placeboPeakDetectionEnabled && (Chiaki.settings.placeboPeakDetectionPreset == 0)
                    title: qsTr("Enable 1-Frame Delayed Peak")
                    defaultText: qsTr("Off")
                    checked: Chiaki.settings.placeboPeakDetectionAllowDelayedPeak
                    onToggled: (checked) => Chiaki.settings.placeboPeakDetectionAllowDelayedPeak = checked
                }
            }

            DialogPage {
                // Color Mapping
                S.SettingCheck {
                    title: qsTr("Use Color Mapping Settings")
                    defaultText: qsTr("On")
                    checked: Chiaki.settings.placeboColorMappingEnabled
                    onToggled: (checked) => Chiaki.settings.placeboColorMappingEnabled = checked
                }

                S.SettingCombo {
                    visible: Chiaki.settings.placeboColorMappingEnabled
                    title: qsTr("Color Mapping Preset")
                    defaultText: qsTr("High Quality")
                    model: [qsTr("Custom"), qsTr("Default"), qsTr("High Quality")]
                    currentIndex: Chiaki.settings.placeboColorMappingPreset
                    onActivated: (index) => Chiaki.settings.placeboColorMappingPreset = index
                }

                S.SettingButton {
                    visible: Chiaki.settings.placeboColorMappingEnabled && Chiaki.settings.placeboColorMappingPreset == 0
                    title: qsTr("Color Mapping Settings")
                    text: qsTr("Open")
                    onClicked: dialog.colorMappingOpener()
                }
            }
        }
    }
}
