// SPDX-License-Identifier: MPL-2.0
#include "ui/Sq80EditorDeck.h"
#include "ui/Sq80Fonts.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace sq80_ui {

namespace {

const juce::Colour kChassisDark{0xff1c1e20};
const juce::Colour kSlateTop{0xff4e5250};
const juce::Colour kSlateBot{0xff404342};
const juce::Colour kCardBg{0xff383b3a};
const juce::Colour kCardRule{0xff8a8d87};
const juce::Colour kCrimson{0xffb02922};
const juce::Colour kCyan{0xff22aee4};
const juce::Colour kVfdCyan{0xff38dcff};
const juce::Colour kTaupe{0xff8a8981};
const juce::Colour kSilver{0xffbabcb6};
const juce::Colour kInk{0xffeef0ec};
const juce::Colour kMuted{0xffc2c5bf};

bool isPopupTrigger(const juce::MouseEvent& e) noexcept {
    return e.mods.isPopupMenu() || e.mods.isAltDown();
}

void drawRedSlash(juce::Graphics& g, float x, float y, float h) {
    juce::Path p;
    p.addQuadrilateral(x + 3.0f, y, x + 6.5f, y, x + 2.5f, y + h, x - 1.0f, y + h);
    g.setColour(kCrimson);
    g.fillPath(p);
}

} // namespace

Sq80EditorDeck::Sq80EditorDeck(sq80_plugin::OpenAMSQ80Processor& proc, Callbacks cb)
    : proc_(proc), cb_(std::move(cb)) {
    setOpaque(true);
    setWantsKeyboardFocus(false);
    buildLayout();
}

void Sq80EditorDeck::addKnob(const char* id, float x, float y, float w, float h, juce::Colour accent) {
    if (const auto* s = sq80_params::findSpec(id))
        slots_.push_back({s, WidgetKind::Knob, {x, y, w, h}, accent});
}

void Sq80EditorDeck::addToggle(const char* id, float x, float y, float w, float h, juce::Colour accent) {
    if (const auto* s = sq80_params::findSpec(id))
        slots_.push_back({s, WidgetKind::Toggle, {x, y, w, h}, accent});
}

void Sq80EditorDeck::addSelector(const char* id, float x, float y, float w, float h, juce::Colour accent) {
    if (const auto* s = sq80_params::findSpec(id))
        slots_.push_back({s, WidgetKind::Selector, {x, y, w, h}, accent});
}

