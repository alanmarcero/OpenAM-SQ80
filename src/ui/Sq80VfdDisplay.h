// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "hw/Sq80KpcVfd.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <cstdint>

namespace sq80_ui {

// Recessed smoked-glass 2x40 (80-char) NEC FIP80B5R 14-segment starburst VFD
// with per-cell underline bar, blinking cursor, cathode filament wires, and
// a separate emissive pass for additive Kawase phosphor bloom.
class Sq80VfdDisplay final : public juce::Component {
public:
    static constexpr int kCols = sq80::Sq80KpcVfd::kCols;
    static constexpr int kRows = sq80::Sq80KpcVfd::kRows;
    static constexpr int kCells = sq80::Sq80KpcVfd::kCells;

    Sq80VfdDisplay();

    void setState(const char chars[kCells],
                  const bool underline[kCells],
                  int cursorPos,
                  bool cursorVisible,
                  bool cursorBlink);
    void setBlinkPhase(bool phaseOn);

    // Returns the center X (in local coordinates) of the 5 soft-button character columns
    // (SQ-80 columns: 6..11, 13..18, 20..25, 27..32, 34..39).
    float softColumnCentreX(int colIndex0To4) const noexcept;

    void paint(juce::Graphics& g) override;

    // Draws only the glowing phosphor geometry (in local coordinates) into an emissive bloom buffer.
    void paintEmissive(juce::Graphics& g) const;

    static uint16_t glyphMask14(char ch) noexcept;

private:
    struct Layout {
        juce::Rectangle<float> cavity;
        float startX = 0.0f;
        float cellW = 0.0f;
        float glyphW = 0.0f;
        float glyphH = 0.0f;
        float rowY[2]{};
        float slant = 0.0f;
        float underlineOffY = 0.0f;
    };

    Layout computeLayout() const noexcept;
    static void add14SegmentPaths(juce::Path& p, uint16_t mask,
                                  float x, float y, float w, float h, float slant);
    void buildPaths(const Layout& lay, juce::Path& unlit, juce::Path& lit, juce::Path& underlines) const;

    std::array<char, kCells> chars_{};
    std::array<bool, kCells> underline_{};
    int cursorPos_ = 0;
    bool cursorVisible_ = false;
    bool cursorBlink_ = false;
    bool blinkPhaseOn_ = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Sq80VfdDisplay)
};

} // namespace sq80_ui
