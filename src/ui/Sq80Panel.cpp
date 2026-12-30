// SPDX-License-Identifier: MPL-2.0
#include "ui/Sq80Panel.h"
#include "ui/Sq80Fonts.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#ifndef OPENAM_SQ80_TRADEMARK_FREE
 #define OPENAM_SQ80_TRADEMARK_FREE 0
#endif

namespace sq80_ui {

namespace {

const juce::Colour kChassisTop{0xff27292a};
const juce::Colour kChassisMid{0xff1c1e1f};
const juce::Colour kChassisDeep{0xff121314};
const juce::Colour kSlateTop{0xff595d5b};
const juce::Colour kSlateBot{0xff474a49};
const juce::Colour kCrimson{0xffb02922};
const juce::Colour kCrimsonHi{0xffca3a31};
const juce::Colour kCrimsonLo{0xff7d1a15};
const juce::Colour kSilver{0xffbabcb6};
const juce::Colour kSilverLo{0xff8e918b};
const juce::Colour kCyan{0xff24b2e8};
const juce::Colour kCyanHi{0xff52c8f2};
const juce::Colour kCyanLo{0xff14759c};
const juce::Colour kLightGrey{0xffd0d1cb};
const juce::Colour kLightGreyLo{0xff94968f};
const juce::Colour kTaupe{0xff8e8c83};
const juce::Colour kTaupeLo{0xff5f5d56};
const juce::Colour kLegendInk{0xfff0f1ed};
const juce::Colour kLogoInk{0xffd9dad4};
const juce::Colour kVfdCyan{0xff38dcff};
const juce::Colour kVfdCore{0xffb6f6ff};

bool isPopupTrigger(const juce::MouseEvent& e) noexcept {
    return e.mods.isPopupMenu() || e.mods.isAltDown();
}

void drawRedSlash(juce::Graphics& g, float x, float y, float h) {
    juce::Path p;
    p.addQuadrilateral(x + 3.2f, y, x + 6.4f, y, x + 2.2f, y + h, x - 1.0f, y + h);
    g.setColour(kCrimson);
    g.fillPath(p);
}

void drawScrew(juce::Graphics& g, float cx, float cy, float r) {
    g.setColour(juce::Colour(0xff0b0c0c));
    g.fillEllipse(cx - r - 1.0f, cy - r - 1.0f, (r + 1.0f) * 2.0f, (r + 1.0f) * 2.0f);
    juce::ColourGradient sg(juce::Colour(0xff2c2f30), cx - r * 0.4f, cy - r * 0.4f,
                            juce::Colour(0xff101112), cx + r, cy + r, true);
    g.setGradientFill(sg);
    g.fillEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
    g.setColour(juce::Colour(0x66ffffff));
    g.drawEllipse(cx - r + 0.4f, cy - r + 0.4f, (r - 0.4f) * 2.0f, (r - 0.4f) * 2.0f, 0.5f);
    g.setColour(juce::Colour(0xff060707));
    g.drawLine(cx - r * 0.52f, cy - r * 0.25f, cx + r * 0.52f, cy + r * 0.25f, 1.0f);
    g.drawLine(cx + r * 0.25f, cy - r * 0.52f, cx - r * 0.25f, cy + r * 0.52f, 1.0f);
}

void drawArrowHead(juce::Graphics& g, float tx, float ty, float dx, float dy, float size) {
    const float len = std::hypot(dx, dy);
    if (len < 1e-4f)
        return;
    const float ux = dx / len;
    const float uy = dy / len;
    const float px = -uy;
    const float py = ux;
    juce::Path p;
    p.startNewSubPath(tx, ty);
    p.lineTo(tx - ux * size + px * size * 0.52f, ty - uy * size + py * size * 0.52f);
    p.lineTo(tx - ux * size - px * size * 0.52f, ty - uy * size - py * size * 0.52f);
    p.closeSubPath();
    g.fillPath(p);
}

void drawSectionTitle(juce::Graphics& g, float x, float y, const char* title) {
    drawRedSlash(g, x, y + 1.5f, 11.5f);
    g.setColour(kLegendInk);
    g.setFont(Sq80Fonts::make(Sq80Fonts::archivoSemiBoldItalic(), 12.0f, 0.01f));
    g.drawText(title, static_cast<int>(x + 9.0f), static_cast<int>(y - 1.0f), 110, 16, juce::Justification::centredLeft);
}

suite::AnalogUnisonStrip::Theme makeSq80UnisonTheme() {
    suite::AnalogUnisonStrip::Theme t;
    t.layout = suite::AnalogUnisonStrip::LayoutKind::WideStrip;
    t.controlKind = suite::AnalogUnisonStrip::ControlKind::HorizontalFader;
    t.drawWell = true;
    t.roundLed = false;
    t.cornerRadius = 2.2f;

    t.wellTop = juce::Colour(0xff2b2e2e);
    t.wellBot = juce::Colour(0xff1e2020);
    t.wellBorder = juce::Colour(0x52d0d1cb);
    t.ruleCol = kCrimsonHi;
    t.headerInk = kLegendInk;
    t.labelInk = kLightGrey;
    t.valueInk = kVfdCyan;

    t.btnOffTop = kTaupe;
    t.btnOffBot = kTaupeLo;
    t.btnOnTop = kCrimsonHi;
    t.btnOnBot = kCrimsonLo;
    t.analogOnTop = kCyanHi;
    t.analogOnBot = kCyanLo;
    t.btnInkDark = juce::Colour(0xff0d1113);
    t.btnInkLight = kLegendInk;

    t.ledOff = juce::Colour(0xff381212);
    t.ledOn = juce::Colour(0xffff3830);
    t.ledCore = juce::Colour(0xffffe6e4);

    t.slotBg = juce::Colour(0xff070809);
    t.trackFill = kCyanHi;
    t.capTop = juce::Colour(0xff333638);
    t.capBot = juce::Colour(0xff141617);
    t.capAccent = kLegendInk;
    return t;
}

} // namespace

Sq80Panel::Sq80Panel(sq80_plugin::OpenAMSQ80Processor& proc, Callbacks cb)
    : proc_(proc),
      cb_(std::move(cb)),
      keybed_({
          [this](int note, int vel) { proc_.sendUiNoteOn(note, vel); },
          [this](int note) { proc_.sendUiNoteOff(note); },
          [this](int note, int press) { proc_.sendUiPolyAftertouch(note, press); }
      }),
      unisonStrip_(proc.apvts(), makeSq80UnisonTheme()) {
    setOpaque(true);
    setWantsKeyboardFocus(false);
    vfd_.setVisible(false);
    addChildComponent(vfd_);
    addAndMakeVisible(keybed_);
    unisonStrip_.fontProvider = [](float h, bool mono) {
        return mono
            ? Sq80Fonts::make(Sq80Fonts::mono(), h)
            : Sq80Fonts::make(Sq80Fonts::archivoCondBoldItalic(), h + 0.4f, 0.02f);
    };
    unisonStrip_.onParamContextMenu = [this](const juce::String& pid, juce::Component& anchor, const juce::MouseEvent&) {
        if (cb_.onShowParamMenu)
            cb_.onShowParamMenu(pid.toRawUTF8(), anchor.localAreaToGlobal(anchor.getLocalBounds()));
    };
    unisonStrip_.onResetOverride = [this](const char* pid) {
        proc_.midiCc().clearOverride(pid);
    };
    unisonStrip_.onAnalogMidiMenu = [this](juce::Component& anchor) {
        proc_.midiCc().showMenu({ suite::kParamUnisonModel, suite::kParamUnisonBody, suite::kParamUnisonVintage }, anchor,
                                &getLookAndFeel(), anchor.localAreaToGlobal(unisonStrip_.analogButtonBounds().toNearestInt()));
    };
    unisonStrip_.onUndoCheckpoint = [this](const char* lbl) { proc_.pushUndoSnapshot(lbl); };
    addAndMakeVisible(unisonStrip_);
    unisonStrip_.syncFromProcessor(proc_.midiCc());
    buildGeometry();
}

void Sq80Panel::buildGeometry() {
    buttons_.clear();
    buttons_.reserve(51u);

    faceplateRect_ = {188.0f, 28.0f, 1232.0f, 260.0f};
    diskTrayRect_ = {16.0f, 28.0f, 152.0f, 168.0f};
    floppyRect_ = {16.0f, 212.0f, 152.0f, 76.0f};
    floppyLedRect_ = {30.0f, 266.0f, 8.0f, 4.0f};
    wheelBayRect_ = {16.0f, 330.0f, 152.0f, 174.0f};
    pitchWheelRect_ = {50.0f, 352.0f, 26.0f, 118.0f};
    modWheelRect_ = {112.0f, 352.0f, 26.0f, 118.0f};

    volSliderRect_ = {312.0f, 92.0f, 20.0f, 138.0f};
    dataSliderRect_ = {490.0f, 102.0f, 20.0f, 128.0f};
    vfdRect_ = {538.0f, 115.0f, 346.0f, 76.0f};
    unisonRect_ = {538.0f, 227.0f, 418.0f, 48.0f};
    cartSlotRect_ = {1362.0f, 132.0f, 44.0f, 50.0f};

    vfd_.setBounds(vfdRect_.toNearestInt());
    unisonStrip_.setBounds(unisonRect_.toNearestInt());

    constexpr float kBw = 24.0f;
    constexpr float kBh = 13.0f;

    auto addBtn = [this](sq80::Sq80Button id, float x, float y, CapStyle style,
                         const char* t1 = "", const char* t2 = "",
                         const char* bot = "", const char* left = "", int arrow = 0) {
        buttons_.push_back({id, {x, y, kBw, kBh}, style, t1, t2, bot, left, arrow});
    };

    // Zone 1: Banks (8 buttons)
    addBtn(sq80::Sq80Button::Seq, 354.0f, 70.0f, CapStyle::Cyan, "SEQ");
    addBtn(sq80::Sq80Button::CartA, 354.0f, 118.0f, CapStyle::LightGrey, "Cart A");
    addBtn(sq80::Sq80Button::CartB, 354.0f, 166.0f, CapStyle::LightGrey, "Cart B");
    addBtn(sq80::Sq80Button::Internal, 354.0f, 214.0f, CapStyle::LightGrey, "Internal");
    addBtn(sq80::Sq80Button::Bank1, 396.0f, 70.0f, CapStyle::LightGrey, "SEQ 1\xC2\xB7""4", "", "", "1");
    addBtn(sq80::Sq80Button::Bank2, 396.0f, 118.0f, CapStyle::LightGrey, "SEQ 2\xC2\xB7""5", "", "", "2");
    addBtn(sq80::Sq80Button::Bank3, 396.0f, 166.0f, CapStyle::LightGrey, "SEQ 3\xC2\xB7""6", "", "", "3");
    addBtn(sq80::Sq80Button::Bank4, 396.0f, 214.0f, CapStyle::LightGrey, "Song 1\xC2\xB7""2", "", "", "4");

    // Zone 2: Data Entry (4 buttons)
    addBtn(sq80::Sq80Button::Compare, 448.0f, 70.0f, CapStyle::Crimson, "Compare");
    addBtn(sq80::Sq80Button::Write, 488.0f, 70.0f, CapStyle::Crimson, "Write");
    addBtn(sq80::Sq80Button::Up, 448.0f, 148.0f, CapStyle::LightGrey, "", "", "", "", 1);
    addBtn(sq80::Sq80Button::Down, 448.0f, 200.0f, CapStyle::LightGrey, "", "", "", "", -1);

    // Zone 3: 10 soft buttons aligned with VFD columns 6..11, 13..18, 20..25, 27..32, 34..39
    static constexpr sq80::Sq80Button kTopSoft[5] = {
        sq80::Sq80Button::SoftTop1, sq80::Sq80Button::SoftTop2, sq80::Sq80Button::SoftTop3,
        sq80::Sq80Button::SoftTop4, sq80::Sq80Button::SoftTop5
    };
    static constexpr sq80::Sq80Button kBotSoft[5] = {
        sq80::Sq80Button::SoftBot1, sq80::Sq80Button::SoftBot2, sq80::Sq80Button::SoftBot3,
        sq80::Sq80Button::SoftBot4, sq80::Sq80Button::SoftBot5
    };
    for (int i = 0; i < 5; ++i) {
        const float cx = vfdRect_.getX() + vfd_.softColumnCentreX(i);
        addBtn(kTopSoft[i], std::round(cx - kBw * 0.5f), 82.0f, CapStyle::LightGrey);
        addBtn(kBotSoft[i], std::round(cx - kBw * 0.5f), 210.0f, CapStyle::LightGrey);
    }

    // Zone 4: Sequencer & System (12 buttons)
    addBtn(sq80::Sq80Button::Master, 988.0f, 66.0f, CapStyle::LightGrey, "Master");
    addBtn(sq80::Sq80Button::Storage, 1032.0f, 66.0f, CapStyle::LightGrey, "Storage", "", "Disk");
    addBtn(sq80::Sq80Button::Midi, 1076.0f, 66.0f, CapStyle::LightGrey, "MIDI");

    addBtn(sq80::Sq80Button::CreateErase, 988.0f, 128.0f, CapStyle::Cyan, "Create", "Erase");
    addBtn(sq80::Sq80Button::Edit, 1032.0f, 128.0f, CapStyle::Cyan, "Edit");
    addBtn(sq80::Sq80Button::Control, 1076.0f, 128.0f, CapStyle::Cyan, "Control");

    addBtn(sq80::Sq80Button::Select, 988.0f, 178.0f, CapStyle::Cyan, "Select", "");
    addBtn(sq80::Sq80Button::MixMidi, 1032.0f, 178.0f, CapStyle::Cyan, "Mix\xC2\xB7MIDI", "");
    addBtn(sq80::Sq80Button::Locate, 1076.0f, 178.0f, CapStyle::Cyan, "Locate");

    addBtn(sq80::Sq80Button::Record, 988.0f, 218.0f, CapStyle::Cyan, "Record");
    addBtn(sq80::Sq80Button::StopCont, 1032.0f, 218.0f, CapStyle::Cyan, "Stop\xC2\xB7""Cont");
    addBtn(sq80::Sq80Button::Play, 1076.0f, 218.0f, CapStyle::Cyan, "Play");

    // Zone 5: Voice (17 buttons)
    addBtn(sq80::Sq80Button::Osc1, 1142.0f, 66.0f, CapStyle::Crimson, "OSC 1");
    addBtn(sq80::Sq80Button::Osc2, 1142.0f, 104.0f, CapStyle::Crimson, "OSC 2");
    addBtn(sq80::Sq80Button::Osc3, 1142.0f, 142.0f, CapStyle::Crimson, "OSC 3");

    addBtn(sq80::Sq80Button::Dca1, 1198.0f, 66.0f, CapStyle::Taupe, "DCA 1");
    addBtn(sq80::Sq80Button::Dca2, 1198.0f, 104.0f, CapStyle::Taupe, "DCA 2");
    addBtn(sq80::Sq80Button::Dca3, 1198.0f, 142.0f, CapStyle::Taupe, "DCA 3");

    addBtn(sq80::Sq80Button::Filter, 1254.0f, 104.0f, CapStyle::Taupe, "Filter");
    addBtn(sq80::Sq80Button::Dca4, 1310.0f, 104.0f, CapStyle::Taupe, "DCA 4", "", "pan");

    addBtn(sq80::Sq80Button::Lfo1, 1164.0f, 180.0f, CapStyle::Taupe, "LFO 1");
    addBtn(sq80::Sq80Button::Lfo2, 1204.0f, 180.0f, CapStyle::Taupe, "LFO 2");
    addBtn(sq80::Sq80Button::Lfo3, 1244.0f, 180.0f, CapStyle::Taupe, "LFO 3");
    addBtn(sq80::Sq80Button::Modes, 1310.0f, 180.0f, CapStyle::Taupe, "Modes");

    addBtn(sq80::Sq80Button::Env1, 1144.0f, 218.0f, CapStyle::Taupe, "ENV 1");
    addBtn(sq80::Sq80Button::Env2, 1184.0f, 218.0f, CapStyle::Taupe, "ENV 2");
    addBtn(sq80::Sq80Button::Env3, 1224.0f, 218.0f, CapStyle::Taupe, "ENV 3");
    addBtn(sq80::Sq80Button::Env4, 1264.0f, 218.0f, CapStyle::Taupe, "ENV 4");
    addBtn(sq80::Sq80Button::SplitLayer, 1310.0f, 218.0f, CapStyle::Taupe, "Split\xC2\xB7Layer");

    resized();
}

void Sq80Panel::resized() {
    const float stripY = static_cast<float>(currentLogicalH() - kStripH);
    unisonStrip_.setBounds(unisonRect_.toNearestInt());
    keybed_.setVisible(keybedVisible_);
    if (keybedVisible_)
        keybed_.setBounds(188, 330, 1232, 178);

    scopeRect_ = {16.0f, stripY + 4.0f, 148.0f, 20.0f};
    for (int v = 0; v < 8; ++v)
        voiceLedRects_[static_cast<size_t>(v)] = {188.0f + static_cast<float>(v) * 24.0f, stripY + 10.0f, 8.0f, 8.0f};
    midiLedRect_ = {416.0f, stripY + 10.0f, 8.0f, 8.0f};
    romBadgeRect_ = {1046.0f, stripY + 4.0f, 196.0f, 20.0f};
}

void Sq80Panel::setKeybedVisible(bool visible) {
    if (keybedVisible_ == visible)
        return;
    if (!visible) {
        keybed_.releaseMouseNote();
        if (dragTarget_ == DragTarget::PitchWheel || pitchBend14_ != 8192) {
            if (dragTarget_ == DragTarget::PitchWheel)
                dragTarget_ = DragTarget::None;
            pitchBend14_ = 8192;
            proc_.sendUiPitchBend(8192);
        }
    }
    keybedVisible_ = visible;
    cachedChassisH_ = 0;
    resized();
    markFrameDirty();
}

void Sq80Panel::setSnapshot(const sq80_plugin::UiSnapshot& snap) {
    unisonStrip_.setScrollWheelEnabled(proc_.extendedSettings().scrollWheelEnabled);
    unisonStrip_.syncFromProcessor(proc_.midiCc());
    const int nextPitch = (dragTarget_ != DragTarget::PitchWheel) ? snap.pitchBend14 : pitchBend14_;
    const int nextMod = (dragTarget_ != DragTarget::ModWheel) ? snap.modWheel7 : modWheel7_;

    const bool vfdChanged = !hasPaintedOnce_
        || snap.vfdRevision != snap_.vfdRevision
        || snap.vfdCursorPos != snap_.vfdCursorPos
        || snap.vfdCursorVisible != snap_.vfdCursorVisible
        || snap.vfdCursorBlink != snap_.vfdCursorBlink
        || snap.vfdChars != snap_.vfdChars
        || snap.vfdUnderline != snap_.vfdUnderline;

    if (snap.heldNotesLo != snap_.heldNotesLo || snap.heldNotesHi != snap_.heldNotesHi)
        keybed_.setHeldNotes(snap.heldNotesLo, snap.heldNotesHi);

    bool voiceChanged = false;
    bool anyVoiceLit = false;
    for (size_t v = 0; v < 8; ++v) {
        const float nv = snap.voiceLevels[v];
        const float ov = snap_.voiceLevels[v];
        if (nv > 0.02f) anyVoiceLit = true;
        if (std::abs(nv - ov) > 0.006f || (nv <= 0.02f && ov > 0.02f))
            voiceChanged = true;
    }

    const bool hasAudioNow = anyVoiceLit || snap.peakL > 0.002f || snap.peakR > 0.002f;
    const bool meterChanged = std::abs(snap.peakL - snap_.peakL) > 0.004f
        || std::abs(snap.peakR - snap_.peakR) > 0.004f
        || (snap.peakL <= 0.001f && snap_.peakL > 0.001f)
        || (snap.peakR <= 0.001f && snap_.peakR > 0.001f);

    const bool visualChanged = vfdChanged
        || voiceChanged
        || meterChanged
        || hasAudioNow
        || prevHadAudio_
        || nextPitch != pitchBend14_
        || nextMod != modWheel7_
        || snap.dataSlider7 != snap_.dataSlider7
        || std::abs(snap.masterVol01 - snap_.masterVol01) > 0.002f
        || snap.romLoaded != snap_.romLoaded
        || snap.authenticDac != snap_.authenticDac
        || snap.cartALoaded != snap_.cartALoaded
        || snap.cartBLoaded != snap_.cartBLoaded
        || snap.midiActivity != snap_.midiActivity
        || std::memcmp(snap.patchName, snap_.patchName, sizeof(snap.patchName)) != 0
        || std::memcmp(snap.romVersion, snap_.romVersion, sizeof(snap.romVersion)) != 0;

    snap_ = snap;
    pitchBend14_ = nextPitch;
    modWheel7_ = nextMod;
    prevHadAudio_ = hasAudioNow;

    if (vfdChanged) {
        vfd_.setState(snap.vfdChars.data(), snap.vfdUnderline.data(),
                      snap.vfdCursorPos, snap.vfdCursorVisible, snap.vfdCursorBlink);
    }
    if (visualChanged)
        markFrameDirty();
}

void Sq80Panel::setBlinkPhase(bool phaseOn) {
    vfd_.setBlinkPhase(phaseOn);
    if (snap_.vfdCursorVisible && snap_.vfdCursorBlink)
        markFrameDirty();
}

void Sq80Panel::releaseAllInputs() {
    unisonStrip_.cancelActiveGesture();
    keybed_.releaseMouseNote();
    if (pressedButtonIdx_ >= 0 && pressedButtonIdx_ < static_cast<int>(buttons_.size()))
        proc_.sendUiButton(buttons_[static_cast<size_t>(pressedButtonIdx_)].id, false);
    pressedButtonIdx_ = -1;
    if (dragTarget_ == DragTarget::Volume) {
        if (auto* p = proc_.apvts().getParameter("master_vol"))
            p->endChangeGesture();
    }
    if (dragTarget_ == DragTarget::DataSlider) {
        if (auto* p = proc_.apvts().getParameter("data_slider"))
            p->endChangeGesture();
    }
    if (dragTarget_ == DragTarget::PitchWheel || pitchBend14_ != 8192) {
        pitchBend14_ = 8192;
        proc_.sendUiPitchBend(8192);
    }
    dragTarget_ = DragTarget::None;
}

int Sq80Panel::hitTestButton(juce::Point<float> pt) const noexcept {
    for (size_t i = 0u; i < buttons_.size(); ++i) {
        if (buttons_[i].rect.expanded(3.0f, 3.0f).contains(pt))
            return static_cast<int>(i);
    }
    return -1;
}

void Sq80Panel::setVolumeFromY(float y) {
    const float t = 1.0f - (y - (volSliderRect_.getY() + 10.0f)) / std::max(1.0f, volSliderRect_.getHeight() - 20.0f);
    const float norm = std::clamp(t, 0.0f, 1.0f);
    snap_.masterVol01 = norm;
    if (auto* p = proc_.apvts().getParameter("master_vol"))
        p->setValueNotifyingHost(norm);
    markFrameDirty();
}

void Sq80Panel::setDataSliderFromY(float y) {
    const float t = 1.0f - (y - (dataSliderRect_.getY() + 10.0f)) / std::max(1.0f, dataSliderRect_.getHeight() - 20.0f);
    const float norm = std::clamp(t, 0.0f, 1.0f);
    snap_.dataSlider7 = static_cast<int>(std::lround(norm * 127.0f));
    if (auto* p = proc_.apvts().getParameter("data_slider"))
        p->setValueNotifyingHost(norm);
    markFrameDirty();
}

void Sq80Panel::setPitchFromY(float y) {
    const float t = 1.0f - (y - (pitchWheelRect_.getY() + 10.0f)) / std::max(1.0f, pitchWheelRect_.getHeight() - 20.0f);
    pitchBend14_ = static_cast<int>(std::lround(std::clamp(t, 0.0f, 1.0f) * 16383.0f));
    proc_.sendUiPitchBend(pitchBend14_);
    markFrameDirty();
}

void Sq80Panel::setModFromY(float y) {
    const float t = 1.0f - (y - (modWheelRect_.getY() + 10.0f)) / std::max(1.0f, modWheelRect_.getHeight() - 20.0f);
    modWheel7_ = static_cast<int>(std::lround(std::clamp(t, 0.0f, 1.0f) * 127.0f));
    proc_.sendUiModWheel(modWheel7_);
    markFrameDirty();
}

void Sq80Panel::mouseDown(const juce::MouseEvent& e) {
    const auto pt = e.position;
    const auto screenBox = [this](juce::Rectangle<float> r) {
        return localAreaToGlobal(r.toNearestInt());
    };

    if (isPopupTrigger(e)) {
        if (volSliderRect_.expanded(6.0f).contains(pt) && cb_.onShowParamMenu) {
            cb_.onShowParamMenu("master_vol", screenBox(volSliderRect_));
            return;
        }
        if (dataSliderRect_.expanded(6.0f).contains(pt) && cb_.onShowParamMenu) {
            cb_.onShowParamMenu("data_slider", screenBox(dataSliderRect_));
            return;
        }
        return;
    }

    if (romBadgeRect_.contains(pt) && cb_.onRomBadgeClicked) {
        cb_.onRomBadgeClicked();
        return;
    }
    if (cartSlotRect_.expanded(4.0f).contains(pt) && cb_.onCartridgeClicked) {
        cb_.onCartridgeClicked();
        return;
    }
    if (volSliderRect_.expanded(6.0f).contains(pt)) {
        dragTarget_ = DragTarget::Volume;
        if (auto* p = proc_.apvts().getParameter("master_vol"))
            p->beginChangeGesture();
        setVolumeFromY(pt.y);
        return;
    }
    if (dataSliderRect_.expanded(6.0f).contains(pt)) {
        dragTarget_ = DragTarget::DataSlider;
        if (auto* p = proc_.apvts().getParameter("data_slider"))
            p->beginChangeGesture();
        setDataSliderFromY(pt.y);
        return;
    }
    if (keybedVisible_ && pitchWheelRect_.expanded(6.0f).contains(pt)) {
        dragTarget_ = DragTarget::PitchWheel;
        setPitchFromY(pt.y);
        return;
    }
    if (keybedVisible_ && modWheelRect_.expanded(6.0f).contains(pt)) {
        dragTarget_ = DragTarget::ModWheel;
        setModFromY(pt.y);
        return;
    }

    const int bi = hitTestButton(pt);
    if (bi >= 0) {
        dragTarget_ = DragTarget::Button;
        pressedButtonIdx_ = bi;
        proc_.sendUiButton(buttons_[static_cast<size_t>(bi)].id, true);
        markFrameDirty();
    }
}

void Sq80Panel::mouseDrag(const juce::MouseEvent& e) {
    if (dragTarget_ == DragTarget::Volume) { setVolumeFromY(e.position.y); return; }
    if (dragTarget_ == DragTarget::DataSlider) { setDataSliderFromY(e.position.y); return; }
    if (dragTarget_ == DragTarget::PitchWheel) { setPitchFromY(e.position.y); return; }
    if (dragTarget_ == DragTarget::ModWheel) { setModFromY(e.position.y); return; }
}

void Sq80Panel::mouseUp(const juce::MouseEvent& e) {
    if (e.mods.isRightButtonDown() && !e.mods.isLeftButtonDown())
        return;
    if (dragTarget_ == DragTarget::Button && pressedButtonIdx_ >= 0) {
        proc_.sendUiButton(buttons_[static_cast<size_t>(pressedButtonIdx_)].id, false);
        pressedButtonIdx_ = -1;
    }
    if (dragTarget_ == DragTarget::Volume) {
        if (auto* p = proc_.apvts().getParameter("master_vol"))
            p->endChangeGesture();
    }
    if (dragTarget_ == DragTarget::DataSlider) {
        if (auto* p = proc_.apvts().getParameter("data_slider"))
            p->endChangeGesture();
    }
    if (dragTarget_ == DragTarget::PitchWheel || pitchBend14_ != 8192) {
        pitchBend14_ = 8192;
        proc_.sendUiPitchBend(8192);
    }
    dragTarget_ = DragTarget::None;
    markFrameDirty();
}

void Sq80Panel::mouseDoubleClick(const juce::MouseEvent& e) {
    if (isPopupTrigger(e))
        return;
    // Release any click-2 mouseDown button/wheel/gesture before resetting so controls never stick or nest.
    releaseAllInputs();

    if (volSliderRect_.expanded(6.0f).contains(e.position)) {
        proc_.midiCc().resetParamToDefault("master_vol");
        if (auto* p = proc_.apvts().getParameter("master_vol"))
            snap_.masterVol01 = p->getDefaultValue();
        markFrameDirty();
        return;
    }
    if (dataSliderRect_.expanded(6.0f).contains(e.position)) {
        proc_.midiCc().clearOverride("data_slider");
        if (auto* p = proc_.apvts().getParameter("data_slider")) {
            const bool sameHost = std::abs(p->getValue() - 0.5f) < 1e-6f;
            p->beginChangeGesture();
            p->setValueNotifyingHost(0.5f);
            if (sameHost)
                p->sendValueChangedMessageToListeners(0.5f);
            p->endChangeGesture();
            snap_.dataSlider7 = 64;
            markFrameDirty();
        }
        return;
    }
    if (keybedVisible_ && modWheelRect_.expanded(6.0f).contains(e.position)) {
        modWheel7_ = 0;
        proc_.sendUiModWheel(0);
        markFrameDirty();
    }
}

void Sq80Panel::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) {
    if (!proc_.extendedSettings().scrollWheelEnabled || std::abs(wheel.deltaY) < 1e-4f || dragTarget_ != DragTarget::None)
        return;
    const float dir = (wheel.deltaY > 0.0f) ? 1.0f : -1.0f;
    if (volSliderRect_.expanded(6.0f).contains(e.position)) {
        if (auto* p = proc_.apvts().getParameter("master_vol")) {
            const float step = e.mods.isShiftDown() ? 0.01f : 0.04f;
            const float next = std::clamp(snap_.masterVol01 + dir * step, 0.0f, 1.0f);
            p->beginChangeGesture();
            p->setValueNotifyingHost(next);
            p->endChangeGesture();
            snap_.masterVol01 = next;
            markFrameDirty();
        }
        return;
    }
    if (dataSliderRect_.expanded(6.0f).contains(e.position)) {
        if (auto* p = proc_.apvts().getParameter("data_slider")) {
            const int step = e.mods.isShiftDown() ? 1 : 4;
            const int next = std::clamp(snap_.dataSlider7 + static_cast<int>(dir) * step, 0, 127);
            p->beginChangeGesture();
            p->setValueNotifyingHost(static_cast<float>(next) / 127.0f);
            p->endChangeGesture();
            snap_.dataSlider7 = next;
            markFrameDirty();
        }
        return;
    }
    if (keybedVisible_ && modWheelRect_.expanded(6.0f).contains(e.position)) {
        const int step = e.mods.isShiftDown() ? 1 : 6;
        modWheel7_ = std::clamp(modWheel7_ + static_cast<int>(dir) * step, 0, 127);
        proc_.sendUiModWheel(modWheel7_);
        markFrameDirty();
    }
}