void Sq80EditorDeck::buildLayout() {
    cards_.clear();
    slots_.clear();

    const float pad = 12.0f;
    const float gap = 10.0f;

    // Row 1 (y = 14..232, h = 218): 3 OSC cards + FILTER/DCA4 card + MODES/SPLIT card.
    const float r1Y = 14.0f;
    const float r1H = 218.0f;
    const float oscW = 290.0f;
    for (int i = 0; i < 3; ++i) {
        const float cx = pad + static_cast<float>(i) * (oscW + gap);
        static const char* kTitles[3] = {"OSC 1 / DCA 1", "OSC 2 / DCA 2", "OSC 3 / DCA 3"};
        cards_.push_back({kTitles[i], {cx, r1Y, oscW, r1H}, kCrimson});

        const std::string n = std::to_string(i + 1);
        auto sid = [&](const char* stem) -> const char* {
            for (const auto& s : sq80_params::patchSpecs()) {
                if (std::string(s.id) == stem)
                    return s.id;
            }
            return nullptr;
        };

        waveRects_[static_cast<size_t>(i)] = {cx + 10.0f, r1Y + 28.0f, 158.0f, 44.0f};
        addSelector(sid(("osc" + n + "_wave").c_str()), cx + 176.0f, r1Y + 28.0f, 104.0f, 22.0f, kVfdCyan);
        addToggle(sid(("dca" + n + "_on").c_str()), cx + 176.0f, r1Y + 53.0f, 46.0f, 19.0f, kCrimson);
        addKnob(sid(("dca" + n + "_lvl").c_str()), cx + 228.0f, r1Y + 50.0f, 52.0f, 44.0f, kTaupe);

        // Pitch row: OCT, SEMI, FINE
        addKnob(sid(("osc" + n + "_oct").c_str()), cx + 10.0f, r1Y + 78.0f, 66.0f, 48.0f, kCrimson);
        addKnob(sid(("osc" + n + "_semi").c_str()), cx + 80.0f, r1Y + 78.0f, 66.0f, 48.0f, kCrimson);
        addKnob(sid(("osc" + n + "_fine").c_str()), cx + 150.0f, r1Y + 78.0f, 66.0f, 48.0f, kCrimson);

        // OSC mod row (M1/A1, M2/A2)
        addSelector(sid(("osc" + n + "_m1src").c_str()), cx + 10.0f, r1Y + 132.0f, 64.0f, 20.0f, kMuted);
        addKnob(sid(("osc" + n + "_m1amt").c_str()), cx + 78.0f, r1Y + 126.0f, 62.0f, 40.0f, kSilver);
        addSelector(sid(("osc" + n + "_m2src").c_str()), cx + 148.0f, r1Y + 132.0f, 64.0f, 20.0f, kMuted);
        addKnob(sid(("osc" + n + "_m2amt").c_str()), cx + 216.0f, r1Y + 126.0f, 62.0f, 40.0f, kSilver);

        // DCA mod row (DM1/DA1, DM2/DA2)
        addSelector(sid(("dca" + n + "_m1src").c_str()), cx + 10.0f, r1Y + 178.0f, 64.0f, 20.0f, kMuted);
        addKnob(sid(("dca" + n + "_m1amt").c_str()), cx + 78.0f, r1Y + 172.0f, 62.0f, 40.0f, kTaupe);
        addSelector(sid(("dca" + n + "_m2src").c_str()), cx + 148.0f, r1Y + 178.0f, 64.0f, 20.0f, kMuted);
        addKnob(sid(("dca" + n + "_m2amt").c_str()), cx + 216.0f, r1Y + 172.0f, 62.0f, 40.0f, kTaupe);
    }

    // Card 4: FILTER (CEM3379) & DCA 4
    const float fx = pad + 3.0f * (oscW + gap);
    const float fw = 278.0f;
    cards_.push_back({"FILTER (CEM3379) / DCA 4", {fx, r1Y, fw, r1H}, kCyan});
    addKnob("vcf_freq", fx + 10.0f, r1Y + 30.0f, 82.0f, 56.0f, kCyan);
    addKnob("vcf_q", fx + 98.0f, r1Y + 30.0f, 82.0f, 56.0f, kCyan);
    addKnob("vcf_kbd", fx + 186.0f, r1Y + 30.0f, 82.0f, 56.0f, kSilver);

    addSelector("vcf_m1src", fx + 10.0f, r1Y + 98.0f, 62.0f, 20.0f, kMuted);
    addKnob("vcf_m1amt", fx + 76.0f, r1Y + 92.0f, 60.0f, 42.0f, kCyan);
    addSelector("vcf_m2src", fx + 142.0f, r1Y + 98.0f, 62.0f, 20.0f, kMuted);
    addKnob("vcf_m2amt", fx + 208.0f, r1Y + 92.0f, 60.0f, 42.0f, kCyan);

    addKnob("dca4_amt", fx + 10.0f, r1Y + 150.0f, 64.0f, 54.0f, kCrimson);
    addKnob("dca4_pan", fx + 78.0f, r1Y + 150.0f, 64.0f, 54.0f, kSilver);
    addSelector("pan_msrc", fx + 146.0f, r1Y + 166.0f, 60.0f, 20.0f, kMuted);
    addKnob("pan_mamt", fx + 210.0f, r1Y + 156.0f, 58.0f, 46.0f, kTaupe);

    // Card 5: MODES & SPLIT / LAYER
    const float mx = fx + fw + gap;
    const float mw = static_cast<float>(kLogicalW) - mx - pad;
    cards_.push_back({"MODES / SPLIT-LAYER", {mx, r1Y, mw, r1H}, kSilver});
    const float tw = 52.0f;
    const float th = 22.0f;
    addToggle("mode_sync", mx + 10.0f, r1Y + 30.0f, tw, th, kCrimson);
    addToggle("mode_am", mx + 68.0f, r1Y + 30.0f, tw, th, kCrimson);
    addToggle("mode_mono", mx + 126.0f, r1Y + 30.0f, tw, th, kCyan);
    addToggle("mode_cyc", mx + 184.0f, r1Y + 30.0f, tw, th, kCyan);

    addToggle("mode_vc", mx + 10.0f, r1Y + 60.0f, tw, th, kSilver);
    addToggle("mode_env", mx + 68.0f, r1Y + 60.0f, tw, th, kSilver);
    addToggle("mode_osc", mx + 126.0f, r1Y + 60.0f, tw, th, kSilver);
    addKnob("mode_glide", mx + 184.0f, r1Y + 58.0f, 54.0f, 50.0f, kSilver);

    addToggle("split_on", mx + 10.0f, r1Y + 122.0f, 64.0f, 22.0f, kCyan);
    addKnob("split_pt", mx + 82.0f, r1Y + 114.0f, 70.0f, 44.0f, kSilver);
    addKnob("split_prog", mx + 160.0f, r1Y + 114.0f, 72.0f, 44.0f, kSilver);

    addToggle("layer_on", mx + 10.0f, r1Y + 174.0f, 64.0f, 22.0f, kCyan);
    addKnob("layer_prog", mx + 82.0f, r1Y + 166.0f, 70.0f, 44.0f, kSilver);

    // Row 2 (y = 242..482, h = 240): 4 ENV cards + LFO 1-3 card.
    const float r2Y = 242.0f;
    const float r2H = 240.0f;
    const float envW = 264.0f;
    for (int e = 0; e < 4; ++e) {
        const float ex = pad + static_cast<float>(e) * (envW + gap);
        static const char* kETitles[4] = {"ENV 1", "ENV 2", "ENV 3", "ENV 4 (DCA4)"};
        cards_.push_back({kETitles[e], {ex, r2Y, envW, r2H}, (e == 3) ? kCrimson : kTaupe});

        const std::string n = std::to_string(e + 1);
        auto sid = [&](const char* stem) -> const char* {
            for (const auto& s : sq80_params::patchSpecs()) {
                if (std::string(s.id) == stem)
                    return s.id;
            }
            return nullptr;
        };

        envRects_[static_cast<size_t>(e)] = {ex + 10.0f, r2Y + 26.0f, envW - 20.0f, 92.0f};
        const float kw = 46.0f;
        const float kh = 50.0f;
        const float kg = 4.0f;
        addKnob(sid(("env" + n + "_l1").c_str()), ex + 10.0f + 0.0f * (kw + kg), r2Y + 124.0f, kw, kh, kVfdCyan);
        addKnob(sid(("env" + n + "_l2").c_str()), ex + 10.0f + 1.0f * (kw + kg), r2Y + 124.0f, kw, kh, kVfdCyan);
        addKnob(sid(("env" + n + "_l3").c_str()), ex + 10.0f + 2.0f * (kw + kg), r2Y + 124.0f, kw, kh, kVfdCyan);
        addKnob(sid(("env" + n + "_lv").c_str()), ex + 10.0f + 3.0f * (kw + kg), r2Y + 124.0f, kw, kh, kSilver);
        addToggle(sid(("env" + n + "_r2").c_str()), ex + 10.0f + 4.0f * (kw + kg), r2Y + 136.0f, kw, 24.0f, kCrimson);

        addKnob(sid(("env" + n + "_t1").c_str()), ex + 10.0f + 0.0f * (kw + kg), r2Y + 180.0f, kw, kh, kTaupe);
        addKnob(sid(("env" + n + "_t2").c_str()), ex + 10.0f + 1.0f * (kw + kg), r2Y + 180.0f, kw, kh, kTaupe);
        addKnob(sid(("env" + n + "_t3").c_str()), ex + 10.0f + 2.0f * (kw + kg), r2Y + 180.0f, kw, kh, kTaupe);
        addKnob(sid(("env" + n + "_t4").c_str()), ex + 10.0f + 3.0f * (kw + kg), r2Y + 180.0f, kw, kh, kTaupe);
        addKnob(sid(("env" + n + "_t1v").c_str()), ex + 10.0f + 4.0f * (kw + kg), r2Y + 180.0f, kw, kh, kSilver);
    }

    // Card 10: LFO 1 / 2 / 3 + TK quick row
    const float lx = pad + 4.0f * (envW + gap);
    const float lw = static_cast<float>(kLogicalW) - lx - pad;
    cards_.push_back({"LFO 1 / LFO 2 / LFO 3", {lx, r2Y, lw, r2H}, kCyan});
    for (int l = 0; l < 3; ++l) {
        const float ly = r2Y + 26.0f + static_cast<float>(l) * 56.0f;
        const std::string n = std::to_string(l + 1);
        auto sid = [&](const char* stem) -> const char* {
            for (const auto& s : sq80_params::patchSpecs()) {
                if (std::string(s.id) == stem)
                    return s.id;
            }
            return nullptr;
        };
        addSelector(sid(("lfo" + n + "_wave").c_str()), lx + 8.0f, ly + 4.0f, 44.0f, 19.0f, kCyan);
        addSelector(sid(("lfo" + n + "_mod").c_str()), lx + 8.0f, ly + 27.0f, 52.0f, 19.0f, kMuted);
        addKnob(sid(("lfo" + n + "_freq").c_str()), lx + 64.0f, ly + 2.0f, 46.0f, 46.0f, kCyan);
        addKnob(sid(("lfo" + n + "_l1").c_str()), lx + 114.0f, ly + 2.0f, 44.0f, 46.0f, kSilver);
        addKnob(sid(("lfo" + n + "_l2").c_str()), lx + 162.0f, ly + 2.0f, 44.0f, 46.0f, kSilver);
        addKnob(sid(("lfo" + n + "_delay").c_str()), lx + 210.0f, ly + 2.0f, 44.0f, 46.0f, kTaupe);
        addToggle(sid(("lfo" + n + "_reset").c_str()), lx + 260.0f, ly + 4.0f, 48.0f, 19.0f, kSilver);
        addToggle(sid(("lfo" + n + "_human").c_str()), lx + 260.0f, ly + 27.0f, 48.0f, 19.0f, kSilver);
    }

    // ENV 1-4 TK (time key-scaling) strip at bottom of LFO card so zero parameters are omitted.
    addKnob("env1_tk", lx + 10.0f, r2Y + 193.0f, 70.0f, 43.0f, kMuted);
    addKnob("env2_tk", lx + 86.0f, r2Y + 193.0f, 70.0f, 43.0f, kMuted);
    addKnob("env3_tk", lx + 162.0f, r2Y + 193.0f, 70.0f, 43.0f, kMuted);
    addKnob("env4_tk", lx + 238.0f, r2Y + 193.0f, 70.0f, 43.0f, kMuted);
}

