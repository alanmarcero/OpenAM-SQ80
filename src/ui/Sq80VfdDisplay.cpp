// SPDX-License-Identifier: MPL-2.0
#include "ui/Sq80VfdDisplay.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace sq80_ui {

namespace {

constexpr uint16_t kSegA = 1u << 0;
constexpr uint16_t kSegB = 1u << 1;
constexpr uint16_t kSegC = 1u << 2;
constexpr uint16_t kSegD = 1u << 3;
constexpr uint16_t kSegE = 1u << 4;
constexpr uint16_t kSegF = 1u << 5;
constexpr uint16_t kSegG1 = 1u << 6;
constexpr uint16_t kSegG2 = 1u << 7;
constexpr uint16_t kSegH = 1u << 8;
constexpr uint16_t kSegI = 1u << 9;
constexpr uint16_t kSegJ = 1u << 10;
constexpr uint16_t kSegK = 1u << 11;
constexpr uint16_t kSegL = 1u << 12;
constexpr uint16_t kSegM = 1u << 13;
constexpr uint16_t kAll14 = 0x3FFFu;

// Ice-cyan / aqua-blue-green NEC FIP80B5R phosphor (matched to real SQ-80 VFD photos).
const juce::Colour kVfdGlass{0xff03090d};
const juce::Colour kVfdCavity{0xff06131a};
const juce::Colour kVfdUnlit{0xff142c36};
const juce::Colour kVfdAura{0xff2ad4ff};
const juce::Colour kVfdMid{0xff7cebff};
const juce::Colour kVfdCore{0xffe8fdff};

} // namespace

Sq80VfdDisplay::Sq80VfdDisplay() {
    setOpaque(false);
    setInterceptsMouseClicks(false, false);
    chars_.fill(' ');
    underline_.fill(false);
    const char* l0 = " INT1 BELTOM MALLET HAUNT  SQ-BRS TOMTWO";
    const char* l1 = "      FLOON  HUSH   CLIOPE DRMSET CHASER";
    std::memcpy(chars_.data(), l0, kCols);
    std::memcpy(chars_.data() + kCols, l1, kCols);
    for (int i = 6; i < 12; ++i)
        underline_[static_cast<size_t>(i)] = true;
}

void Sq80VfdDisplay::setState(const char chars[kCells],
                              const bool underline[kCells],
                              int cursorPos,
                              bool cursorVisible,
                              bool cursorBlink) {
    bool changed = (cursorPos_ != cursorPos || cursorVisible_ != cursorVisible || cursorBlink_ != cursorBlink);
    for (size_t i = 0u; i < static_cast<size_t>(kCells); ++i) {
        const char c = (chars[i] >= 0x20 && chars[i] < 0x7F) ? chars[i] : ' ';
        if (chars_[i] != c || underline_[i] != underline[i])
            changed = true;
        chars_[i] = c;
        underline_[i] = underline[i];
    }
    cursorPos_ = std::clamp(cursorPos, 0, kCells - 1);
    cursorVisible_ = cursorVisible;
    cursorBlink_ = cursorBlink;
    if (changed)
        repaint();
}

void Sq80VfdDisplay::setBlinkPhase(bool phaseOn) {
    if (blinkPhaseOn_ == phaseOn)
        return;
    blinkPhaseOn_ = phaseOn;
    if (cursorBlink_)
        repaint();
}

Sq80VfdDisplay::Layout Sq80VfdDisplay::computeLayout() const noexcept {
    Layout lay;
    const auto bounds = getLocalBounds().toFloat();
    lay.cavity = bounds.reduced(5.0f, 5.0f);
    const float padX = 7.0f;
    const float innerW = std::max(100.0f, lay.cavity.getWidth() - padX * 2.0f);
    lay.cellW = innerW / static_cast<float>(kCols);
    lay.glyphW = lay.cellW * 0.77f;
    lay.glyphH = std::clamp(lay.glyphW * 2.15f, 10.0f, 15.5f);
    lay.slant = lay.glyphH * 0.08f;
    lay.underlineOffY = lay.glyphH + 3.0f;
    const float rowGap = lay.glyphH + 9.5f;
    const float totalH = rowGap + lay.glyphH + 3.5f;
    lay.rowY[0] = lay.cavity.getCentreY() - totalH * 0.5f;
    lay.rowY[1] = lay.rowY[0] + rowGap;
    lay.startX = lay.cavity.getX() + padX;
    return lay;
}