void Sq80Panel::mouseMove(const juce::MouseEvent& e) {
    const int bi = hitTestButton(e.position);
    if (bi != hoverButtonIdx_) {
        hoverButtonIdx_ = bi;
        markFrameDirty();
    }
}

void Sq80Panel::mouseExit(const juce::MouseEvent&) {
    if (hoverButtonIdx_ < 0)
        return;
    hoverButtonIdx_ = -1;
    markFrameDirty();
}

void Sq80Panel::paintSq80Wordmark(juce::Graphics& g, juce::Rectangle<float> r) const {
    g.setColour(kLogoInk);
#if OPENAM_SQ80_TRADEMARK_FREE
    g.setFont(Sq80Fonts::make(Sq80Fonts::archivoBoldItalic(), 34.0f, -0.02f));
    g.drawText("OA|80", r.expanded(4.0f, 4.0f), juce::Justification::centredLeft);
#else
    const float x = r.getX();
    const float y = r.getY();
    const float h = r.getHeight();
    const float t = 5.4f;
    const float gw = 20.0f;
    const float gap = 4.2f;
    const float slant = 3.5f;
    auto skewX = [&](float px, float py) {
        return px + (1.0f - (py - y) / h) * slant;
    };
    auto drawBar = [&](float bx, float by, float bw, float bh) {
        juce::Path p;
        p.addQuadrilateral(skewX(bx, by), by,
                           skewX(bx + bw, by), by,
                           skewX(bx + bw, by + bh), by + bh,
                           skewX(bx, by + bh), by + bh);
        g.fillPath(p);
    };

    // S
    float cx = x;
    drawBar(cx, y, gw, t);
    drawBar(cx, y, t, h * 0.52f);
    drawBar(cx, y + h * 0.43f, gw, t);
    drawBar(cx + gw - t, y + h * 0.43f, t, h * 0.57f);
    drawBar(cx, y + h - t, gw, t);

    // Q with dropped diagonal/stepped tail
    cx += gw + gap;
    drawBar(cx, y, gw, t);
    drawBar(cx, y, t, h);
    drawBar(cx + gw - t, y, t, h);
    drawBar(cx, y + h - t, gw, t);
    drawBar(cx + gw - t * 1.15f, y + h - t, t, 8.0f);
    drawBar(cx + gw - t * 1.15f, y + h + 2.6f, 10.5f, t);

    // Subtle vertical divider stem between Q and 8 (matching real SQ-80 silkscreen)
    drawBar(cx + gw + 1.5f, y + 4.0f, 1.8f, h - 10.0f);

    // 8
    cx += gw + gap + 1.5f;
    drawBar(cx, y, gw, t);
    drawBar(cx, y, t, h);
    drawBar(cx + gw - t, y, t, h);
    drawBar(cx, y + h * 0.43f, gw, t);
    drawBar(cx, y + h - t, gw, t);

    // 0
    cx += gw + gap;
    drawBar(cx, y, gw, t);
    drawBar(cx, y, t, h);
    drawBar(cx + gw - t, y, t, h);
    drawBar(cx, y + h - t, gw, t);
#endif
}