void Sq80EditorDeck::setSnapshot(const sq80_plugin::UiSnapshot& snap) {
    snap_ = snap;
    repaint();
}

bool Sq80EditorDeck::hasAnyOverlap() const noexcept {
    for (size_t i = 0u; i < slots_.size(); ++i) {
        for (size_t j = i + 1u; j < slots_.size(); ++j) {
            if (slots_[i].rect.intersects(slots_[j].rect))
                return true;
        }
    }
    return false;
}

bool Sq80EditorDeck::hasValidSoftwareCache() const noexcept {
    return staticCache_.isValid() && !staticCache_.isNull();
}

std::array<juce::Point<float>, 5> Sq80EditorDeck::envPoints(int envIdx, const sq80::Sq80Env& env) const noexcept {
    const auto r = envRects_[static_cast<size_t>(std::clamp(envIdx, 0, 3))].reduced(8.0f, 8.0f);
    const bool unipolar = (envIdx == 3);
    auto yFor = [&](int lvl) noexcept -> float {
        if (unipolar) {
            const float n = std::clamp(static_cast<float>(lvl) / 63.0f, 0.0f, 1.0f);
            return r.getBottom() - n * r.getHeight();
        }
        const float n = std::clamp(static_cast<float>(lvl) / 63.0f, -1.0f, 1.0f);
        return r.getCentreY() - n * (r.getHeight() * 0.48f);
    };
    const float segW = r.getWidth() * 0.25f;
    const float t1 = 0.08f + 0.92f * (static_cast<float>(env.t1 & 0x3Fu) / 63.0f);
    const float t2 = 0.08f + 0.92f * (static_cast<float>(env.t2 & 0x3Fu) / 63.0f);
    const float t3 = 0.08f + 0.92f * (static_cast<float>(env.t3 & 0x3Fu) / 63.0f);
    const float t4 = 0.08f + 0.92f * (static_cast<float>(env.t4 & 0x3Fu) / 63.0f);
    const float x0 = r.getX();
    const float x1 = x0 + segW * t1;
    const float x2 = x1 + segW * t2;
    const float x3 = x2 + segW * t3;
    const float x4 = x3 + segW * t4;
    return {{
        {x0, yFor(0)},
        {x1, yFor(env.l1)},
        {x2, yFor(env.l2)},
        {x3, yFor(env.l3)},
        {x4, yFor(0)}
    }};
}

