// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "plugin/PluginProcessor.h"
#include "suite/AnalogUnisonStrip.h"
#include "ui/BloomPass.h"
#include "ui/Sq80Keybed.h"
#include "ui/Sq80VfdDisplay.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>
#include <vector>

namespace sq80_ui {

// Authentic 1987 SQ-80 hardware front panel: left disk tray, 3.5" floppy drive,
// twin Pitch/Mod wheel bay, recessed slate-grey 5-zone faceplate with all 51 verified
// buttons, 2x40 14-segment VFD with 4-pass Kawase bloom, Envelope diagram, Program
// Cartridge slot, 61-key poly-AT keybed, and compact studio telemetry strip.
class Sq80Panel final : public juce::Component {
public:
    static constexpr int kLogicalW = 1440;
    static constexpr int kPanelWithKeysH = 536;
    static constexpr int kPanelNoKeysH = 358;
    static constexpr int kStripH = 28;

    enum class CapStyle : uint8_t { LightGrey = 0, Taupe, Crimson, Cyan };

    struct HwButtonDef {
        sq80::Sq80Button id;
        juce::Rectangle<float> rect;
        CapStyle style;
        const char* topLabel1 = "";
        const char* topLabel2 = "";
        const char* bottomLabel = "";
        const char* leftLabel = "";
        int arrowDir = 0; // +1 up, -1 down
    };

    struct Callbacks {
        std::function<void()> onCartridgeClicked;
        std::function<void()> onRomBadgeClicked;
        std::function<void(const char* paramId, juce::Rectangle<int> screenRect)> onShowParamMenu;
    };

    Sq80Panel(sq80_plugin::OpenAMSQ80Processor& proc, Callbacks cb);

    int currentLogicalH() const noexcept { return keybedVisible_ ? kPanelWithKeysH : kPanelNoKeysH; }
    void setKeybedVisible(bool visible);
    void setSnapshot(const sq80_plugin::UiSnapshot& snap);
    void setBlinkPhase(bool phaseOn);
    void releaseAllInputs();

    const std::vector<HwButtonDef>& hwButtons() const noexcept { return buttons_; }
    Sq80Keybed& keybed() noexcept { return keybed_; }
    Sq80VfdDisplay& vfd() noexcept { return vfd_; }
    int pitchBend14() const noexcept { return pitchBend14_; }
    int modWheel7() const noexcept { return modWheel7_; }
    bool hasValidSoftwareCache() const noexcept { return chassisCache_.isValid(); }

    int hitTestButton(juce::Point<float> pt) const noexcept;
    juce::String runGeometrySelfTest();

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;

private:
    enum class DragTarget : uint8_t { None = 0, Button, Volume, DataSlider, PitchWheel, ModWheel };

    void markFrameDirty() noexcept { frameDirty_ = true; repaint(); }
    void buildGeometry();
    void rebuildChassisCacheIfNeeded(double scale);
    void paintStaticChassis(juce::Graphics& g) const;
    void paintSq80Wordmark(juce::Graphics& g, juce::Rectangle<float> r) const;
    void paintOpenAmLipBadge(juce::Graphics& g, juce::Rectangle<float> r) const;
    void paintEnvelopeDiagram(juce::Graphics& g, juce::Rectangle<float> r) const;
    void paintVoiceRouting(juce::Graphics& g) const;
    void paintLeftCheek(juce::Graphics& g) const;
    void paintCap(juce::Graphics& g, const HwButtonDef& b, bool pressed, bool hovered) const;
    void paintFader(juce::Graphics& g, juce::Rectangle<float> track, float norm01) const;
    void paintWheel(juce::Graphics& g, juce::Rectangle<float> slot, float norm01, bool isPitch) const;
    void paintStatusStrip(juce::Graphics& g, juce::Graphics* emissive) const;
    void paintEmissiveLayer(juce::Graphics& g) const;

    void setVolumeFromY(float y);
    void setDataSliderFromY(float y);
    void setPitchFromY(float y);
    void setModFromY(float y);

    sq80_plugin::OpenAMSQ80Processor& proc_;
    Callbacks cb_;
    sq80_plugin::UiSnapshot snap_{};
    Sq80VfdDisplay vfd_;
    Sq80Keybed keybed_;
    suite::AnalogUnisonStrip unisonStrip_;
    BloomPass bloom_;

    bool keybedVisible_ = true;
    std::vector<HwButtonDef> buttons_;
    juce::Rectangle<float> faceplateRect_;
    juce::Rectangle<float> vfdRect_;
    juce::Rectangle<float> unisonRect_;
    juce::Rectangle<float> volSliderRect_;
    juce::Rectangle<float> dataSliderRect_;
    juce::Rectangle<float> pitchWheelRect_;
    juce::Rectangle<float> modWheelRect_;
    juce::Rectangle<float> cartSlotRect_;
    juce::Rectangle<float> diskTrayRect_;
    juce::Rectangle<float> floppyRect_;
    juce::Rectangle<float> wheelBayRect_;
    juce::Rectangle<float> romBadgeRect_;
    juce::Rectangle<float> scopeRect_;
    std::array<juce::Rectangle<float>, 8> voiceLedRects_{};
    juce::Rectangle<float> midiLedRect_;
    juce::Rectangle<float> floppyLedRect_;

    DragTarget dragTarget_ = DragTarget::None;
    int pressedButtonIdx_ = -1;
    int hoverButtonIdx_ = -1;
    int pitchBend14_ = 8192;
    int modWheel7_ = 0;

    juce::Image chassisCache_;
    juce::Image frameBuffer_;
    double cachedScale_ = 0.0;
    int cachedChassisH_ = 0;
    bool frameDirty_ = true;
    bool hasPaintedOnce_ = false;
    bool prevHadAudio_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Sq80Panel)
};

} // namespace sq80_ui