void Sq80Panel::paintOpenAmLipBadge(juce::Graphics& g, juce::Rectangle<float> r) const {
    g.setColour(kLogoInk.withAlpha(0.92f));
    g.drawRoundedRectangle(r, 4.0f, 1.6f);
    g.setFont(Sq80Fonts::make(Sq80Fonts::jostBold(), 18.0f, 0.08f));
    g.drawText("OPENAM", r.translated(0.0f, -0.5f), juce::Justification::centred);
}

void Sq80Panel::paintEnvelopeDiagram(juce::Graphics& g, juce::Rectangle<float> r) const {
    const float x = r.getX();
    const float y = r.getY();
    const float w = r.getWidth();
    const float zeroY = y + 54.0f;

    // Horizontal zero axis & scale dots
    g.setColour(kLegendInk.withAlpha(0.75f));
    g.drawLine(x + 12.0f, zeroY, x + w - 2.0f, zeroY, 0.8f);
    for (int i = 0; i <= 4; ++i) {
        const float dy = y + 14.0f + static_cast<float>(i) * 20.0f;
        g.fillEllipse(x + 10.5f, dy - 1.0f, 2.0f, 2.0f);
    }

    // Main envelope trajectory (T1 -> L1 -> T2 -> L2 -> T3 -> L3 -> sustain -> T4 -> 0)
    juce::Path env;
    env.startNewSubPath(x + 13.0f, zeroY);
    env.lineTo(x + 24.0f, y + 14.0f);
    env.lineTo(x + 36.0f, y + 92.0f);
    env.lineTo(x + 48.0f, y + 32.0f);
    env.lineTo(x + 56.0f, y + 32.0f);
    env.lineTo(x + 65.0f, zeroY);
    g.setColour(kLegendInk.withAlpha(0.95f));
    g.strokePath(env, juce::PathStrokeType(1.1f));

    // Secondary velocity-scaled trace (T1V / LV)
    juce::Path envV;
    envV.startNewSubPath(x + 13.0f, zeroY);
    envV.lineTo(x + 29.0f, y + 23.0f);
    envV.lineTo(x + 39.0f, y + 83.0f);
    envV.lineTo(x + 50.0f, y + 39.0f);
    envV.lineTo(x + 56.0f, y + 39.0f);
    envV.lineTo(x + 65.0f, zeroY);
    g.setColour(kLegendInk.withAlpha(0.60f));
    g.strokePath(envV, juce::PathStrokeType(0.8f));

    // Vertical T1V tick markers
    g.setColour(kLegendInk.withAlpha(0.75f));
    g.drawLine(x + 24.0f, y + 6.0f, x + 24.0f, y + 11.0f, 0.7f);
    g.drawLine(x + 29.0f, y + 6.0f, x + 29.0f, y + 11.0f, 0.7f);

    g.setColour(kLegendInk.withAlpha(0.92f));
    g.setFont(Sq80Fonts::make(Sq80Fonts::archivoCondBold(), 6.5f));
    g.drawText("+63", static_cast<int>(x - 6.0f), static_cast<int>(y + 9.5f), 14, 9, juce::Justification::centredRight);
    g.drawText("0", static_cast<int>(x - 6.0f), static_cast<int>(zeroY - 4.5f), 14, 9, juce::Justification::centredRight);
    g.drawText("-63", static_cast<int>(x - 6.0f), static_cast<int>(y + 88.0f), 14, 9, juce::Justification::centredRight);
    g.drawText("T1V", static_cast<int>(x + 31.0f), static_cast<int>(y + 2.0f), 18, 9, juce::Justification::centredLeft);
    g.drawText("L1", static_cast<int>(x + 12.0f), static_cast<int>(y + 4.0f), 12, 8, juce::Justification::centred);
    g.drawText("L2", static_cast<int>(x + 39.0f), static_cast<int>(y + 88.0f), 12, 8, juce::Justification::centredLeft);
    g.drawText("L3", static_cast<int>(x + 44.0f), static_cast<int>(y + 22.0f), 14, 8, juce::Justification::centred);
    g.drawText("LV", static_cast<int>(x + 57.5f), static_cast<int>(y + 27.0f), 12, 8, juce::Justification::centredLeft);
    g.drawText("T1", static_cast<int>(x + 6.0f), static_cast<int>(y + 28.0f), 12, 8, juce::Justification::centredRight);
    g.drawText("T2", static_cast<int>(x + 28.0f), static_cast<int>(y + 39.0f), 12, 8, juce::Justification::centredLeft);
    g.drawText("T3", static_cast<int>(x + 34.0f), static_cast<int>(y + 31.0f), 11, 8, juce::Justification::centredRight);
    g.drawText("T4", static_cast<int>(x + 62.0f), static_cast<int>(y + 38.0f), 11, 8, juce::Justification::centredLeft);

    // Tiny vertical key-trigger ticks
    g.setColour(kLegendInk.withAlpha(0.70f));
    g.drawLine(x + 13.0f, zeroY + 1.5f, x + 13.0f, zeroY + 5.0f, 0.7f);
    g.drawLine(x + 56.0f, zeroY + 1.5f, x + 56.0f, zeroY + 5.0f, 0.7f);

    g.setColour(kLegendInk.withAlpha(0.88f));
    g.setFont(Sq80Fonts::make(Sq80Fonts::archivoCondBold(), 5.8f));
    g.drawText("Key", static_cast<int>(x + 14.0f), static_cast<int>(zeroY + 4.0f), 15, 7, juce::Justification::centredLeft);
    g.drawText("Down", static_cast<int>(x + 14.0f), static_cast<int>(zeroY + 10.0f), 18, 7, juce::Justification::centredLeft);
    g.drawText("Key", static_cast<int>(x + 50.0f), static_cast<int>(zeroY + 4.0f), 15, 7, juce::Justification::centredLeft);
    g.drawText("Up", static_cast<int>(x + 51.0f), static_cast<int>(zeroY + 10.0f), 15, 7, juce::Justification::centredLeft);

    g.setFont(Sq80Fonts::make(Sq80Fonts::archivoCondBold(), 7.0f));
    g.drawText("Envelope Parameters", static_cast<int>(x - 4.0f), static_cast<int>(y + 98.0f),
               static_cast<int>(w + 8.0f), 10, juce::Justification::centred);
}