int Sq80EditorDeck::hitTestSlot(juce::Point<float> p) const noexcept {
    for (size_t i = 0u; i < slots_.size(); ++i) {
        if (slots_[i].rect.contains(p))
            return static_cast<int>(i);
    }
    return -1;
}

bool Sq80EditorDeck::hitTestEnvNode(juce::Point<float> p, int& envIdx, int& nodeIdx) const noexcept {
    for (int e = 0; e < 4; ++e) {
        if (!envRects_[static_cast<size_t>(e)].contains(p))
            continue;
        const auto pts = envPoints(e, snap_.patch.env[static_cast<size_t>(e)]);
        float bestD = 18.0f;
        int bestN = -1;
        for (int n = 1; n <= 4; ++n) {
            const float d = p.getDistanceFrom(pts[static_cast<size_t>(n)]);
            if (d < bestD) {
                bestD = d;
                bestN = n;
            }
        }
        if (bestN > 0) {
            envIdx = e;
            nodeIdx = bestN;
            return true;
        }
    }
    return false;
}

void Sq80EditorDeck::beginGestureFor(const char* id) {
    if (auto* rp = proc_.apvts().getParameter(id)) {
        rp->beginChangeGesture();
        if (cb_.onGesture)
            cb_.onGesture(id, true);
    }
}

void Sq80EditorDeck::endGestureFor(const char* id) {
    if (auto* rp = proc_.apvts().getParameter(id)) {
        rp->endChangeGesture();
        if (cb_.onGesture)
            cb_.onGesture(id, false);
    }
}

void Sq80EditorDeck::setParamValue(const sq80_params::Spec& s, int val, bool wrapGesture) {
    auto* rp = proc_.apvts().getParameter(s.id);
    if (rp == nullptr)
        return;
    const int clamped = std::clamp(val, s.minVal, s.maxVal);
    const float norm = rp->convertTo0to1(static_cast<float>(clamped));
    if (wrapGesture)
        beginGestureFor(s.id);
    rp->setValueNotifyingHost(norm);
    if (wrapGesture)
        endGestureFor(s.id);
    s.set(snap_.patch, clamped);
    repaint();
}

void Sq80EditorDeck::openSelectorPopup(const ControlSlot& slot) {
    juce::PopupMenu menu;
    const auto& s = *slot.spec;
    const int cur = s.get(snap_.patch);
    for (int v = s.minVal; v <= s.maxVal; ++v)
        menu.addItem(v + 1, sq80_params::formatValue(s, v), true, v == cur);
    const auto screenRect = localAreaToGlobal(slot.rect.toNearestInt());
    juce::Component::SafePointer<Sq80EditorDeck> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withDeletionCheck(*this).withTargetScreenArea(screenRect),
                       [safe, specPtr = slot.spec](int res) {
                           if (safe == nullptr || res <= 0 || specPtr == nullptr)
                               return;
                           safe->proc_.pushUndoSnapshot(specPtr->id);
                           safe->setParamValue(*specPtr, res - 1, true);
                       });
}

