// SPDX-License-Identifier: MPL-2.0
#include "ui/Sq80Keybed.h"

#include <algorithm>
#include <cmath>

namespace sq80_ui {

Sq80Keybed::Sq80Keybed(Callbacks cb) : cb_(std::move(cb)) {
    setOpaque(true);
    setWantsKeyboardFocus(false);
}

bool Sq80Keybed::isBlackKey(int noteInOct) noexcept {
    const int n = noteInOct % 12;
    return n == 1 || n == 3 || n == 6 || n == 8 || n == 10;
}

int Sq80Keybed::whiteIndexBefore(int keyIndex) noexcept {
    int count = 0;
    for (int i = 0; i < keyIndex; ++i) {
        if (!isBlackKey(i))
            ++count;
    }
    return count;
}

juce::Rectangle<float> Sq80Keybed::whiteKeyRect(int whiteIdx) const noexcept {
    const float w = static_cast<float>(getWidth()) / static_cast<float>(kNumWhite);
    const float h = static_cast<float>(getHeight());
    return {static_cast<float>(whiteIdx) * w, 0.0f, w, h};
}

juce::Rectangle<float> Sq80Keybed::blackKeyRect(int keyIndex) const noexcept {
    const float w = static_cast<float>(getWidth()) / static_cast<float>(kNumWhite);
    const float h = static_cast<float>(getHeight());
    const int leftWhite = whiteIndexBefore(keyIndex) - 1;
    const int n = keyIndex % 12;
    float bias = 0.0f;
    if (n == 1 || n == 6) bias = -0.06f;
    if (n == 3 || n == 10) bias = 0.06f;
    const float bw = w * 0.60f;
    const float bx = (static_cast<float>(leftWhite) + 1.0f + bias) * w - bw * 0.5f;
    return {bx, 0.0f, bw, h * 0.62f};
}

bool Sq80Keybed::isHeld(int midiNote) const noexcept {
    if (midiNote < 0 || midiNote > 127)
        return false;
    if (midiNote < 64)
        return ((heldLo_ >> midiNote) & 1ull) != 0ull;
    return ((heldHi_ >> (midiNote - 64)) & 1ull) != 0ull;
}

void Sq80Keybed::setHeldNotes(uint64_t loMask, uint64_t hiMask) {
    if (heldLo_ == loMask && heldHi_ == hiMask)
        return;
    heldLo_ = loMask;
    heldHi_ = hiMask;
    repaint();
}

void Sq80Keybed::releaseMouseNote() {
    if (activeMouseKey_ < 0)
        return;
    const int midi = kFirstNote + activeMouseKey_;
    pressure_[static_cast<size_t>(activeMouseKey_)] = 0u;
    activeMouseKey_ = -1;
    if (cb_.onPolyAftertouch)
        cb_.onPolyAftertouch(midi, 0);
    if (cb_.onNoteOff)
        cb_.onNoteOff(midi);
    repaint();
}

int Sq80Keybed::hitTestKey(juce::Point<float> pt) const noexcept {
    if (!getLocalBounds().toFloat().contains(pt))
        return -1;
    for (int k = 0; k < kNumKeys; ++k) {
        if (isBlackKey(k) && blackKeyRect(k).contains(pt))
            return k;
    }
    int wi = 0;
    for (int k = 0; k < kNumKeys; ++k) {
        if (isBlackKey(k))
            continue;
        if (whiteKeyRect(wi).contains(pt))
            return k;
        ++wi;
    }
    return -1;
}

juce::Point<float> Sq80Keybed::keyCentre(int keyIndex0To60) const noexcept {
    const int k = std::clamp(keyIndex0To60, 0, kNumKeys - 1);
    if (isBlackKey(k))
        return blackKeyRect(k).getCentre();
    const auto r = whiteKeyRect(whiteIndexBefore(k));
    return {r.getCentreX(), r.getBottom() - 18.0f};
}

int Sq80Keybed::velocityFromY(float y) const noexcept {
    const float norm = std::clamp(y / std::max(1.0f, static_cast<float>(getHeight())), 0.0f, 1.0f);
    return std::clamp(static_cast<int>(std::lround(46.0f + norm * 81.0f)), 1, 127);
}

int Sq80Keybed::pressureFromDrag(float y) const noexcept {
    // Dragging down or up away from touch-down adds polyphonic aftertouch (0..127).
    const float delta = std::abs(y - activeDownY_);
    const float norm = std::clamp(delta / 44.0f, 0.0f, 1.0f);
    return std::clamp(static_cast<int>(std::lround(norm * 127.0f)), 0, 127);
}

void Sq80Keybed::mouseDown(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu())
        return;
    const int k = hitTestKey(e.position);
    if (k < 0)
        return;
    releaseMouseNote();
    activeMouseKey_ = k;
    activeDownY_ = e.position.y;
    pressure_[static_cast<size_t>(k)] = 0u;
    if (cb_.onNoteOn)
        cb_.onNoteOn(kFirstNote + k, velocityFromY(e.position.y));
    repaint();
}