void Sq80Panel::paintVoiceRouting(juce::Graphics& g) const {
    g.setColour(kLegendInk.withAlpha(0.92f));
    const float lw = 1.25f;

    // Sync path: OSC 1 left -> down -> OSC 2 left (broken around "Sync" text)
    g.drawLine(1141.0f, 72.5f, 1132.0f, 72.5f, lw);
    g.drawLine(1132.0f, 72.5f, 1132.0f, 82.0f, lw);
    drawArrowHead(g, 1132.0f, 82.5f, 0.0f, 1.0f, 4.2f);
    g.drawLine(1132.0f, 99.0f, 1132.0f, 110.5f, lw);
    g.drawLine(1132.0f, 110.5f, 1141.0f, 110.5f, lw);

    // OSC 1 -> DCA 1, OSC 2 -> DCA 2, OSC 3 -> DCA 3
    g.drawLine(1167.0f, 72.5f, 1197.0f, 72.5f, lw);
    g.drawLine(1167.0f, 110.5f, 1197.0f, 110.5f, lw);
    g.drawLine(1167.0f, 148.5f, 1197.0f, 148.5f, lw);

    // AM tap: OSC 1 right -> diagonal -> DCA 2 left
    g.drawLine(1167.0f, 75.0f, 1173.0f, 75.0f, lw);
    g.drawLine(1173.0f, 75.0f, 1191.0f, 107.0f, lw);
    drawArrowHead(g, 1185.0f, 96.5f, 18.0f, 32.0f, 4.5f);
    g.drawLine(1191.0f, 107.0f, 1197.0f, 107.0f, lw);

    // DCA 1..3 -> Filter
    g.drawLine(1223.0f, 72.5f, 1230.0f, 72.5f, lw);
    g.drawLine(1230.0f, 72.5f, 1246.0f, 106.5f, lw);
    g.drawLine(1246.0f, 106.5f, 1253.0f, 106.5f, lw);

    g.drawLine(1223.0f, 110.5f, 1253.0f, 110.5f, lw);

    g.drawLine(1223.0f, 148.5f, 1230.0f, 148.5f, lw);
    g.drawLine(1230.0f, 148.5f, 1246.0f, 114.5f, lw);
    g.drawLine(1246.0f, 114.5f, 1253.0f, 114.5f, lw);

    // Filter -> DCA 4
    g.drawLine(1279.0f, 110.5f, 1309.0f, 110.5f, lw);

    // DCA 4 -> Left / Right stereo output fork
    g.drawLine(1335.0f, 107.5f, 1347.0f, 107.5f, lw);
    g.drawLine(1347.0f, 107.5f, 1347.0f, 76.0f, lw);
    g.drawLine(1335.0f, 113.5f, 1347.0f, 113.5f, lw);
    g.drawLine(1347.0f, 113.5f, 1347.0f, 146.0f, lw);

    g.setFont(Sq80Fonts::make(Sq80Fonts::archivoCondBoldItalic(), 8.0f));
    g.drawText("Sync", 1121, 85, 22, 11, juce::Justification::centred);
    g.drawText("AM", 1179, 80, 18, 11, juce::Justification::centred);
    g.drawText("Left", 1320, 72, 22, 10, juce::Justification::centredRight);
    g.drawText("Right", 1318, 140, 24, 10, juce::Justification::centredRight);
}