void Sq80EditorDeck::mouseDown(const juce::MouseEvent& e) {
    const int idx = hitTestSlot(e.position);
    if (idx >= 0) {
        const auto& slot = slots_[static_cast<size_t>(idx)];
        if (isPopupTrigger(e)) {
            if (cb_.onShowParamMenu)
                cb_.onShowParamMenu(slot.spec->id, localAreaToGlobal(slot.rect.toNearestInt()));
            return;
        }
        if (slot.kind == WidgetKind::Toggle) {
            proc_.pushUndoSnapshot(slot.spec->id);
            const int cur = slot.spec->get(snap_.patch);
            setParamValue(*slot.spec, (cur != 0) ? 0 : 1, true);
            return;
        }
        if (slot.kind == WidgetKind::Selector) {
            openSelectorPopup(slot);
            return;
        }
        proc_.pushUndoSnapshot(slot.spec->id);
        dragSlot_ = idx;
        dragStartY_ = e.position.y;
        dragStartVal_ = slot.spec->get(snap_.patch);
        beginGestureFor(slot.spec->id);
        return;
    }

    int ei = -1, ni = -1;
    if (isPopupTrigger(e) && hitTestEnvNode(e.position, ei, ni)) {
        const juce::String nStr(ei + 1);
        std::vector<juce::String> ids{"env" + nStr + "_t" + juce::String(ni)};
        if (ni <= 3)
            ids.push_back("env" + nStr + "_l" + juce::String(ni));
        proc_.midiCc().showMenu(ids, *this, &getLookAndFeel(), localAreaToGlobal(juce::Rectangle<int>(e.x - 6, e.y - 6, 12, 12)));
        return;
    }
    if (!isPopupTrigger(e) && hitTestEnvNode(e.position, ei, ni)) {
        const juce::String nStr(ei + 1);
        dragEnvIdx_ = ei;
        dragEnvNode_ = ni;
        dragEnvStartPt_ = e.position;
        dragEnvParamA_ = "env" + nStr + "_t" + juce::String(ni);
        dragEnvParamB_ = (ni <= 3) ? ("env" + nStr + "_l" + juce::String(ni)) : juce::String();
        proc_.pushUndoSnapshot("env" + nStr);
        if (const auto* sa = sq80_params::findSpec(dragEnvParamA_.toRawUTF8())) {
            dragEnvStartA_ = sa->get(snap_.patch);
            beginGestureFor(sa->id);
        }
        if (dragEnvParamB_.isNotEmpty()) {
            if (const auto* sb = sq80_params::findSpec(dragEnvParamB_.toRawUTF8())) {
                dragEnvStartB_ = sb->get(snap_.patch);
                beginGestureFor(sb->id);
            }
        }
    }
}

void Sq80EditorDeck::mouseDrag(const juce::MouseEvent& e) {
    if (dragSlot_ >= 0) {
        const auto& s = *slots_[static_cast<size_t>(dragSlot_)].spec;
        const float sens = e.mods.isShiftDown() ? 320.0f : 120.0f;
        const float dy = dragStartY_ - e.position.y;
        const int span = std::max(1, s.maxVal - s.minVal);
        const int next = dragStartVal_ + static_cast<int>(std::lround((dy / sens) * static_cast<float>(span)));
        setParamValue(s, next, false);
        return;
    }
    if (dragEnvIdx_ >= 0) {
        const auto r = envRects_[static_cast<size_t>(dragEnvIdx_)].reduced(8.0f, 8.0f);
        const float dx = e.position.x - dragEnvStartPt_.x;
        const float dy = dragEnvStartPt_.y - e.position.y;
        const float scale = e.mods.isShiftDown() ? 0.35f : 1.0f;
        if (const auto* sa = sq80_params::findSpec(dragEnvParamA_.toRawUTF8())) {
            const int dt = static_cast<int>(std::lround((dx / std::max(24.0f, r.getWidth() * 0.23f)) * 63.0f * scale));
            setParamValue(*sa, dragEnvStartA_ + dt, false);
        }
        if (dragEnvParamB_.isNotEmpty()) {
            if (const auto* sb = sq80_params::findSpec(dragEnvParamB_.toRawUTF8())) {
                const float range = (dragEnvIdx_ == 3) ? 63.0f : 126.0f;
                const int dl = static_cast<int>(std::lround((dy / std::max(24.0f, r.getHeight())) * range * scale));
                const int minL = (dragEnvIdx_ == 3) ? 0 : -63;
                setParamValue(*sb, std::clamp(dragEnvStartB_ + dl, minL, 63), false);
            }
        }
    }
}

void Sq80EditorDeck::releaseAllInputs() {
    if (dragSlot_ >= 0) {
        endGestureFor(slots_[static_cast<size_t>(dragSlot_)].spec->id);
        dragSlot_ = -1;
    }
    if (dragEnvIdx_ >= 0) {
        if (dragEnvParamB_.isNotEmpty())
            endGestureFor(dragEnvParamB_.toRawUTF8());
        if (dragEnvParamA_.isNotEmpty())
            endGestureFor(dragEnvParamA_.toRawUTF8());
        dragEnvIdx_ = -1;
        dragEnvNode_ = -1;
    }
}

void Sq80EditorDeck::mouseUp(const juce::MouseEvent&) {
    releaseAllInputs();
}