void Sq80Keybed::mouseDrag(const juce::MouseEvent& e) {
    if (activeMouseKey_ < 0)
        return;
    const int p = pressureFromDrag(e.position.y);
    if (pressure_[static_cast<size_t>(activeMouseKey_)] == static_cast<uint8_t>(p))
        return;
    pressure_[static_cast<size_t>(activeMouseKey_)] = static_cast<uint8_t>(p);
    if (cb_.onPolyAftertouch)
        cb_.onPolyAftertouch(kFirstNote + activeMouseKey_, p);
    repaint();
}

void Sq80Keybed::mouseUp(const juce::MouseEvent& e) {
    if (e.mods.isRightButtonDown() && !e.mods.isLeftButtonDown())
        return;
    releaseMouseNote();
}

void Sq80Keybed::paint(juce::Graphics& g) {
    const auto bounds = getLocalBounds().toFloat();
    g.fillAll(juce::Colour(0xff141517));

    int wi = 0;
    for (int k = 0; k < kNumKeys; ++k) {
        if (isBlackKey(k))
            continue;
        const auto r = whiteKeyRect(wi++).reduced(0.55f, 0.0f);
        const bool down = isHeld(kFirstNote + k) || (activeMouseKey_ == k);
        const float atNorm = static_cast<float>(pressure_[static_cast<size_t>(k)]) / 127.0f;

        const juce::Colour topCol = down ? juce::Colour(0xffcfd6d9) : juce::Colour(0xffecece8);
        const juce::Colour botCol = down ? juce::Colour(0xffb5c2c8) : juce::Colour(0xfff7f7f4);
        juce::ColourGradient grad(topCol, r.getX(), r.getY(), botCol, r.getX(), r.getBottom() - 8.0f, false);
        g.setGradientFill(grad);
        g.fillRoundedRectangle(r.withTrimmedBottom(down ? 2.0f : 6.0f), 1.6f);

        // Front lip shadow of each ivory key.
        g.setColour(down ? juce::Colour(0xff7e868a) : juce::Colour(0xffc9c9c3));
        g.fillRect(r.getX(), r.getBottom() - (down ? 2.5f : 6.5f), r.getWidth(), down ? 2.5f : 6.5f);

        if (down && atNorm > 0.02f) {
            g.setColour(juce::Colour(0xff2ad4ff).withAlpha(0.16f + 0.34f * atNorm));
            g.fillRect(r.getX() + 1.0f, r.getBottom() - 10.0f - atNorm * 22.0f, r.getWidth() - 2.0f, 8.0f + atNorm * 20.0f);
        }

        // Top rail recess contact shadow.
        juce::ColourGradient topShadow(juce::Colour(0x4a000000), 0.0f, 0.0f,
                                       juce::Colour(0x00000000), 0.0f, 9.0f, false);
        g.setGradientFill(topShadow);
        g.fillRect(r.getX(), 0.0f, r.getWidth(), 9.0f);
    }

    // Black sharp keys with grounded drop shadow and beveled satin catchlight.
    for (int k = 0; k < kNumKeys; ++k) {
        if (!isBlackKey(k))
            continue;
        const auto r = blackKeyRect(k);
        const bool down = isHeld(kFirstNote + k) || (activeMouseKey_ == k);
        const float atNorm = static_cast<float>(pressure_[static_cast<size_t>(k)]) / 127.0f;

        g.setColour(juce::Colour(0x5a000000));
        g.fillRoundedRectangle(r.translated(1.6f, 2.8f), 1.6f);

        g.setColour(juce::Colour(0xff0b0c0e));
        g.fillRoundedRectangle(r, 1.5f);

        const auto face = r.reduced(1.6f, 0.0f).withTrimmedTop(1.0f).withTrimmedBottom(down ? 4.0f : 8.5f);
        juce::ColourGradient bGrad(down ? juce::Colour(0xff2a3236) : juce::Colour(0xff2f3134),
                                   face.getX(), face.getY(),
                                   juce::Colour(0xff131416), face.getX(), face.getBottom(), false);
        g.setGradientFill(bGrad);
        g.fillRoundedRectangle(face, 1.1f);

        g.setColour(juce::Colour(0x36ffffff));
        g.drawLine(face.getX() + 1.0f, face.getBottom() - 0.5f, face.getRight() - 1.0f, face.getBottom() - 0.5f, 0.8f);

        if (down && atNorm > 0.02f) {
            g.setColour(juce::Colour(0xff2ad4ff).withAlpha(0.28f + 0.42f * atNorm));
            g.fillRect(face.getX(), face.getBottom() - 6.0f - atNorm * 14.0f, face.getWidth(), 5.0f + atNorm * 14.0f);
        }
    }

    // Authentic subtle dark red felt strip tucked under the front panel lip.
    g.setColour(juce::Colour(0xff4a1010));
    g.fillRect(bounds.getX(), bounds.getY(), bounds.getWidth(), 2.2f);
}

} // namespace sq80_ui