void Sq80Panel::paintLeftCheek(juce::Graphics& g) const {
    // Deep recessed matte-black disk storage tray with 3D sloped cavity walls
    g.setColour(juce::Colour(0xff090a0b));
    g.fillRoundedRectangle(diskTrayRect_.expanded(1.8f), 2.8f);
    juce::ColourGradient trayGrad(juce::Colour(0xff101112), diskTrayRect_.getX(), diskTrayRect_.getY() + 30.0f,
                                  juce::Colour(0xff26292b), diskTrayRect_.getX(), diskTrayRect_.getBottom(), false);
    g.setGradientFill(trayGrad);
    g.fillRect(diskTrayRect_);
    // Inner slanted rear wall with soft vertical shading
    juce::Path rearWall;
    rearWall.addQuadrilateral(diskTrayRect_.getX(), diskTrayRect_.getY(),
                              diskTrayRect_.getRight(), diskTrayRect_.getY(),
                              diskTrayRect_.getRight() - 10.0f, diskTrayRect_.getY() + 36.0f,
                              diskTrayRect_.getX() + 10.0f, diskTrayRect_.getY() + 36.0f);
    juce::ColourGradient rwGrad(juce::Colour(0xff070808), diskTrayRect_.getX(), diskTrayRect_.getY(),
                                juce::Colour(0xff151718), diskTrayRect_.getX(), diskTrayRect_.getY() + 36.0f, false);
    g.setGradientFill(rwGrad);
    g.fillPath(rearWall);
    // Subtle angled left/right inner cheek walls
    juce::Path leftWall;
    leftWall.addQuadrilateral(diskTrayRect_.getX(), diskTrayRect_.getY(),
                              diskTrayRect_.getX() + 10.0f, diskTrayRect_.getY() + 36.0f,
                              diskTrayRect_.getX() + 7.0f, diskTrayRect_.getBottom(),
                              diskTrayRect_.getX(), diskTrayRect_.getBottom());
    g.setColour(juce::Colour(0xff16181a));
    g.fillPath(leftWall);
    juce::Path rightWall;
    rightWall.addQuadrilateral(diskTrayRect_.getRight(), diskTrayRect_.getY(),
                               diskTrayRect_.getRight(), diskTrayRect_.getBottom(),
                               diskTrayRect_.getRight() - 7.0f, diskTrayRect_.getBottom(),
                               diskTrayRect_.getRight() - 10.0f, diskTrayRect_.getY() + 36.0f);
    g.setColour(juce::Colour(0xff1e2123));
    g.fillPath(rightWall);
    // Subtle crease & front lip specular highlight
    g.setColour(juce::Colour(0x14ffffff));
    g.drawLine(diskTrayRect_.getX() + 10.0f, diskTrayRect_.getY() + 36.0f,
               diskTrayRect_.getRight() - 10.0f, diskTrayRect_.getY() + 36.0f, 0.8f);
    g.setColour(juce::Colour(0x36ffffff));
    g.drawLine(diskTrayRect_.getX() + 1.0f, diskTrayRect_.getBottom() - 0.5f,
               diskTrayRect_.getRight() - 1.0f, diskTrayRect_.getBottom() - 0.5f, 1.1f);

    // 3.5" Floppy disk drive bezel
    g.setColour(juce::Colour(0xff08090a));
    g.fillRoundedRectangle(floppyRect_.expanded(2.0f), 2.5f);
    juce::ColourGradient fGrad(juce::Colour(0xff1a1c1d), floppyRect_.getX(), floppyRect_.getY(),
                               juce::Colour(0xff111213), floppyRect_.getX(), floppyRect_.getBottom(), false);
    g.setGradientFill(fGrad);
    g.fillRect(floppyRect_);
    g.setColour(juce::Colour(0x22ffffff));
    g.drawRect(floppyRect_, 0.8f);

    // Floppy horizontal slot + dust shutter
    const juce::Rectangle<float> slot(floppyRect_.getX() + 12.0f, floppyRect_.getY() + 29.0f,
                                      floppyRect_.getWidth() - 24.0f, 8.5f);
    g.setColour(juce::Colour(0xff040405));
    g.fillRoundedRectangle(slot.expanded(1.0f), 1.8f);
    g.setColour(juce::Colour(0xff202325));
    g.fillRect(slot.reduced(1.5f, 2.2f));
    g.setColour(juce::Colour(0x22ffffff));
    g.drawLine(slot.getX() + 1.0f, slot.getBottom() + 0.5f, slot.getRight() - 1.0f, slot.getBottom() + 0.5f, 0.7f);
    g.setColour(juce::Colour(0xff050607));
    g.fillRoundedRectangle(slot.getCentreX() - 18.0f, slot.getY() - 5.5f, 36.0f, 6.0f, 1.0f);
    g.setColour(juce::Colour(0x1effffff));
    g.drawLine(slot.getCentreX() - 17.0f, slot.getY() - 5.0f, slot.getCentreX() + 17.0f, slot.getY() - 5.0f, 0.6f);

    // Rectangular eject button (right side below slot)
    const juce::Rectangle<float> eject(floppyRect_.getRight() - 38.0f, floppyRect_.getY() + 50.0f, 24.0f, 11.0f);
    g.setColour(juce::Colour(0xff070808));
    g.fillRoundedRectangle(eject.expanded(1.5f), 1.5f);
    juce::ColourGradient eGrad(juce::Colour(0xff2c2f31), eject.getX(), eject.getY(),
                               juce::Colour(0xff191b1c), eject.getX(), eject.getBottom(), false);
    g.setGradientFill(eGrad);
    g.fillRoundedRectangle(eject, 1.0f);
    g.setColour(juce::Colour(0x28ffffff));
    g.drawLine(eject.getX() + 1.0f, eject.getY() + 0.8f, eject.getRight() - 1.0f, eject.getY() + 0.8f, 0.7f);

    // Tiny recessed floppy LED housing
    g.setColour(juce::Colour(0xff050606));
    g.fillRect(floppyLedRect_.expanded(1.0f));
    g.setColour(juce::Colour(0xff1b2b18));
    g.fillRect(floppyLedRect_);

    if (!keybedVisible_)
        return;

    // Slate-grey Pitch / Mod wheel bay
    g.setColour(juce::Colour(0xff0a0b0b));
    g.fillRoundedRectangle(wheelBayRect_.expanded(2.0f), 2.5f);
    juce::ColourGradient wGrad(kSlateTop.darker(0.08f), wheelBayRect_.getX(), wheelBayRect_.getY(),
                               kSlateBot.darker(0.08f), wheelBayRect_.getX(), wheelBayRect_.getBottom(), false);
    g.setGradientFill(wGrad);
    g.fillRect(wheelBayRect_);
    g.setColour(juce::Colour(0x28ffffff));
    g.drawRect(wheelBayRect_, 0.8f);

    // Pitch wheel hourglass graphic
    const float px = pitchWheelRect_.getX() - 15.0f;
    const float py0 = pitchWheelRect_.getY() + 2.0f;
    const float py1 = pitchWheelRect_.getBottom() - 2.0f;
    const float pym = pitchWheelRect_.getCentreY();
    g.setColour(kLegendInk.withAlpha(0.85f));
    g.drawRect(px, py0, 9.0f, py1 - py0, 0.8f);
    juce::Path hg;
    hg.startNewSubPath(px + 1.5f, py0 + 1.0f);
    hg.lineTo(px + 7.5f, py0 + 1.0f);
    hg.lineTo(px + 4.5f, pym);
    hg.closeSubPath();
    hg.startNewSubPath(px + 1.5f, py1 - 1.0f);
    hg.lineTo(px + 7.5f, py1 - 1.0f);
    hg.lineTo(px + 4.5f, pym);
    hg.closeSubPath();
    g.fillPath(hg);

    // Mod wheel tapered upward triangle graphic
    const float mx = modWheelRect_.getX() - 15.0f;
    g.drawRect(mx, py0, 9.0f, py1 - py0, 0.8f);
    juce::Path tri;
    tri.startNewSubPath(mx + 1.5f, py0 + 1.0f);
    tri.lineTo(mx + 7.5f, py0 + 1.0f);
    tri.lineTo(mx + 4.5f, py1 - 1.0f);
    tri.closeSubPath();
    g.fillPath(tri);

    drawSectionTitle(g, 36.0f, 480.0f, "Pitch");
    drawSectionTitle(g, 102.0f, 480.0f, "Mod");
}