void Sq80EditorDeck::mouseDoubleClick(const juce::MouseEvent& e) {
    if (isPopupTrigger(e))
        return;
    releaseAllInputs();
    const int idx = hitTestSlot(e.position);
    if (idx < 0)
        return;
    const auto& s = *slots_[static_cast<size_t>(idx)].spec;
    proc_.pushUndoSnapshot(s.id);
    setParamValue(s, s.defVal, true);
}

void Sq80EditorDeck::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) {
    if (!proc_.extendedSettings().scrollWheelEnabled || wheel.deltaY == 0.0f)
        return;
    if (dragSlot_ >= 0 || dragEnvIdx_ >= 0)
        return;
    const int idx = hitTestSlot(e.position);
    if (idx < 0)
        return;
    const auto& s = *slots_[static_cast<size_t>(idx)].spec;
    const int step = (wheel.deltaY > 0.0f) ? 1 : -1;
    proc_.pushUndoSnapshot(s.id);
    setParamValue(s, s.get(snap_.patch) + step, true);
}

void Sq80EditorDeck::mouseMove(const juce::MouseEvent& e) {
    const int idx = hitTestSlot(e.position);
    if (idx == hoverSlot_)
        return;
    hoverSlot_ = idx;
    repaint();
}

void Sq80EditorDeck::mouseExit(const juce::MouseEvent&) {
    if (hoverSlot_ < 0)
        return;
    hoverSlot_ = -1;
    repaint();
}

void Sq80EditorDeck::rebuildStaticCacheIfNeeded(double scale) {
    const double s = std::clamp(scale, 1.0, 2.0);
    const int pw = static_cast<int>(std::lround(static_cast<double>(kLogicalW) * s));
    const int ph = static_cast<int>(std::lround(static_cast<double>(kLogicalH) * s));
    if (staticCache_.isValid() && staticCache_.getWidth() == pw && staticCache_.getHeight() == ph
        && std::abs(cachedScale_ - s) < 0.01)
        return;
    cachedScale_ = s;
    staticCache_ = juce::Image(juce::Image::ARGB, pw, ph, true, juce::SoftwareImageType());
    {
        juce::Graphics g(staticCache_);
        g.addTransform(juce::AffineTransform::scale(static_cast<float>(s)));

        g.fillAll(kChassisDark);
        // Subtle recessed slate deck surface.
        juce::ColourGradient bg(kSlateTop, 0.0f, 4.0f, kSlateBot, 0.0f, static_cast<float>(kLogicalH) - 4.0f, false);
        g.setGradientFill(bg);
        g.fillRect(0.0f, 4.0f, static_cast<float>(kLogicalW), static_cast<float>(kLogicalH) - 8.0f);
        g.setColour(kCrimson);
        g.fillRect(0.0f, 0.0f, static_cast<float>(kLogicalW), 4.0f);
        g.setColour(kSilver);
        g.fillRect(0.0f, static_cast<float>(kLogicalH) - 4.0f, static_cast<float>(kLogicalW), 4.0f);

        for (const auto& c : cards_) {
            g.setColour(juce::Colour(0xff232526));
            g.fillRoundedRectangle(c.rect.expanded(1.0f), 3.5f);
            g.setColour(kCardBg);
            g.fillRoundedRectangle(c.rect, 3.0f);
            g.setColour(kCardRule.withAlpha(0.65f));
            g.drawRoundedRectangle(c.rect, 3.0f, 1.0f);
            g.setColour(c.accent.withAlpha(0.85f));
            g.fillRect(c.rect.getX() + 1.0f, c.rect.getY() + 1.0f, c.rect.getWidth() - 2.0f, 2.5f);

            drawRedSlash(g, c.rect.getX() + 9.0f, c.rect.getY() + 8.0f, 11.0f);
            g.setColour(kInk);
            g.setFont(Sq80Fonts::make(Sq80Fonts::archivoSemiBoldItalic(), 11.5f, 0.03f));
            g.drawText(c.title, static_cast<int>(c.rect.getX() + 19.0f), static_cast<int>(c.rect.getY() + 5.0f),
                       static_cast<int>(c.rect.getWidth() - 26.0f), 16, juce::Justification::centredLeft);
        }

        // Row labels inside LFO card.
        const auto& lfoCard = cards_.back().rect;
        g.setColour(kMuted);
        g.setFont(Sq80Fonts::make(Sq80Fonts::archivoCondBold(), 9.0f));
        for (int l = 0; l < 3; ++l) {
            const float ly = lfoCard.getY() + 24.0f + static_cast<float>(l) * 56.0f;
            if (l > 0) {
                g.setColour(juce::Colour(0x38ffffff));
                g.drawHorizontalLine(static_cast<int>(ly - 2.0f), lfoCard.getX() + 8.0f, lfoCard.getRight() - 8.0f);
            }
        }
        g.setColour(juce::Colour(0x38ffffff));
        g.drawHorizontalLine(static_cast<int>(lfoCard.getY() + 190.0f), lfoCard.getX() + 8.0f, lfoCard.getRight() - 8.0f);
    }
}

