// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <cstdint>
#include <functional>

namespace sq80_ui {

// Playable 61-key (C2..C7, MIDI 36..96) velocity + vertical-drag polyphonic aftertouch keybed.
class Sq80Keybed final : public juce::Component {
public:
    static constexpr int kFirstNote = 36;
    static constexpr int kNumKeys = 61;
    static constexpr int kNumWhite = 36;

    struct Callbacks {
        std::function<void(int midiNote, int velocity)> onNoteOn;
        std::function<void(int midiNote)> onNoteOff;
        std::function<void(int midiNote, int pressure)> onPolyAftertouch;
    };

    explicit Sq80Keybed(Callbacks cb);

    void setHeldNotes(uint64_t loMask, uint64_t hiMask);
    void releaseMouseNote();
    int hitTestKey(juce::Point<float> pt) const noexcept;
    juce::Point<float> keyCentre(int keyIndex0To60) const noexcept;

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;

private:
    static bool isBlackKey(int noteInOct) noexcept;
    static int whiteIndexBefore(int keyIndex) noexcept;
    juce::Rectangle<float> whiteKeyRect(int whiteIdx) const noexcept;
    juce::Rectangle<float> blackKeyRect(int keyIndex) const noexcept;
    bool isHeld(int midiNote) const noexcept;
    int velocityFromY(float y) const noexcept;
    int pressureFromDrag(float y) const noexcept;

    Callbacks cb_;
    uint64_t heldLo_ = 0u;
    uint64_t heldHi_ = 0u;
    int activeMouseKey_ = -1;
    float activeDownY_ = 0.0f;
    std::array<uint8_t, kNumKeys> pressure_{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Sq80Keybed)
};

} // namespace sq80_ui