void Sq80Panel::paintStaticChassis(juce::Graphics& g) const {
    const int h = currentLogicalH();

    // Outer matte charcoal-black steel shell
    juce::ColourGradient shell(kChassisTop, 0.0f, 0.0f, kChassisDeep, 0.0f, static_cast<float>(h), false);
    g.setGradientFill(shell);
    g.fillRect(0, 0, kLogicalW, h);

    // Top bevel highlight and vertical seam between left cheek and main body
    g.setColour(juce::Colour(0x28ffffff));
    g.drawLine(0.0f, 0.5f, static_cast<float>(kLogicalW), 0.5f, 1.0f);
    g.setColour(juce::Colour(0xff0b0c0c));
    g.fillRect(178.0f, 0.0f, 2.0f, static_cast<float>(h - kStripH));
    g.setColour(juce::Colour(0x18ffffff));
    g.drawLine(180.5f, 0.0f, 180.5f, static_cast<float>(h - kStripH), 0.8f);

    // Upper-lip screws & subtle rear-jack legends (matching real SQ-80)
    drawScrew(g, 198.0f, 14.0f, 3.8f);
    drawScrew(g, 1428.0f, 14.0f, 3.8f);
    g.setColour(kLegendInk.withAlpha(0.55f));
    g.setFont(Sq80Fonts::make(Sq80Fonts::archivoCondBold(), 7.5f));
    g.drawText("Power", 290, 9, 40, 10, juce::Justification::centred);
    g.drawText("Line", 346, 9, 32, 10, juce::Justification::centred);
    g.drawText("Fuse", 396, 9, 32, 10, juce::Justification::centred);
    g.drawText("MIDI  In   Out   Thru", 820, 9, 130, 10, juce::Justification::centred);
    g.drawText("Sustain   Seq   CV/Pedal", 995, 9, 150, 10, juce::Justification::centred);
    g.drawText("Audio Out  L/Mono   Right   Phones", 1185, 9, 200, 10, juce::Justification::centred);

    // Recessed slate-grey faceplate
    g.setColour(juce::Colour(0xff090a0a));
    g.fillRect(faceplateRect_.expanded(2.0f));
    const juce::Rectangle<float> inner = faceplateRect_.withTrimmedTop(11.0f).withTrimmedBottom(11.0f);
    juce::ColourGradient slate(kSlateTop, inner.getX(), inner.getY(),
                               kSlateBot, inner.getX(), inner.getBottom(), false);
    g.setGradientFill(slate);
    g.fillRect(inner);

    // Gentle 11 o'clock studio sheen across anodized faceplate
    juce::ColourGradient sheen(juce::Colour(0x16ffffff), inner.getX() + 180.0f, inner.getY(),
                               juce::Colour(0x00000000), inner.getCentreX() + 340.0f, inner.getBottom(), false);
    g.setGradientFill(sheen);
    g.fillRect(inner);

    // Deterministic fine powder-coat micro-grain
    uint32_t seed = 0x51801987u;
    for (int i = 0; i < 6500; ++i) {
        seed = seed * 1664525u + 1013904223u;
        const float gx = inner.getX() + static_cast<float>((seed >> 16) % static_cast<uint32_t>(inner.getWidth()));
        seed = seed * 1664525u + 1013904223u;
        const float gy = inner.getY() + static_cast<float>((seed >> 16) % static_cast<uint32_t>(inner.getHeight()));
        g.setColour(((seed & 1u) != 0u) ? juce::Colour(0x09ffffff) : juce::Colour(0x09000000));
        g.fillRect(gx, gy, 1.0f, 1.0f);
    }

    // Top crimson-red stripe & bottom silver-grey stripe
    const juce::Rectangle<float> topStripe = faceplateRect_.withHeight(11.0f);
    juce::ColourGradient redG(kCrimsonHi, topStripe.getX(), topStripe.getY(),
                              kCrimsonLo, topStripe.getX(), topStripe.getBottom(), false);
    g.setGradientFill(redG);
    g.fillRect(topStripe);
    g.setColour(juce::Colour(0x33ffffff));
    g.drawLine(topStripe.getX(), topStripe.getY() + 0.5f, topStripe.getRight(), topStripe.getY() + 0.5f, 0.8f);

    const juce::Rectangle<float> botStripe = faceplateRect_.withTop(faceplateRect_.getBottom() - 11.0f);
    juce::ColourGradient silG(kSilver, botStripe.getX(), botStripe.getY(),
                              kSilverLo, botStripe.getX(), botStripe.getBottom(), false);
    g.setGradientFill(silG);
    g.fillRect(botStripe);

    // 4 vertical silver-grey zone dividers
    static constexpr float kDivX[4] = {434.0f, 524.0f, 968.0f, 1116.0f};
    g.setColour(kSilver);
    for (float dx : kDivX)
        g.fillRect(dx, inner.getY(), 4.0f, inner.getHeight());

    // Zone 1 branding: SQ|80 + 4 red pinstripes + subtitle between line 3 & 4
    paintSq80Wordmark(g, {202.0f, 54.0f, 94.0f, 38.0f});
    g.setColour(kCrimson);
    static constexpr float kLineY[4] = {144.0f, 174.0f, 204.0f, 236.0f};
    for (float ly : kLineY)
        g.fillRect(200.0f, ly, 100.0f, 1.5f);
    g.setColour(kLegendInk);
    g.setFont(Sq80Fonts::make(Sq80Fonts::archivoSemiCondBold(), 9.2f, 0.01f));
#if OPENAM_SQ80_TRADEMARK_FREE
    g.drawText("Cross Wave Synth", 198, 213, 104, 15, juce::Justification::centred);
#else
    g.drawText("Cross Wave Synthesizer", 196, 213, 108, 15, juce::Justification::centred);
#endif

    // Section titles with red diagonal slashes
    drawSectionTitle(g, 298.0f, 254.0f, "Volume");
    drawSectionTitle(g, 368.0f, 254.0f, "Banks");
    drawSectionTitle(g, 448.0f, 254.0f, "Data Entry");
    drawSectionTitle(g, 988.0f, 254.0f, "Sequencer");
    drawSectionTitle(g, 1142.0f, 254.0f, "Voice");

    // Envelope Parameters vector diagram & Voice signal-routing diagram
    paintEnvelopeDiagram(g, {892.0f, 104.0f, 68.0f, 106.0f});
    paintVoiceRouting(g);

    // Sequencer "Tracks" rule beneath Select and Mix.MIDI
    g.setColour(kLegendInk.withAlpha(0.88f));
    g.drawLine(986.0f, 165.0f, 1058.0f, 165.0f, 1.0f);
    g.setFont(Sq80Fonts::make(Sq80Fonts::archivoCondBoldItalic(), 8.8f));
    g.drawText("Tracks", 986, 166, 72, 10, juce::Justification::centred);

    // Silkscreen legends for all 51 buttons
    g.setColour(kLegendInk);
    for (const auto& b : buttons_) {
        const float cx = b.rect.getCentreX();
        if (b.topLabel1[0] != '\0') {
            const bool isSelectMix = (b.id == sq80::Sq80Button::Select || b.id == sq80::Sq80Button::MixMidi);
            const bool hasTwo = (b.topLabel2[0] != '\0');
            g.setFont(Sq80Fonts::make(Sq80Fonts::archivoCondBoldItalic(), isSelectMix ? 9.0f : 9.4f, 0.01f));
            const float ly = hasTwo ? (b.rect.getY() - 23.0f) : (isSelectMix ? (b.rect.getY() - 24.0f) : (b.rect.getY() - 14.0f));
            g.drawText(juce::String::fromUTF8(b.topLabel1), static_cast<int>(cx - 24.0f), static_cast<int>(ly), 48, 11, juce::Justification::centred);
            if (hasTwo)
                g.drawText(juce::String::fromUTF8(b.topLabel2), static_cast<int>(cx - 24.0f), static_cast<int>(b.rect.getY() - 13.0f), 48, 11, juce::Justification::centred);
        }
        if (b.bottomLabel[0] != '\0') {
            g.setFont(Sq80Fonts::make(Sq80Fonts::archivoCondBoldItalic(), 9.2f, 0.01f));
            g.drawText(b.bottomLabel, static_cast<int>(cx - 22.0f), static_cast<int>(b.rect.getBottom() + 4.0f), 44, 11, juce::Justification::centred);
        }
        if (b.leftLabel[0] != '\0') {
            g.setFont(Sq80Fonts::make(Sq80Fonts::archivoCondBoldItalic(), 9.8f));
            g.drawText(b.leftLabel, static_cast<int>(b.rect.getX() - 13.0f), static_cast<int>(b.rect.getY() + 1.0f), 10, 12, juce::Justification::centredRight);
        }
        if (b.arrowDir != 0) {
            juce::Path tri;
            const float ay = b.rect.getY() - 10.0f;
            if (b.arrowDir > 0) {
                tri.startNewSubPath(cx, ay - 3.5f);
                tri.lineTo(cx - 4.8f, ay + 2.8f);
                tri.lineTo(cx + 4.8f, ay + 2.8f);
            }
            if (b.arrowDir < 0) {
                tri.startNewSubPath(cx, ay + 2.8f);
                tri.lineTo(cx - 4.8f, ay - 3.5f);
                tri.lineTo(cx + 4.8f, ay - 3.5f);
            }
            tri.closeSubPath();
            g.fillPath(tri);
        }
    }

    // Recessed VFD outer bezel well
    g.setColour(juce::Colour(0xff060809));
    g.fillRoundedRectangle(vfdRect_.expanded(3.0f), 3.0f);
    g.setColour(juce::Colour(0x28ffffff));
    g.drawLine(vfdRect_.getX() - 2.0f, vfdRect_.getBottom() + 3.0f,
               vfdRect_.getRight() + 2.0f, vfdRect_.getBottom() + 3.0f, 0.9f);

    // Recessed Program Cartridge slot (far right of Voice zone)
    g.setColour(juce::Colour(0xff101213));
    g.fillRoundedRectangle(cartSlotRect_.expanded(2.2f), 2.2f);
    juce::ColourGradient cGrad(juce::Colour(0xff2c2f2e), cartSlotRect_.getX(), cartSlotRect_.getY(),
                               juce::Colour(0xff1a1c1b), cartSlotRect_.getX(), cartSlotRect_.getBottom(), false);
    g.setGradientFill(cGrad);
    g.fillRect(cartSlotRect_);
    g.setColour(juce::Colour(0x55000000));
    g.fillRect(cartSlotRect_.getX(), cartSlotRect_.getY(), cartSlotRect_.getWidth(), 3.0f);
    g.drawRect(cartSlotRect_.reduced(2.5f), 1.0f);
    // Horizontal hinged dust-flap seam across middle
    const float flapY = cartSlotRect_.getCentreY();
    g.setColour(juce::Colour(0x70000000));
    g.drawLine(cartSlotRect_.getX() + 2.5f, flapY, cartSlotRect_.getRight() - 2.5f, flapY, 1.0f);
    g.setColour(juce::Colour(0x20ffffff));
    g.drawLine(cartSlotRect_.getX() + 2.5f, flapY + 1.0f, cartSlotRect_.getRight() - 2.5f, flapY + 1.0f, 0.7f);
    g.setColour(juce::Colour(0x30ffffff));
    g.drawLine(cartSlotRect_.getX(), cartSlotRect_.getBottom(), cartSlotRect_.getRight(), cartSlotRect_.getBottom(), 0.9f);
    g.setColour(kLegendInk.withAlpha(0.9f));
    g.setFont(Sq80Fonts::make(Sq80Fonts::archivoCondBold(), 6.8f));
    g.drawText("Program Cartridge", static_cast<int>(cartSlotRect_.getX() - 10.0f),
               static_cast<int>(cartSlotRect_.getBottom() + 4.0f),
               static_cast<int>(cartSlotRect_.getWidth() + 20.0f), 10, juce::Justification::centred);

    // Lower matte-black lip above keybed with outlined OPENAM badge
    const juce::Rectangle<float> lip(182.0f, 288.0f, 1258.0f, 42.0f);
    juce::ColourGradient lipGrad(juce::Colour(0xff202223), lip.getX(), lip.getY(),
                                 juce::Colour(0xff131415), lip.getX(), lip.getBottom(), false);
    g.setGradientFill(lipGrad);
    g.fillRect(lip);
    g.setColour(juce::Colour(0x1effffff));
    g.drawLine(lip.getX(), lip.getY() + 0.5f, lip.getRight(), lip.getY() + 0.5f, 0.8f);
    drawScrew(g, 206.0f, 309.0f, 4.0f);
    paintOpenAmLipBadge(g, {222.0f, 297.0f, 114.0f, 24.0f});

    // Red felt dust strip directly above keys
    if (keybedVisible_) {
        g.setColour(juce::Colour(0xff5a1210));
        g.fillRect(188.0f, 327.0f, 1232.0f, 3.0f);
    }

    paintLeftCheek(g);
}