void Sq80EditorDeck::drawWavePlot(juce::Graphics& g, juce::Rectangle<float> r, const std::array<float, 128>& wave) const {
    g.setColour(juce::Colour(0xff061218));
    g.fillRoundedRectangle(r, 2.5f);
    g.setColour(juce::Colour(0xff1a303a));
    g.drawHorizontalLine(static_cast<int>(r.getCentreY()), r.getX() + 2.0f, r.getRight() - 2.0f);
    g.drawRoundedRectangle(r, 2.5f, 1.0f);

    juce::Path p;
    const auto inner = r.reduced(4.0f, 5.0f);
    for (int i = 0; i < 128; ++i) {
        const float x = inner.getX() + (static_cast<float>(i) / 127.0f) * inner.getWidth();
        const float y = inner.getCentreY() - std::clamp(wave[static_cast<size_t>(i)], -1.0f, 1.0f) * (inner.getHeight() * 0.46f);
        if (i == 0) p.startNewSubPath(x, y);
        if (i > 0) p.lineTo(x, y);
    }
    g.setColour(kVfdCyan.withAlpha(0.32f));
    g.strokePath(p, juce::PathStrokeType(3.0f));
    g.setColour(kVfdCyan);
    g.strokePath(p, juce::PathStrokeType(1.25f));
}

void Sq80EditorDeck::drawEnvPlot(juce::Graphics& g, int envIdx, juce::Rectangle<float> r, const sq80::Sq80Env& env) const {
    g.setColour(juce::Colour(0xff061218));
    g.fillRoundedRectangle(r, 2.5f);
    g.setColour(juce::Colour(0xff1a303a));
    g.drawRoundedRectangle(r, 2.5f, 1.0f);
    if (envIdx < 3)
        g.drawHorizontalLine(static_cast<int>(r.getCentreY()), r.getX() + 3.0f, r.getRight() - 3.0f);

    const auto pts = envPoints(envIdx, env);
    juce::Path p;
    p.startNewSubPath(pts[0]);
    for (int i = 1; i < 5; ++i)
        p.lineTo(pts[static_cast<size_t>(i)]);

    juce::Path fill = p;
    const float baseY = pts[0].y;
    fill.lineTo(pts[4].x, baseY);
    fill.closeSubPath();
    const juce::Colour col = (envIdx == 3) ? juce::Colour(0xffff5a4f) : kVfdCyan;
    g.setColour(col.withAlpha(0.14f));
    g.fillPath(fill);

    g.setColour(col.withAlpha(0.35f));
    g.strokePath(p, juce::PathStrokeType(3.0f));
    g.setColour(col);
    g.strokePath(p, juce::PathStrokeType(1.4f));

    for (int i = 1; i <= 4; ++i) {
        const auto pt = pts[static_cast<size_t>(i)];
        const bool active = (dragEnvIdx_ == envIdx && dragEnvNode_ == i);
        g.setColour(active ? juce::Colours::white : col);
        g.fillEllipse(pt.x - 3.5f, pt.y - 3.5f, 7.0f, 7.0f);
        g.setColour(juce::Colour(0xff040a0e));
        g.fillEllipse(pt.x - 1.4f, pt.y - 1.4f, 2.8f, 2.8f);
    }

    if (env.secondRel) {
        g.setColour(juce::Colour(0xffff8a7a));
        g.setFont(Sq80Fonts::make(Sq80Fonts::mono(), 8.5f));
        g.drawText("2R", static_cast<int>(r.getRight() - 22.0f), static_cast<int>(r.getY() + 3.0f),
                   18, 12, juce::Justification::centredRight);
    }
}

