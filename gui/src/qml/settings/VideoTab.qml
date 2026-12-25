import QtQuick

import org.streetpea.chiaking

import "../controls" as C

SettingsTab {
    id: tab

    function restart() {
        if (Chiaki.settings.restartApplication())
            Qt.quit();
    }

    SettingsSection {
        title: qsTr("Window")

        SettingCombo {
            title: qsTr("Window type")
            detail: qsTr("How big the picture opens, and how it fills the window")
            defaultText: qsTr("Fullscreen")
            model: [qsTr("Stream Resolution"), qsTr("Custom Resolution"), qsTr("Adjust Resolution Manually"), qsTr("Fullscreen"), qsTr("Zoom [adjust zoom using slider in stream menu]"), qsTr("Stretch")]
            currentIndex: Chiaki.settings.windowType
            onActivated: (index) => Chiaki.settings.windowType = index
        }
        SettingNumber {
            visible: Chiaki.settings.windowType === 1
            title: qsTr("Custom width")
            detail: qsTr("From %1 to %2").arg(least).arg(most)
            least: 320
            most: 7680
            defaultText: "1920"
            value: Chiaki.settings.customResolutionWidth
            onEdited: (value) => Chiaki.settings.customResolutionWidth = value
        }
        SettingNumber {
            visible: Chiaki.settings.windowType === 1
            title: qsTr("Custom height")
            detail: qsTr("From %1 to %2").arg(least).arg(most)
            least: 180
            most: 4320
            defaultText: "1080"
            value: Chiaki.settings.customResolutionHeight
            onEdited: (value) => Chiaki.settings.customResolutionHeight = value
        }
        SettingCheck {
            title: qsTr("Double-click for fullscreen")
            defaultText: qsTr("Off")
            checked: Chiaki.settings.fullscreenDoubleClick
            onToggled: (checked) => Chiaki.settings.fullscreenDoubleClick = checked
        }
        SettingCheck {
            title: qsTr("Hide the cursor during a stream")
            defaultText: qsTr("On")
            checked: Chiaki.settings.hideCursor
            onToggled: (checked) => Chiaki.settings.hideCursor = checked
        }
    }

    SettingsSection {
        title: qsTr("Picture")

        SettingCombo {
            title: qsTr("Render preset")
            detail: qsTr("Better quality takes more of the graphics card")
            defaultText: qsTr("High Quality")
            model: [qsTr("Fast"), qsTr("Default"), qsTr("High Quality"), qsTr("High Quality + Spatial Upscaling"), qsTr("High Quality + Advanced Spatial Upscaling"), qsTr("Custom")]
            currentIndex: Chiaki.settings.videoPreset
            onActivated: (index) => {
                Chiaki.settings.videoPreset = index;
                Chiaki.window.videoPreset = [ChiakiWindow.VideoPreset.Fast, ChiakiWindow.VideoPreset.Default, ChiakiWindow.VideoPreset.HighQuality,
                    ChiakiWindow.VideoPreset.HighQualitySpatial, ChiakiWindow.VideoPreset.HighQualityAdvancedSpatial, ChiakiWindow.VideoPreset.Custom][index];
            }
        }
        SettingButton {
            visible: Chiaki.window.videoPreset == ChiakiWindow.VideoPreset.Custom
            title: qsTr("Custom renderer settings")
            detail: qsTr("Every option of the Custom preset")
            text: qsTr("Open")
            onClicked: root.showPlaceboSettingsDialog()
        }
        SettingButton {
            title: qsTr("Display settings")
            detail: qsTr("Brightness, contrast and the colors of your screen")
            text: qsTr("Open")
            onClicked: root.showDisplaySettingsDialog()
        }
        SettingCombo {
            title: qsTr("Frame mixer")
            detail: Chiaki.settings.directFrameMapping ? qsTr("Only with Frame Queue below") : qsTr("Blends frames when the screen runs faster than the stream")
            defaultText: qsTr("None")
            model: [qsTr("None"), qsTr("Oversample"), qsTr("Hermite"), qsTr("Linear"), qsTr("Cubic")]
            enabled: !Chiaki.settings.directFrameMapping
            currentIndex: Chiaki.settings.directFrameMapping ? 0 : Chiaki.settings.placeboFrameMixer
            onActivated: (index) => Chiaki.settings.placeboFrameMixer = index
        }
    }

    SettingsSection {
        title: qsTr("Decoding and Drawing")
        detail: qsTr("Changes here are for when the picture stutters or doesn't show. Some ask to restart the app.")

        SettingCombo {
            title: qsTr("Hardware decoder")
            defaultText: qsTr("Auto")
            readonly property var decoders: Chiaki.settings.availableDecoders
            model: decoders.map((name) => ({auto: qsTr("Auto"), none: qsTr("None"), vulkan: "Vulkan", vaapi: "VAAPI", cuda: "CUDA",
                videotoolbox: "VideoToolbox", d3d11va: "D3D11VA"})[name] ?? name)
            currentIndex: Math.max(0, decoders.indexOf(Chiaki.settings.decoder))
            onActivated: (index) => Chiaki.settings.decoder = index ? decoders[index] : ""
        }
        SettingCheck {
            title: qsTr("Zero-copy")
            detail: qsTr("Draws straight from the decoder's memory. Turn it off if the picture stays black")
            checked: Chiaki.settings.useZeroCopy
            onToggled: (checked) => Chiaki.settings.useZeroCopy = checked
        }
        SettingCheck {
            title: qsTr("Vertical sync")
            detail: qsTr("No tearing, but a little more delay")
            defaultText: qsTr("Off")
            checked: Chiaki.settings.vSyncEnabled
            onToggled: (checked) => {
                Chiaki.settings.vSyncEnabled = checked;
                if (Chiaki.window.runtimeRendererBackend === 1)
                    tab.restart();
            }
        }
        SettingCheck {
            title: qsTr("Frame pacing")
            detail: qsTr("Shows frames at an even pace for smoother motion, with up to a frame more delay")
            defaultText: qsTr("Off")
            // Frame Queue always paces its frames
            visible: Chiaki.settings.directFrameMapping
            checked: Chiaki.settings.framePacing
            onToggled: (checked) => Chiaki.settings.framePacing = checked
        }
        SettingCombo {
            title: qsTr("Frame delivery")
            detail: qsTr("Direct Mapping has the least delay, Frame Queue is smoother. Restarts the app")
            defaultText: qsTr("Direct Mapping")
            model: [qsTr("Direct Mapping"), qsTr("Frame Queue")]
            currentIndex: Chiaki.settings.directFrameMapping ? 0 : 1
            onActivated: (index) => {
                const direct = index === 0;
                if (direct === Chiaki.settings.directFrameMapping)
                    return;
                Chiaki.settings.directFrameMapping = direct;
                tab.restart();
            }
        }
        SettingCombo {
            title: qsTr("Renderer")
            detail: qsTr("HDR needs Vulkan. Restarts the app")
            defaultText: qsTr("Vulkan")
            model: [qsTr("Vulkan"), qsTr("OpenGL")]
            currentIndex: Chiaki.settings.rendererBackend
            onActivated: (index) => {
                if (index === Chiaki.settings.rendererBackend)
                    return;
                Chiaki.settings.rendererBackend = index;
                tab.restart();
            }
        }
        SettingCheck {
            visible: Chiaki.settings.rendererBackend == 0
            title: qsTr("Vulkan deferred swap")
            detail: qsTr("Can help on a screen with a variable refresh rate")
            defaultText: qsTr("Off")
            checked: Chiaki.settings.vulkanDeferredSwap
            onToggled: (checked) => Chiaki.settings.vulkanDeferredSwap = checked
        }
    }
}