void Sq80Panel::paintCap(juce::Graphics& g, const HwButtonDef& b, bool pressed, bool hovered) const {
    const auto r = b.rect;
    // Deep recessed dark bezel cutout
    g.setColour(juce::Colour(0xff101112));
    g.fillRoundedRectangle(r.expanded(1.8f, 1.8f), 1.6f);

    juce::Colour topCol = kLightGrey;
    juce::Colour botCol = kLightGreyLo;
    if (b.style == CapStyle::Taupe) { topCol = kTaupe; botCol = kTaupeLo; }
    if (b.style == CapStyle::Crimson) { topCol = kCrimsonHi; botCol = kCrimsonLo; }
    if (b.style == CapStyle::Cyan) { topCol = kCyanHi; botCol = kCyanLo; }
    if (hovered && !pressed)
        topCol = topCol.brighter(0.14f);
    if (pressed) {
        topCol = botCol.darker(0.15f);
        botCol = botCol.darker(0.32f);
    }

    // Cast shadow skirt beneath keycap (collapsed when pressed)
    const float lift = pressed ? 0.0f : 1.8f;
    if (!pressed) {
        g.setColour(juce::Colour(0x88000000));
        g.fillRoundedRectangle(r.translated(0.8f, 1.6f), 1.2f);
    }

    const auto face = r.translated(0.0f, pressed ? 0.7f : -lift * 0.25f);
    juce::ColourGradient grad(topCol, face.getX(), face.getY(),
                              botCol, face.getX(), face.getBottom(), false);
    g.setGradientFill(grad);
    g.fillRoundedRectangle(face, 1.2f);

    // Crisp 11 o'clock specular top-left rim highlight
    g.setColour(juce::Colour(pressed ? 0x18ffffff : 0x68ffffff));
    g.drawLine(face.getX() + 0.8f, face.getY() + 0.6f, face.getRight() - 0.8f, face.getY() + 0.6f, 0.8f);
    g.drawLine(face.getX() + 0.6f, face.getY() + 0.8f, face.getX() + 0.6f, face.getBottom() - 0.8f, 0.6f);
    g.setColour(juce::Colour(0x70000000));
    g.drawLine(face.getX() + 0.5f, face.getBottom() - 0.5f, face.getRight() - 0.5f, face.getBottom() - 0.5f, 1.0f);
    g.drawLine(face.getRight() - 0.5f, face.getY() + 0.5f, face.getRight() - 0.5f, face.getBottom() - 0.5f, 0.9f);
}

void Sq80Panel::paintFader(juce::Graphics& g, juce::Rectangle<float> track, float norm01) const {
    const float v = std::clamp(norm01, 0.0f, 1.0f);
    // Outer molded black surround
    g.setColour(juce::Colour(0xff0b0c0c));
    g.fillRoundedRectangle(track.expanded(1.5f), 1.8f);
    juce::ColourGradient wellG(juce::Colour(0xff141617), track.getX(), track.getY(),
                               juce::Colour(0xff232628), track.getRight(), track.getY(), false);
    g.setGradientFill(wellG);
    g.fillRect(track);
    // Center travel slot
    const float cx = track.getCentreX();
    g.setColour(juce::Colour(0xff030304));
    g.fillRect(cx - 2.2f, track.getY() + 8.0f, 4.4f, track.getHeight() - 16.0f);

    // Matte black paddle slider cap with crisp white horizontal indicator bar
    const float capH = 16.0f;
    const float travel = track.getHeight() - capH - 8.0f;
    const float cy = track.getY() + 4.0f + (1.0f - v) * travel + capH * 0.5f;
    const juce::Rectangle<float> cap(track.getX() + 1.5f, cy - capH * 0.5f, track.getWidth() - 3.0f, capH);

    g.setColour(juce::Colour(0xaa000000));
    g.fillRoundedRectangle(cap.translated(1.2f, 3.0f), 1.5f);
    juce::ColourGradient capG(juce::Colour(0xff2f3234), cap.getX(), cap.getY(),
                              juce::Colour(0xff0f1011), cap.getX(), cap.getBottom(), false);
    g.setGradientFill(capG);
    g.fillRoundedRectangle(cap, 1.4f);
    g.setColour(juce::Colour(0x30ffffff));
    g.drawRect(cap, 0.6f);
    // Bright white horizontal index bar
    g.setColour(juce::Colour(0xfff4f5f2));
    g.fillRect(cap.getX() + 2.0f, cy - 1.3f, cap.getWidth() - 4.0f, 2.6f);
}

void Sq80Panel::paintWheel(juce::Graphics& g, juce::Rectangle<float> slot, float norm01, bool isPitch) const {
    const float v = std::clamp(norm01, 0.0f, 1.0f);
    g.setColour(juce::Colour(0xff060707));
    g.fillRoundedRectangle(slot.expanded(2.0f), 2.5f);
    g.setColour(juce::Colour(0xff0c0d0e));
    g.fillRoundedRectangle(slot, 1.5f);

    // Cylindrical curved black wheel body with 11 o'clock specular edge
    const auto wheel = slot.reduced(3.5f, 3.0f);
    juce::ColourGradient wg(juce::Colour(0xff101112), wheel.getX(), wheel.getY(),
                            juce::Colour(0xff0b0c0d), wheel.getX(), wheel.getBottom(), false);
    wg.addColour(0.32, juce::Colour(0xff34383a));
    wg.addColour(0.54, juce::Colour(0xff222527));
    g.setGradientFill(wg);
    g.fillRoundedRectangle(wheel, 2.0f);
    g.setColour(juce::Colour(0x24ffffff));
    g.drawLine(wheel.getX() + 1.0f, wheel.getY() + 3.0f, wheel.getX() + 1.0f, wheel.getBottom() - 3.0f, 0.9f);

    // Subtle molded rib ticks flanking center notch
    const float ny = wheel.getY() + 14.0f + (1.0f - v) * (wheel.getHeight() - 28.0f);
    g.setColour(juce::Colour(0x40000000));
    g.drawLine(wheel.getX() + 2.0f, ny - 7.5f, wheel.getRight() - 2.0f, ny - 7.5f, 0.9f);
    g.drawLine(wheel.getX() + 2.0f, ny + 7.5f, wheel.getRight() - 2.0f, ny + 7.5f, 0.9f);
    g.setColour(juce::Colour(0xff050606));
    g.fillRoundedRectangle(wheel.getX() + 1.0f, ny - 4.8f, wheel.getWidth() - 2.0f, 9.6f, 1.5f);
    g.setColour(juce::Colour(isPitch ? 0xff525659 : 0xff4a4e50));
    g.drawLine(wheel.getX() + 2.0f, ny - 3.8f, wheel.getRight() - 2.0f, ny - 3.8f, 1.0f);
    g.setColour(juce::Colour(0xffe0e2dc));
    g.fillRect(wheel.getX() + 3.0f, ny - 0.9f, wheel.getWidth() - 6.0f, 1.8f);
}

void Sq80Panel::paintStatusStrip(juce::Graphics& g, juce::Graphics* emissive) const {
    const float sy = static_cast<float>(currentLogicalH() - kStripH);
    const juce::Rectangle<float> bar(0.0f, sy, static_cast<float>(kLogicalW), static_cast<float>(kStripH));
    g.setColour(juce::Colour(0xff0e1012));
    g.fillRect(bar);
    g.setColour(juce::Colour(0xff2a2e32));
    g.drawLine(0.0f, sy + 0.5f, static_cast<float>(kLogicalW), sy + 0.5f, 1.0f);

    // Mini oscilloscope
    g.setColour(juce::Colour(0xff050a0d));
    g.fillRoundedRectangle(scopeRect_, 2.0f);
    g.setColour(juce::Colour(0xff1e2f36));
    g.drawRoundedRectangle(scopeRect_, 2.0f, 0.8f);
    g.setColour(juce::Colour(0x2238dcff));
    g.drawLine(scopeRect_.getX() + 2.0f, scopeRect_.getCentreY(), scopeRect_.getRight() - 2.0f, scopeRect_.getCentreY(), 0.6f);

    juce::Path wave;
    for (int i = 0; i < 256; ++i) {
        const float px = scopeRect_.getX() + 2.0f + (static_cast<float>(i) / 255.0f) * (scopeRect_.getWidth() - 4.0f);
        const float py = scopeRect_.getCentreY() - std::clamp(snap_.scope[static_cast<size_t>(i)], -1.0f, 1.0f) * (scopeRect_.getHeight() * 0.42f);
        if (i == 0)
            wave.startNewSubPath(px, py);
        if (i > 0)
            wave.lineTo(px, py);
    }
    g.setColour(kVfdCyan);
    g.strokePath(wave, juce::PathStrokeType(1.1f));

    // 8 Voice LEDs
    g.setFont(Sq80Fonts::make(Sq80Fonts::mono(), 8.2f));
    for (int v = 0; v < 8; ++v) {
        const auto lr = voiceLedRects_[static_cast<size_t>(v)];
        const float lvl = std::clamp(snap_.voiceLevels[static_cast<size_t>(v)], 0.0f, 1.0f);
        g.setColour(juce::Colour(0xff060a0c));
        g.fillEllipse(lr.expanded(1.2f));
        g.setColour(lvl > 0.02f ? kVfdCyan.withAlpha(0.35f + 0.65f * lvl) : juce::Colour(0xff18262b));
        g.fillEllipse(lr);
        if (lvl > 0.15f) {
            g.setColour(kVfdCore.withAlpha(lvl * 0.85f));
            g.fillEllipse(lr.reduced(2.0f));
            if (emissive != nullptr) {
                emissive->setColour(kVfdCyan.withAlpha(lvl));
                emissive->fillEllipse(lr.expanded(0.8f));
            }
        }
        g.setColour(juce::Colour(0xff8e9499));
        g.drawText("V" + juce::String(v + 1), static_cast<int>(lr.getRight() + 2.0f), static_cast<int>(sy + 7.0f),
                   14, 14, juce::Justification::centredLeft);
    }

    // MIDI activity LED
    g.setColour(juce::Colour(0xff060809));
    g.fillEllipse(midiLedRect_.expanded(1.2f));
    g.setColour(snap_.midiActivity ? juce::Colour(0xff42e896) : juce::Colour(0xff18281f));
    g.fillEllipse(midiLedRect_);
    if (snap_.midiActivity && emissive != nullptr) {
        emissive->setColour(juce::Colour(0xff42e896));
        emissive->fillEllipse(midiLedRect_.expanded(0.8f));
    }
    g.setColour(juce::Colour(0xff8e9499));
    g.drawText("MIDI", static_cast<int>(midiLedRect_.getRight() + 4.0f), static_cast<int>(sy + 7.0f),
               34, 14, juce::Justification::centredLeft);

    // Stereo L/R meters
    const auto drawMeter = [&](float y, float peak, const char* lbl) {
        g.setColour(juce::Colour(0xffa4acb2));
        g.drawText(lbl, 472, static_cast<int>(y - 1.0f), 10, 9, juce::Justification::centredLeft);
        const juce::Rectangle<float> mr(484.0f, y, 108.0f, 5.5f);
        g.setColour(juce::Colour(0xff14181b));
        g.fillRoundedRectangle(mr, 1.5f);
        g.setColour(juce::Colour(0xff283036));
        g.drawRoundedRectangle(mr, 1.5f, 0.6f);
        const float w = mr.getWidth() * std::clamp(peak, 0.0f, 1.0f);
        if (w > 0.5f) {
            g.setColour(peak > 0.92f ? kCrimsonHi : kVfdCyan);
            g.fillRoundedRectangle(mr.withWidth(w), 1.5f);
        }
    };
    drawMeter(sy + 6.5f, snap_.peakL, "L");
    drawMeter(sy + 15.5f, snap_.peakR, "R");

    // Engine spec readout
    g.setColour(juce::Colour(0xff9aa1a7));
    g.setFont(Sq80Fonts::make(Sq80Fonts::mono(), 9.8f));
    g.drawText("24-VOICE  6809E / ES5503 / 24x CEM3379", 614, static_cast<int>(sy + 6.0f),
               284, 16, juce::Justification::centredLeft);

    // Cart A / B badges
    const auto drawPill = [&](juce::Rectangle<float> pr, const juce::String& txt, bool active, juce::Colour col) {
        g.setColour(active ? col.withAlpha(0.18f) : juce::Colour(0xff16191c));
        g.fillRoundedRectangle(pr, 3.0f);
        g.setColour(active ? col : juce::Colour(0xff383e44));
        g.drawRoundedRectangle(pr, 3.0f, 0.9f);
        g.setColour(active ? kLegendInk : juce::Colour(0xff959ca2));
        g.setFont(Sq80Fonts::make(Sq80Fonts::mono(), 9.8f));
        g.drawText(txt, pr.toNearestInt(), juce::Justification::centred);
    };
    drawPill({914.0f, sy + 4.5f, 58.0f, 19.0f}, "CART A", snap_.cartALoaded, kCyan);
    drawPill({978.0f, sy + 4.5f, 58.0f, 19.0f}, "CART B", snap_.cartBLoaded, kCyan);

    // Clickable ROM / firmware badge (always accented: cyan when loaded, amber when in synth fallback)
    drawPill(romBadgeRect_, juce::String(snap_.romVersion), true,
             snap_.romLoaded ? kVfdCyan : juce::Colour(0xffe09c38));

    // DAC mode pill
    drawPill({1250.0f, sy + 4.5f, 92.0f, 19.0f},
             snap_.authenticDac ? "ZOH 38.5k" : "INTERP", snap_.authenticDac, kSilver);

    // Patch name pill
    drawPill({1350.0f, sy + 4.5f, 74.0f, 19.0f},
             juce::String(snap_.patchName).trim(), true, kCrimsonHi);
}