void Sq80EditorDeck::drawKnob(juce::Graphics& g, const ControlSlot& slot, int val, bool hovered) const {
    const auto& s = *slot.spec;
    const auto r = slot.rect;
    const float dia = std::clamp(std::min(r.getWidth() - 10.0f, r.getHeight() - 26.0f), 13.0f, 24.0f);
    const float cx = r.getCentreX();
    const float cy = r.getY() + 14.0f + dia * 0.5f;
    const float rad = dia * 0.5f;
    const float arcR = rad + 2.3f;

    const float span = static_cast<float>(std::max(1, s.maxVal - s.minVal));
    const float norm = static_cast<float>(val - s.minVal) / span;
    constexpr float kStart = 2.3561945f; // 135 deg
    constexpr float kSweep = 4.7123890f; // 270 deg
    const float angle = kStart + norm * kSweep;

    // Arc track
    juce::Path bgArc;
    bgArc.addCentredArc(cx, cy, arcR, arcR, 0.0f, -2.3561945f, 2.3561945f, true);
    g.setColour(juce::Colour(0xff1c1e20));
    g.strokePath(bgArc, juce::PathStrokeType(1.9f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Anchor signed knobs at exact value 0 (handles asymmetric ranges like OCT -3..+5)
    float a0 = -2.3561945f;
    if (s.kind == sq80_params::Kind::SignedInt) {
        const float zeroNorm = std::clamp(static_cast<float>(-s.minVal) / span, 0.0f, 1.0f);
        a0 = -2.3561945f + zeroNorm * kSweep;
    }
    const float a1 = -2.3561945f + norm * kSweep;
    if (std::abs(a1 - a0) > 0.01f) {
        juce::Path valArc;
        valArc.addCentredArc(cx, cy, arcR, arcR, 0.0f, std::min(a0, a1), std::max(a0, a1), true);
        g.setColour(hovered ? kVfdCyan : slot.accent);
        g.strokePath(valArc, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Matte dark fluted knob cap
    g.setColour(juce::Colour(0x66000000));
    g.fillEllipse(cx - rad + 1.0f, cy - rad + 2.0f, dia, dia);
    juce::ColourGradient kg(juce::Colour(0xff2d3033), cx, cy - rad, juce::Colour(0xff141618), cx, cy + rad, false);
    g.setGradientFill(kg);
    g.fillEllipse(cx - rad, cy - rad, dia, dia);
    g.setColour(hovered ? kInk.withAlpha(0.75f) : juce::Colour(0xff525659));
    g.drawEllipse(cx - rad + 0.5f, cy - rad + 0.5f, dia - 1.0f, dia - 1.0f, 0.9f);

    // Crisp white pointer
    const float px = cx + std::cos(angle) * (rad - 2.0f);
    const float py = cy + std::sin(angle) * (rad - 2.0f);
    g.setColour(kInk);
    g.drawLine(cx + std::cos(angle) * (rad * 0.25f), cy + std::sin(angle) * (rad * 0.25f), px, py, 1.8f);

    g.setColour(kMuted);
    g.setFont(Sq80Fonts::make(Sq80Fonts::archivoCondBold(), 8.4f));
    g.drawText(s.label, static_cast<int>(r.getX()), static_cast<int>(r.getY()),
               static_cast<int>(r.getWidth()), 9, juce::Justification::centred);

    g.setColour(kInk);
    g.setFont(Sq80Fonts::make(Sq80Fonts::mono(), 8.4f));
    g.drawText(sq80_params::formatValue(s, val), static_cast<int>(r.getX()), static_cast<int>(r.getBottom() - 9.0f),
               static_cast<int>(r.getWidth()), 9, juce::Justification::centred);
}

void Sq80EditorDeck::drawToggle(juce::Graphics& g, const ControlSlot& slot, int val, bool hovered) const {
    const auto r = slot.rect;
    const bool on = (val != 0);
    g.setColour(juce::Colour(0xff181a1b));
    g.fillRoundedRectangle(r, 2.0f);
    const auto cap = r.reduced(1.4f);
    const juce::Colour fill = on ? slot.accent : juce::Colour(0xff595c59);
    g.setColour(hovered ? fill.brighter(0.14f) : fill);
    g.fillRoundedRectangle(cap.withTrimmedBottom(2.0f), 1.5f);
    g.setColour(on ? juce::Colours::white : kMuted);
    g.setFont(Sq80Fonts::make(Sq80Fonts::archivoCondBold(), 9.2f));
    g.drawText(slot.spec->label, r.toNearestInt(), juce::Justification::centred);
}

void Sq80EditorDeck::drawSelector(juce::Graphics& g, const ControlSlot& slot, int val, bool hovered) const {
    const auto r = slot.rect;
    g.setColour(juce::Colour(0xff0b141a));
    g.fillRoundedRectangle(r, 2.0f);
    g.setColour(hovered ? kVfdCyan : juce::Colour(0xff546066));
    g.drawRoundedRectangle(r, 2.0f, 1.0f);
    g.setColour(slot.accent);
    g.setFont(Sq80Fonts::make(Sq80Fonts::mono(), 9.0f));
    g.drawText(sq80_params::formatValue(*slot.spec, val), r.withTrimmedLeft(4.0f).withTrimmedRight(12.0f).toNearestInt(),
               juce::Justification::centredLeft);
    // Tiny dropdown chevron indicator
    const float ax = r.getRight() - 7.5f;
    const float ay = r.getCentreY();
    juce::Path tri;
    tri.startNewSubPath(ax - 2.6f, ay - 1.2f);
    tri.lineTo(ax + 2.6f, ay - 1.2f);
    tri.lineTo(ax, ay + 2.0f);
    tri.closeSubPath();
    g.setColour(hovered ? kVfdCyan : kMuted.withAlpha(0.75f));
    g.fillPath(tri);
}

void Sq80EditorDeck::paint(juce::Graphics& g) {
    rebuildStaticCacheIfNeeded(g.getInternalContext().getPhysicalPixelScaleFactor());
    g.drawImage(staticCache_, getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit);

    for (int i = 0; i < 3; ++i)
        drawWavePlot(g, waveRects_[static_cast<size_t>(i)], snap_.oscWavePreview[static_cast<size_t>(i)]);
    for (int e = 0; e < 4; ++e)
        drawEnvPlot(g, e, envRects_[static_cast<size_t>(e)], snap_.patch.env[static_cast<size_t>(e)]);

    for (size_t i = 0u; i < slots_.size(); ++i) {
        const auto& slot = slots_[i];
        const int val = slot.spec->get(snap_.patch);
        const bool hov = (static_cast<int>(i) == hoverSlot_ || static_cast<int>(i) == dragSlot_);
        if (slot.kind == WidgetKind::Knob) drawKnob(g, slot, val, hov);
        if (slot.kind == WidgetKind::Toggle) drawToggle(g, slot, val, hov);
        if (slot.kind == WidgetKind::Selector) drawSelector(g, slot, val, hov);
    }
}

} // namespace sq80_ui