float Sq80VfdDisplay::softColumnCentreX(int colIndex0To4) const noexcept {
    static constexpr float kColMid[5] = {8.5f, 15.5f, 22.5f, 29.5f, 36.5f};
    const Layout lay = computeLayout();
    const int idx = std::clamp(colIndex0To4, 0, 4);
    return lay.startX + (kColMid[idx] + 0.5f) * lay.cellW;
}

uint16_t Sq80VfdDisplay::glyphMask14(char ch) noexcept {
    const char u = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    switch (u) {
        case ' ': return 0u;
        case '0': return kSegA | kSegB | kSegC | kSegD | kSegE | kSegF | kSegJ | kSegK;
        case '1': return kSegB | kSegC | kSegJ;
        case '2': return kSegA | kSegB | kSegG1 | kSegG2 | kSegE | kSegD;
        case '3': return kSegA | kSegB | kSegG2 | kSegC | kSegD;
        case '4': return kSegF | kSegG1 | kSegG2 | kSegB | kSegC;
        case '5': return kSegA | kSegF | kSegG1 | kSegM | kSegD;
        case '6': return kSegA | kSegF | kSegE | kSegD | kSegC | kSegG1 | kSegG2;
        case '7': return kSegA | kSegB | kSegC;
        case '8': return kSegA | kSegB | kSegC | kSegD | kSegE | kSegF | kSegG1 | kSegG2;
        case '9': return kSegA | kSegB | kSegC | kSegD | kSegF | kSegG1 | kSegG2;
        case 'A': return kSegA | kSegB | kSegC | kSegE | kSegF | kSegG1 | kSegG2;
        case 'B': return kSegA | kSegB | kSegC | kSegD | kSegI | kSegL | kSegG2;
        case 'C': return kSegA | kSegF | kSegE | kSegD;
        case 'D': return kSegA | kSegB | kSegC | kSegD | kSegI | kSegL;
        case 'E': return kSegA | kSegF | kSegE | kSegD | kSegG1 | kSegG2;
        case 'F': return kSegA | kSegF | kSegE | kSegG1;
        case 'G': return kSegA | kSegF | kSegE | kSegD | kSegC | kSegG2;
        case 'H': return kSegF | kSegE | kSegB | kSegC | kSegG1 | kSegG2;
        case 'I': return kSegA | kSegD | kSegI | kSegL;
        case 'J': return kSegB | kSegC | kSegD | kSegE;
        case 'K': return kSegF | kSegE | kSegG1 | kSegJ | kSegM;
        case 'L': return kSegF | kSegE | kSegD;
        case 'M': return kSegF | kSegE | kSegB | kSegC | kSegH | kSegJ;
        case 'N': return kSegF | kSegE | kSegB | kSegC | kSegH | kSegM;
        case 'O': return kSegA | kSegB | kSegC | kSegD | kSegE | kSegF;
        case 'P': return kSegA | kSegB | kSegF | kSegE | kSegG1 | kSegG2;
        case 'Q': return kSegA | kSegB | kSegC | kSegD | kSegE | kSegF | kSegM;
        case 'R': return kSegA | kSegB | kSegF | kSegE | kSegG1 | kSegG2 | kSegM;
        case 'S': return kSegA | kSegF | kSegG1 | kSegG2 | kSegC | kSegD;
        case 'T': return kSegA | kSegI | kSegL;
        case 'U': return kSegF | kSegE | kSegD | kSegC | kSegB;
        case 'V': return kSegF | kSegE | kSegK | kSegJ;
        case 'W': return kSegF | kSegE | kSegB | kSegC | kSegK | kSegM;
        case 'X': return kSegH | kSegJ | kSegK | kSegM;
        case 'Y': return kSegH | kSegJ | kSegL;
        case 'Z': return kSegA | kSegJ | kSegK | kSegD;
        case '-': return kSegG1 | kSegG2;
        case '+': return kSegG1 | kSegG2 | kSegI | kSegL;
        case '/': return kSegK | kSegJ;
        case '\\': return kSegH | kSegM;
        case '*': return kSegG1 | kSegG2 | kSegI | kSegL | kSegH | kSegJ | kSegK | kSegM;
        case '.': return kSegL;
        case ',': return kSegK;
        case ':': return kSegI | kSegL;
        case '=': return kSegG1 | kSegG2 | kSegD;
        case '_': return kSegD;
        case '\'': return kSegI;
        case '<': return kSegJ | kSegM;
        case '>': return kSegH | kSegK;
        case '[': return kSegA | kSegF | kSegE | kSegD;
        case ']': return kSegA | kSegB | kSegC | kSegD;
        case '!': return kSegB | kSegC;
        case '?': return kSegA | kSegB | kSegG2 | kSegL;
        default: return 0u;
    }
}