void Sq80Panel::paintEmissiveLayer(juce::Graphics& g) const {
    // 1. VFD phosphor segments
    {
        juce::Graphics::ScopedSaveState ss(g);
        g.addTransform(juce::AffineTransform::translation(vfdRect_.getX(), vfdRect_.getY()));
        vfd_.paintEmissive(g);
    }
    // 2. Active voice LEDs & MIDI LED
    for (int v = 0; v < 8; ++v) {
        const float lvl = std::clamp(snap_.voiceLevels[static_cast<size_t>(v)], 0.0f, 1.0f);
        if (lvl <= 0.15f)
            continue;
        g.setColour(kVfdCyan.withAlpha(lvl));
        g.fillEllipse(voiceLedRects_[static_cast<size_t>(v)].expanded(1.0f));
    }
    if (snap_.midiActivity) {
        g.setColour(juce::Colour(0xff42e896));
        g.fillEllipse(midiLedRect_.expanded(1.0f));
    }
    // 3. Floppy LED glows faintly on cartridge or ROM ready
    if (snap_.romLoaded) {
        g.setColour(juce::Colour(0x5538e070));
        g.fillRect(floppyLedRect_);
    }
}

void Sq80Panel::rebuildChassisCacheIfNeeded(double scale) {
    const double s = std::clamp(scale, 1.0, 2.0);
    const int lh = currentLogicalH();
    const int pw = static_cast<int>(std::lround(static_cast<double>(kLogicalW) * s));
    const int ph = static_cast<int>(std::lround(static_cast<double>(lh) * s));
    if (chassisCache_.isValid() && chassisCache_.getWidth() == pw && chassisCache_.getHeight() == ph
        && std::abs(cachedScale_ - s) < 0.01 && cachedChassisH_ == lh)
        return;
    cachedScale_ = s;
    cachedChassisH_ = lh;
    chassisCache_ = juce::Image(juce::Image::ARGB, pw, ph, true, juce::SoftwareImageType());
    {
        juce::Graphics g(chassisCache_);
        g.addTransform(juce::AffineTransform::scale(static_cast<float>(s)));
        paintStaticChassis(g);
    }
}

void Sq80Panel::paint(juce::Graphics& g) {
    const double scale = std::clamp(static_cast<double>(g.getInternalContext().getPhysicalPixelScaleFactor()), 1.0, 2.0);
    rebuildChassisCacheIfNeeded(scale);

    const int lh = currentLogicalH();
    const int pw = chassisCache_.getWidth();
    const int ph = chassisCache_.getHeight();
    if (!frameBuffer_.isValid() || frameBuffer_.getWidth() != pw || frameBuffer_.getHeight() != ph) {
        frameBuffer_ = juce::Image(juce::Image::ARGB, pw, ph, true, juce::SoftwareImageType());
        frameDirty_ = true;
    }

    if (frameDirty_) {
        {
            juce::Graphics fg(frameBuffer_);
            fg.drawImageAt(chassisCache_, 0, 0);
            fg.addTransform(juce::AffineTransform::scale(static_cast<float>(scale)));

            // Draw VFD inside frameBuffer so Kawase bloom bleeds seamlessly onto glass bezel
            {
                juce::Graphics::ScopedSaveState ss(fg);
                fg.addTransform(juce::AffineTransform::translation(vfdRect_.getX(), vfdRect_.getY()));
                vfd_.paint(fg);
            }

            // Dynamic front-panel buttons
            for (size_t i = 0u; i < buttons_.size(); ++i)
                paintCap(fg, buttons_[i], static_cast<int>(i) == pressedButtonIdx_, static_cast<int>(i) == hoverButtonIdx_);

            // Dynamic sliders
            paintFader(fg, volSliderRect_, snap_.masterVol01);
            paintFader(fg, dataSliderRect_, static_cast<float>(snap_.dataSlider7) / 127.0f);

            // Dynamic wheels
            if (keybedVisible_) {
                paintWheel(fg, pitchWheelRect_, static_cast<float>(pitchBend14_) / 16383.0f, true);
                paintWheel(fg, modWheelRect_, static_cast<float>(modWheel7_) / 127.0f, false);
            }

            // Floppy LED active core
            if (snap_.romLoaded) {
                fg.setColour(juce::Colour(0xff2c8c48));
                fg.fillRect(floppyLedRect_);
            }

            // Bottom telemetry strip
            paintStatusStrip(fg, nullptr);
        }

        // Separate emissive buffer for 4-pass additive Kawase bloom (SoftwareImageType)
        auto& em = bloom_.prepareEmissive(pw, ph);
        {
            juce::Graphics eg(em);
            const float sx = static_cast<float>(em.getWidth()) / static_cast<float>(kLogicalW);
            const float sy = static_cast<float>(em.getHeight()) / static_cast<float>(lh);
            eg.addTransform(juce::AffineTransform::scale(sx, sy));
            paintEmissiveLayer(eg);
        }
        bloom_.compositeAdditive(frameBuffer_, 0.50f);
        frameDirty_ = false;
        hasPaintedOnce_ = true;
    }

    g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
    g.drawImage(frameBuffer_, 0.0f, 0.0f, static_cast<float>(kLogicalW), static_cast<float>(lh), 0, 0, pw, ph);
}

juce::String Sq80Panel::runGeometrySelfTest() {
    if (buttons_.size() != 51u)
        return "Expected 51 hardware buttons, got " + juce::String(static_cast<int>(buttons_.size()));

    for (size_t i = 0u; i < buttons_.size(); ++i) {
        if (!faceplateRect_.contains(buttons_[i].rect))
            return "Button " + juce::String(static_cast<int>(i)) + " outside faceplate";
        for (size_t j = i + 1u; j < buttons_.size(); ++j) {
            if (buttons_[i].rect.expanded(1.0f).intersects(buttons_[j].rect.expanded(1.0f)))
                return "Button overlap between " + juce::String(static_cast<int>(i)) + " and " + juce::String(static_cast<int>(j));
        }
        if (buttons_[i].rect.intersects(vfdRect_) || buttons_[i].rect.intersects(unisonRect_)
            || buttons_[i].rect.intersects(volSliderRect_)
            || buttons_[i].rect.intersects(dataSliderRect_) || buttons_[i].rect.intersects(cartSlotRect_))
            return "Button " + juce::String(static_cast<int>(i)) + " overlaps VFD/unison/slider/cart";
    }
    if (!faceplateRect_.contains(unisonRect_) || unisonRect_.intersects(vfdRect_))
        return "Unison strip outside faceplate or overlaps VFD";

    if (hitTestButton(buttons_[0].rect.getCentre()) != 0)
        return "Hit test failed for button 0";
    if (hitTestButton(buttons_[50].rect.getCentre()) != 50)
        return "Hit test failed for button 50";

    // Render once into SoftwareImageType to populate cache
    setSize(kLogicalW, kPanelWithKeysH);
    juce::Image tmp(juce::Image::ARGB, kLogicalW, kPanelWithKeysH, true, juce::SoftwareImageType());
    {
        juce::Graphics g(tmp);
        paintEntireComponent(g, false);
    }
    if (!hasValidSoftwareCache())
        return "Software chassis cache invalid after paint";

    // Volume drag check
    const float volBefore = snap_.masterVol01;
    setVolumeFromY(volSliderRect_.getY() + 18.0f);
    const float volHigh = snap_.masterVol01;
    setVolumeFromY(volSliderRect_.getBottom() - 18.0f);
    const float volLow = snap_.masterVol01;
    if (!(volHigh > volLow))
        return "Volume slider drag did not change level monotonically";
    snap_.masterVol01 = volBefore;
    if (auto* p = proc_.apvts().getParameter("master_vol"))
        p->setValueNotifyingHost(volBefore);

    // Keybed hit test check
    const auto c4Pt = keybed_.keyCentre(24);
    if (keybed_.hitTestKey(c4Pt) != 24)
        return "Keybed hit test failed for C4";

    // Pitch wheel spring-return check
    dragTarget_ = DragTarget::PitchWheel;
    setPitchFromY(pitchWheelRect_.getY() + 16.0f);
    if (pitchBend14_ <= 10000)
        return "Pitch wheel drag did not raise pitch bend";
    releaseAllInputs();
    if (pitchBend14_ != 8192)
        return "Pitch wheel did not spring back to 8192";

    // Mod wheel latch check
    dragTarget_ = DragTarget::ModWheel;
    setModFromY(modWheelRect_.getY() + 16.0f);
    const int modRaised = modWheel7_;
    releaseAllInputs();
    if (modRaised < 90 || modWheel7_ != modRaised)
        return "Mod wheel did not latch";
    modWheel7_ = 0;

    return {};
}

} // namespace sq80_ui
