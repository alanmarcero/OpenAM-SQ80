// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "plugin/PluginProcessor.h"
#include "plugin/Sq80Params.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>
#include <vector>

namespace sq80_ui {

// Collapsible Integrated SQ-80 Voice Programmer Deck (1440 x 496) styled in matching
// 1987 Ensoniq SQ-80 slate-grey, crimson-red, cyan-blue, and silver-grey aesthetics.
// Exposes all OSC1-3, DCA1-4, CEM3379 Filter, LFO1-3, ENV1-4 (with interactive draggable
// curves), Modes, and Split/Layer parameters wired bidirectionally to APVTS.
class Sq80EditorDeck final : public juce::Component {
public:
    static constexpr int kLogicalW = 1440;
    static constexpr int kLogicalH = 496;

    struct Callbacks {
        std::function<void(const char* paramId, juce::Rectangle<int> screenRect)> onShowParamMenu;
        std::function<void(const juce::String& paramId, bool begin)> onGesture;
    };

    Sq80EditorDeck(sq80_plugin::OpenAMSQ80Processor& proc, Callbacks cb);
    ~Sq80EditorDeck() override { releaseAllInputs(); }

    void releaseAllInputs();
    void setSnapshot(const sq80_plugin::UiSnapshot& snap);
    bool hasAnyOverlap() const noexcept;
    bool hasValidSoftwareCache() const noexcept;
    size_t controlCount() const noexcept { return slots_.size(); }

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;

private:
    enum class WidgetKind : uint8_t { Knob = 0, Toggle, Selector };

    struct ControlSlot {
        const sq80_params::Spec* spec = nullptr;
        WidgetKind kind = WidgetKind::Knob;
        juce::Rectangle<float> rect;
        juce::Colour accent{0xffc6c8c2};
    };

    struct Card {
        const char* title = "";
        juce::Rectangle<float> rect;
        juce::Colour accent{0xffb02922};
    };

    void buildLayout();
    void addKnob(const char* id, float x, float y, float w, float h, juce::Colour accent);
    void addToggle(const char* id, float x, float y, float w, float h, juce::Colour accent);
    void addSelector(const char* id, float x, float y, float w, float h, juce::Colour accent);
    int hitTestSlot(juce::Point<float> p) const noexcept;
    bool hitTestEnvNode(juce::Point<float> p, int& envIdx, int& nodeIdx) const noexcept;
    std::array<juce::Point<float>, 5> envPoints(int envIdx, const sq80::Sq80Env& env) const noexcept;

    void setParamValue(const sq80_params::Spec& s, int val, bool wrapGesture);
    void beginGestureFor(const char* id);
    void endGestureFor(const char* id);
    void openSelectorPopup(const ControlSlot& slot);
    void rebuildStaticCacheIfNeeded(double scale);

    void drawWavePlot(juce::Graphics& g, juce::Rectangle<float> r, const std::array<float, 128>& wave) const;
    void drawEnvPlot(juce::Graphics& g, int envIdx, juce::Rectangle<float> r, const sq80::Sq80Env& env) const;
    void drawKnob(juce::Graphics& g, const ControlSlot& slot, int val, bool hovered) const;
    void drawToggle(juce::Graphics& g, const ControlSlot& slot, int val, bool hovered) const;
    void drawSelector(juce::Graphics& g, const ControlSlot& slot, int val, bool hovered) const;

    sq80_plugin::OpenAMSQ80Processor& proc_;
    Callbacks cb_;
    sq80_plugin::UiSnapshot snap_{};
    std::vector<Card> cards_;
    std::vector<ControlSlot> slots_;
    std::array<juce::Rectangle<float>, 3> waveRects_{};
    std::array<juce::Rectangle<float>, 4> envRects_{};

    int hoverSlot_ = -1;
    int dragSlot_ = -1;
    float dragStartY_ = 0.0f;
    int dragStartVal_ = 0;

    int dragEnvIdx_ = -1;
    int dragEnvNode_ = -1; // 1=(T1,L1), 2=(T2,L2), 3=(T3,L3), 4=(T4)
    juce::String dragEnvParamA_;
    juce::String dragEnvParamB_;
    int dragEnvStartA_ = 0;
    int dragEnvStartB_ = 0;
    juce::Point<float> dragEnvStartPt_{};

    juce::Image staticCache_;
    double cachedScale_ = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Sq80EditorDeck)
};

} // namespace sq80_ui