void Sq80VfdDisplay::add14SegmentPaths(juce::Path& p, uint16_t mask,
                                       float x, float y, float w, float h, float slant) {
    auto pt = [&](float nx, float ny) -> juce::Point<float> {
        return {x + nx * w + (1.0f - ny) * slant, y + ny * h};
    };
    const auto tl = pt(0.08f, 0.04f);
    const auto tc = pt(0.50f, 0.04f);
    const auto tr = pt(0.92f, 0.04f);
    const auto ml = pt(0.08f, 0.50f);
    const auto mc = pt(0.50f, 0.50f);
    const auto mr = pt(0.92f, 0.50f);
    const auto bl = pt(0.08f, 0.96f);
    const auto bc = pt(0.50f, 0.96f);
    const auto br = pt(0.92f, 0.96f);

    auto seg = [&](uint16_t bit, juce::Point<float> a, juce::Point<float> b) {
        if ((mask & bit) == 0u)
            return;
        const auto d = b - a;
        const float len = std::hypot(d.x, d.y);
        if (len < 0.8f)
            return;
        const float inset = std::min(0.85f, len * 0.14f);
        const auto u = d / len;
        p.startNewSubPath(a + u * inset);
        p.lineTo(b - u * inset);
    };

    seg(kSegA, tl, tr);
    seg(kSegB, tr, mr);
    seg(kSegC, mr, br);
    seg(kSegD, bl, br);
    seg(kSegE, ml, bl);
    seg(kSegF, tl, ml);
    seg(kSegG1, ml, mc);
    seg(kSegG2, mc, mr);
    seg(kSegH, pt(0.18f, 0.14f), pt(0.44f, 0.43f));
    seg(kSegI, tc, mc);
    seg(kSegJ, pt(0.82f, 0.14f), pt(0.56f, 0.43f));
    seg(kSegK, pt(0.18f, 0.86f), pt(0.44f, 0.57f));
    seg(kSegL, mc, bc);
    seg(kSegM, pt(0.82f, 0.86f), pt(0.56f, 0.57f));
}

void Sq80VfdDisplay::buildPaths(const Layout& lay, juce::Path& unlit,
                                juce::Path& lit, juce::Path& underlines) const {
    for (int r = 0; r < kRows; ++r) {
        const float gy = lay.rowY[r];
        for (int c = 0; c < kCols; ++c) {
            const int idx = r * kCols + c;
            const float gx = lay.startX + static_cast<float>(c) * lay.cellW + (lay.cellW - lay.glyphW) * 0.5f;
            add14SegmentPaths(unlit, kAll14, gx, gy, lay.glyphW, lay.glyphH, lay.slant);
            const uint16_t mask = glyphMask14(chars_[static_cast<size_t>(idx)]);
            if (mask != 0u)
                add14SegmentPaths(lit, mask, gx, gy, lay.glyphW, lay.glyphH, lay.slant);
            const bool cursorHere = cursorVisible_ && idx == cursorPos_ && (!cursorBlink_ || blinkPhaseOn_);
            if (underline_[static_cast<size_t>(idx)] || cursorHere) {
                const float uy = gy + lay.underlineOffY;
                underlines.startNewSubPath(gx, uy);
                underlines.lineTo(gx + lay.glyphW, uy);
            }
        }
    }
}

