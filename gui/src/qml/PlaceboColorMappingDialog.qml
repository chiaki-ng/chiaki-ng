import QtQuick
import QtQuick.Layouts

import org.streetpea.chiaking

import "settings" as S

DialogView {
    enum GamutMappingFunction {
        Clip,
        Perceptual,
        SoftClip,
        Relative,
        Saturation,
        Absolute,
        Desaturate,
        Darken,
        Highlight,
        Linear
    }
    enum ToneMappingFunction {
        Clip,
        Spline,
        St209440,
        St209410,
        Bt2390,
        Bt2446a,
        Reinhard,
        Mobius,
        Hable,
        Gamma,
        Linear,
        LinearLight
    }
    id: dialog
    title: qsTr("Color Mapping")
    buttonVisible: false
    recover: () => pages.children[bar.currentIndex]?.recover()
    Keys.onPressed: (event) => bar.handleKey(event)

    Item {
        DialogTabs {
            id: bar
            dialog: dialog
            anchors.leftMargin: dialog.side
            anchors.rightMargin: dialog.side
            names: [qsTr("Gamut Mapping 1"), qsTr("Gamut Mapping 2"), qsTr("Tone-mapping 1"), qsTr("Tone-mapping 2"), qsTr("Tone-mapping 3")]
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
                // Gamut Mapping 1
                S.SettingCombo {
                    title: qsTr("Gamut Mapping Function")
                    defaultText: qsTr("Perceptual")
                    model: [qsTr("Clip"), qsTr("Perceptual"), qsTr("Soft Clip"), qsTr("Relative"), qsTr("Saturation"), qsTr("Absolute"), qsTr("Desaturate"), qsTr("Darken"), qsTr("Highlight"), qsTr("Linear")]
                    currentIndex: Chiaki.settings.placeboGamutMappingFunction
                    onActivated: (index) => Chiaki.settings.placeboGamutMappingFunction = index
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboGamutMappingFunction == PlaceboColorMappingDialog.GamutMappingFunction.Perceptual
                    title: qsTr("Perceptual Deadzone")
                    defaultText: "0.30"
                    from: 0.00
                    to: 1.00
                    stepSize: 0.01
                    value: Chiaki.settings.placeboGamutMappingPerceptualDeadzone
                    valueText: Chiaki.settings.placeboGamutMappingPerceptualDeadzone.toFixed(2)
                    onMoved: (value) => Chiaki.settings.placeboGamutMappingPerceptualDeadzone = value
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboGamutMappingFunction == PlaceboColorMappingDialog.GamutMappingFunction.Perceptual
                    title: qsTr("Perceptual Strength")
                    defaultText: "0.80"
                    from: 0.00
                    to: 1.00
                    stepSize: 0.01
                    value: Chiaki.settings.placeboGamutMappingPerceptualStrength
                    valueText: Chiaki.settings.placeboGamutMappingPerceptualStrength.toFixed(2)
                    onMoved: (value) => Chiaki.settings.placeboGamutMappingPerceptualStrength = value
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboGamutMappingFunction == PlaceboColorMappingDialog.GamutMappingFunction.Relative || Chiaki.settings.placeboGamutMappingFunction == PlaceboColorMappingDialog.GamutMappingFunction.Absolute || Chiaki.settings.placeboGamutMappingFunction == PlaceboColorMappingDialog.GamutMappingFunction.Darken
                    title: qsTr("Colorimetric Gamma")
                    defaultText: "1.80"
                    from: 0.00
                    to: 10.00
                    stepSize: 0.01
                    value: Chiaki.settings.placeboGamutMappingColorimetricGamma
                    valueText: Chiaki.settings.placeboGamutMappingColorimetricGamma.toFixed(2)
                    onMoved: (value) => Chiaki.settings.placeboGamutMappingColorimetricGamma = value
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboGamutMappingFunction == PlaceboColorMappingDialog.GamutMappingFunction.Perceptual || Chiaki.settings.placeboGamutMappingFunction == PlaceboColorMappingDialog.GamutMappingFunction.SoftClip
                    title: qsTr("Soft Clip Knee")
                    defaultText: "0.70"
                    from: 0.00
                    to: 1.00
                    stepSize: 0.01
                    value: Chiaki.settings.placeboGamutMappingSoftClipKnee
                    valueText: Chiaki.settings.placeboGamutMappingSoftClipKnee.toFixed(2)
                    onMoved: (value) => Chiaki.settings.placeboGamutMappingSoftClipKnee = value
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboGamutMappingFunction == PlaceboColorMappingDialog.GamutMappingFunction.SoftClip
                    title: qsTr("Soft Clip Desaturation")
                    defaultText: "0.35"
                    from: 0.00
                    to: 1.00
                    stepSize: 0.01
                    value: Chiaki.settings.placeboGamutMappingSoftClipDesat
                    valueText: Chiaki.settings.placeboGamutMappingSoftClipDesat.toFixed(2)
                    onMoved: (value) => Chiaki.settings.placeboGamutMappingSoftClipDesat = value
                }
            }

            DialogPage {
                // Gamut Mapping 2
                S.SettingSlider {
                    title: qsTr("LUT 3D Size I")
                    defaultText: "48"
                    from: 0
                    to: 1024
                    stepSize: 1
                    value: Chiaki.settings.placeboGamutMappingLut3dSizeI
                    onMoved: (value) => Chiaki.settings.placeboGamutMappingLut3dSizeI = value
                }

                S.SettingSlider {
                    title: qsTr("LUT 3D Size C")
                    defaultText: "32"
                    from: 0
                    to: 1024
                    stepSize: 1
                    value: Chiaki.settings.placeboGamutMappingLut3dSizeC
                    onMoved: (value) => Chiaki.settings.placeboGamutMappingLut3dSizeC = value
                }

                S.SettingSlider {
                    title: qsTr("LUT 3D Size h")
                    defaultText: "256"
                    from: 0
                    to: 1024
                    stepSize: 1
                    value: Chiaki.settings.placeboGamutMappingLut3dSizeH
                    onMoved: (value) => Chiaki.settings.placeboGamutMappingLut3dSizeH = value
                }

                S.SettingCheck {
                    title: qsTr("Enable Tricubic Interpolation for 3DLUTs")
                    defaultText: qsTr("Off")
                    checked: Chiaki.settings.placeboGamutMappingLut3dTricubicEnabled
                    onToggled: (checked) => Chiaki.settings.placeboGamutMappingLut3dTricubicEnabled = checked
                }

                S.SettingCheck {
                    title: qsTr("Enable Gamut Expansion")
                    defaultText: qsTr("Off")
                    checked: Chiaki.settings.placeboGamutMappingGamutExpansionEnabled
                    onToggled: (checked) => Chiaki.settings.placeboGamutMappingGamutExpansionEnabled = checked
                }
            }

            DialogPage {
                // Tone-mapping 1
                S.SettingCombo {
                    title: qsTr("Tone-mapping Function")
                    defaultText: qsTr("Spline")
                    model: [qsTr("Clip"), qsTr("Spline"), qsTr("St2094-40"), qsTr("St-2094-10"), qsTr("Bt2390"), qsTr("Bt2446a"), qsTr("Reinhard"), qsTr("Mobius"), qsTr("Hable"), qsTr("Gamma"), qsTr("Linear"), qsTr("Linear Light")]
                    currentIndex: Chiaki.settings.placeboToneMappingFunction
                    onActivated: (index) => Chiaki.settings.placeboToneMappingFunction = index
                }

                S.SettingSlider {
                    id: kneeadaptation
                    visible: Chiaki.settings.placeboToneMappingFunction == PlaceboColorMappingDialog.ToneMappingFunction.Spline || Chiaki.settings.placeboToneMappingFunction == PlaceboColorMappingDialog.ToneMappingFunction.St209440 || Chiaki.settings.placeboToneMappingFunction == PlaceboColorMappingDialog.ToneMappingFunction.St209410
                    title: qsTr("Knee Adaptation")
                    defaultText: "0.40"
                    from: 0.00
                    to: 1.00
                    stepSize: 0.01
                    value: Chiaki.settings.placeboToneMappingKneeAdaptation
                    valueText: Chiaki.settings.placeboToneMappingKneeAdaptation.toFixed(2)
                    onMoved: (value) => Chiaki.settings.placeboToneMappingKneeAdaptation = value
                }

                S.SettingSlider {
                    visible: kneeadaptation.visible
                    title: qsTr("Knee Minimum")
                    defaultText: "0.10"
                    from: 0.00
                    to: 0.50
                    stepSize: 0.01
                    value: Chiaki.settings.placeboToneMappingKneeMinimum
                    valueText: Chiaki.settings.placeboToneMappingKneeMinimum.toFixed(2)
                    onMoved: (value) => Chiaki.settings.placeboToneMappingKneeMinimum = value
                }

                S.SettingSlider {
                    visible: kneeadaptation.visible
                    title: qsTr("Knee Maximum")
                    defaultText: "0.80"
                    from: 0.50
                    to: 1.00
                    stepSize: 0.01
                    value: Chiaki.settings.placeboToneMappingKneeMaximum
                    valueText: Chiaki.settings.placeboToneMappingKneeMaximum.toFixed(2)
                    onMoved: (value) => Chiaki.settings.placeboToneMappingKneeMaximum = value
                }

                S.SettingSlider {
                    title: qsTr("Knee Default")
                    defaultText: "0.40"
                    from: 0.00
                    to: 1.00
                    stepSize: 0.01
                    value: Chiaki.settings.placeboToneMappingKneeDefault
                    valueText: Chiaki.settings.placeboToneMappingKneeDefault.toFixed(2)
                    onMoved: (value) => Chiaki.settings.placeboToneMappingKneeDefault = value
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboToneMappingFunction == PlaceboColorMappingDialog.ToneMappingFunction.Bt2390
                    title: qsTr("Knee Offset")
                    defaultText: "1.00"
                    from: 0.50
                    to: 2.00
                    stepSize: 0.01
                    value: Chiaki.settings.placeboToneMappingKneeOffset
                    valueText: Chiaki.settings.placeboToneMappingKneeOffset.toFixed(2)
                    onMoved: (value) => Chiaki.settings.placeboToneMappingKneeOffset = value
                }
            }

            DialogPage {
                // Tone-mapping 2
                empty: !((Chiaki.settings.placeboToneMappingFunction == PlaceboColorMappingDialog.ToneMappingFunction.Spline) || (Chiaki.settings.placeboToneMappingFunction == PlaceboColorMappingDialog.ToneMappingFunction.Reinhard) || (Chiaki.settings.placeboToneMappingFunction == PlaceboColorMappingDialog.ToneMappingFunction.Mobius || Chiaki.settings.placeboToneMappingFunction == PlaceboColorMappingDialog.ToneMappingFunction.Gamma) || (Chiaki.settings.placeboToneMappingFunction == PlaceboColorMappingDialog.ToneMappingFunction.Linear || Chiaki.settings.placeboToneMappingFunction == PlaceboColorMappingDialog.ToneMappingFunction.LinearLight))
                S.SettingSlider {
                    visible: Chiaki.settings.placeboToneMappingFunction == PlaceboColorMappingDialog.ToneMappingFunction.Spline
                    title: qsTr("Slope Tuning")
                    defaultText: "1.5"
                    from: 0.0
                    to: 10.0
                    stepSize: 0.1
                    value: Chiaki.settings.placeboToneMappingSlopeTuning
                    valueText: Chiaki.settings.placeboToneMappingSlopeTuning.toFixed(1)
                    onMoved: (value) => Chiaki.settings.placeboToneMappingSlopeTuning = value
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboToneMappingFunction == PlaceboColorMappingDialog.ToneMappingFunction.Spline
                    title: qsTr("Slope Offset")
                    defaultText: "0.20"
                    from: 0.00
                    to: 1.00
                    stepSize: 0.01
                    value: Chiaki.settings.placeboToneMappingSlopeOffset
                    valueText: Chiaki.settings.placeboToneMappingSlopeOffset.toFixed(2)
                    onMoved: (value) => Chiaki.settings.placeboToneMappingSlopeOffset = value
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboToneMappingFunction == PlaceboColorMappingDialog.ToneMappingFunction.Spline
                    title: qsTr("Spline Contrast")
                    defaultText: "0.50"
                    from: 0.00
                    to: 1.50
                    stepSize: 0.01
                    value: Chiaki.settings.placeboToneMappingSplineContrast
                    valueText: Chiaki.settings.placeboToneMappingSplineContrast.toFixed(2)
                    onMoved: (value) => Chiaki.settings.placeboToneMappingSplineContrast = value
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboToneMappingFunction == PlaceboColorMappingDialog.ToneMappingFunction.Reinhard
                    title: qsTr("Reinhard Contrast")
                    defaultText: "0.50"
                    from: 0.00
                    to: 1.00
                    stepSize: 0.01
                    value: Chiaki.settings.placeboToneMappingReinhardContrast
                    valueText: Chiaki.settings.placeboToneMappingReinhardContrast.toFixed(2)
                    onMoved: (value) => Chiaki.settings.placeboToneMappingReinhardContrast = value
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboToneMappingFunction == PlaceboColorMappingDialog.ToneMappingFunction.Mobius || Chiaki.settings.placeboToneMappingFunction == PlaceboColorMappingDialog.ToneMappingFunction.Gamma
                    title: qsTr("Linear Knee")
                    defaultText: "0.3"
                    from: 0.00
                    to: 1.00
                    stepSize: 0.01
                    value: Chiaki.settings.placeboToneMappingLinearKnee
                    valueText: Chiaki.settings.placeboToneMappingLinearKnee.toFixed(2)
                    onMoved: (value) => Chiaki.settings.placeboToneMappingLinearKnee = value
                }

                S.SettingSlider {
                    visible: Chiaki.settings.placeboToneMappingFunction == PlaceboColorMappingDialog.ToneMappingFunction.Linear || Chiaki.settings.placeboToneMappingFunction == PlaceboColorMappingDialog.ToneMappingFunction.LinearLight
                    title: qsTr("Exposure")
                    defaultText: "1.0"
                    from: 0.0
                    to: 10.0
                    stepSize: 0.1
                    value: Chiaki.settings.placeboToneMappingExposure
                    valueText: Chiaki.settings.placeboToneMappingExposure.toFixed(1)
                    onMoved: (value) => Chiaki.settings.placeboToneMappingExposure = value
                }
            }

            DialogPage {
                // Tone-mapping 3
                S.SettingCheck {
                    title: qsTr("Enable Inverse Tone-mapping")
                    defaultText: qsTr("Off")
                    checked: Chiaki.settings.placeboToneMappingInverseToneMappingEnabled
                    onToggled: (checked) => Chiaki.settings.placeboToneMappingInverseToneMappingEnabled = checked
                }

                S.SettingCombo {
                    title: qsTr("Tone-mapping Metadata")
                    defaultText: qsTr("Any")
                    model: [qsTr("Any"), qsTr("None"), qsTr("HDR10"), qsTr("HDR10 Plus"), qsTr("Cie_y")]
                    currentIndex: Chiaki.settings.placeboToneMappingMetadata
                    onActivated: (index) => Chiaki.settings.placeboToneMappingMetadata = index
                }

                S.SettingSlider {
                    title: qsTr("Tone LUT Size")
                    defaultText: "256"
                    from: 0
                    to: 4096
                    stepSize: 1
                    value: Chiaki.settings.placeboToneMappingToneLutSize
                    onMoved: (value) => Chiaki.settings.placeboToneMappingToneLutSize = value
                }

                S.SettingSlider {
                    title: qsTr("Contrast Recovery")
                    defaultText: "0.30"
                    from: 0.00
                    to: 2.00
                    stepSize: 0.01
                    value: Chiaki.settings.placeboToneMappingContrastRecovery
                    valueText: Chiaki.settings.placeboToneMappingContrastRecovery.toFixed(2)
                    onMoved: (value) => Chiaki.settings.placeboToneMappingContrastRecovery = value
                }

                S.SettingSlider {
                    title: qsTr("Contrast Smoothness")
                    defaultText: "3.5"
                    from: 1.0
                    to: 32.0
                    stepSize: 0.1
                    value: Chiaki.settings.placeboToneMappingContrastSmoothness
                    valueText: Chiaki.settings.placeboToneMappingContrastSmoothness.toFixed(1)
                    onMoved: (value) => Chiaki.settings.placeboToneMappingContrastSmoothness = value
                }
            }
        }
    }
}