void Sq80VfdDisplay::paint(juce::Graphics& g) {
    const auto bounds = getLocalBounds().toFloat();
    // Deep recessed anodized bevel frame around the smoked-glass NEC FIP80B5R window.
    g.setColour(juce::Colour(0xff141719));
    g.fillRoundedRectangle(bounds, 3.0f);
    g.setColour(kVfdGlass);
    g.fillRoundedRectangle(bounds.reduced(1.5f), 2.2f);

    const Layout lay = computeLayout();
    juce::ColourGradient cavGrad(kVfdCavity.brighter(0.06f), lay.cavity.getX(), lay.cavity.getY(),
                                 kVfdGlass, lay.cavity.getX(), lay.cavity.getBottom(), false);
    g.setGradientFill(cavGrad);
    g.fillRoundedRectangle(lay.cavity, 1.8f);

    juce::Path unlit, lit, underlines;
    buildPaths(lay, unlit, lit, underlines);

    // Faint unlit 14-segment phosphor grid + subtle horizontal cathode filament wires.
    g.setColour(kVfdUnlit.withAlpha(0.55f));
    g.strokePath(unlit, juce::PathStrokeType(0.85f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
    g.setColour(juce::Colour(0x148cefff));
    for (int r = 0; r < kRows; ++r) {
        g.fillRect(lay.cavity.getX() + 3.0f, lay.rowY[r] + lay.glyphH * 0.28f, lay.cavity.getWidth() - 6.0f, 0.55f);
        g.fillRect(lay.cavity.getX() + 3.0f, lay.rowY[r] + lay.glyphH * 0.72f, lay.cavity.getWidth() - 6.0f, 0.55f);
    }

    if (!lit.isEmpty() || !underlines.isEmpty()) {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(lay.cavity.toNearestInt());
        g.setColour(kVfdAura.withAlpha(0.32f));
        g.strokePath(lit, juce::PathStrokeType(3.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.strokePath(underlines, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        g.setColour(kVfdMid.withAlpha(0.92f));
        g.strokePath(lit, juce::PathStrokeType(1.55f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.strokePath(underlines, juce::PathStrokeType(1.65f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        g.setColour(kVfdCore.withAlpha(0.98f));
        g.strokePath(lit, juce::PathStrokeType(0.82f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.strokePath(underlines, juce::PathStrokeType(0.95f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Subtle smoked-glass diagonal reflection band + crisp lower inner lip highlight.
    juce::ColourGradient gloss(juce::Colour(0x16ffffff), bounds.getX() + 10.0f, bounds.getY(),
                               juce::Colour(0x00ffffff), bounds.getX() + bounds.getWidth() * 0.45f,
                               bounds.getBottom(), false);
    g.setGradientFill(gloss);
    g.fillRoundedRectangle(bounds.reduced(1.5f), 2.0f);

    juce::Path streak;
    streak.addQuadrilateral(bounds.getX() + 34.0f, bounds.getY() + 2.0f,
                            bounds.getX() + 92.0f, bounds.getY() + 2.0f,
                            bounds.getX() + 42.0f, bounds.getBottom() - 2.0f,
                            bounds.getX() + 2.0f, bounds.getBottom() - 2.0f);
    g.setColour(juce::Colour(0x09ffffff));
    g.fillPath(streak);

    g.setColour(juce::Colour(0x34ffffff));
    g.drawLine(bounds.getX() + 2.0f, bounds.getBottom() - 0.7f,
               bounds.getRight() - 2.0f, bounds.getBottom() - 0.7f, 0.9f);
}

void Sq80VfdDisplay::paintEmissive(juce::Graphics& g) const {
    const Layout lay = computeLayout();
    juce::Path unlit, lit, underlines;
    buildPaths(lay, unlit, lit, underlines);
    if (lit.isEmpty() && underlines.isEmpty())
        return;
    juce::Graphics::ScopedSaveState ss(g);
    g.reduceClipRegion(lay.cavity.toNearestInt());
    g.setColour(kVfdAura.withAlpha(0.50f));
    g.strokePath(lit, juce::PathStrokeType(1.85f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.strokePath(underlines, juce::PathStrokeType(1.85f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

} // namespace sq80_ui
