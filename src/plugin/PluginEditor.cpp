// SPDX-License-Identifier: MPL-2.0
#include "plugin/PluginEditor.h"
#include "ui/Sq80Fonts.h"

#include <algorithm>
#include <cmath>

namespace sq80_plugin {

namespace {

// 25-key (2-octave, C3..C5) QWERTY layout: lower row Z..M + comma, upper row Q..P + [ / ].
struct QwertyKey {
    int code;
    int midiNote;
};

static constexpr QwertyKey kQwertyMap[25] = {
    {'Z', 48}, {'S', 49}, {'X', 50}, {'D', 51}, {'C', 52}, {'V', 53}, {'G', 54},
    {'B', 55}, {'H', 56}, {'N', 57}, {'J', 58}, {'M', 59},
    {'Q', 60}, {'2', 61}, {'W', 62}, {'3', 63}, {'E', 64}, {'R', 65}, {'5', 66},
    {'T', 67}, {'6', 68}, {'Y', 69}, {'7', 70}, {'U', 71}, {'I', 72}
};

const juce::Colour kBarBg{0xff131517};
const juce::Colour kBarSurface{0xff1e2124};
const juce::Colour kBarBorder{0xff353a3f};
const juce::Colour kBarInk{0xffedf0ec};
const juce::Colour kBarMuted{0xff9aa1a7};
const juce::Colour kBarAccent{0xffb02922};
const juce::Colour kBarCyan{0xff38dcff};

bool hasRomOrSysexExtension(const juce::File& f) {
    if (f.isDirectory())
        return true;
    const auto ext = f.getFileExtension().toLowerCase();
    return ext == ".zip" || ext == ".bin" || ext == ".rom" || ext == ".low"
        || ext == ".hig" || ext == ".syx";
}

} // namespace

OpenAMSQ80Editor::TopBarLaf::TopBarLaf() {
    setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xff191c1f));
    setColour(juce::PopupMenu::textColourId, kBarInk);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, kBarAccent);
    setColour(juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    setColour(juce::ComboBox::backgroundColourId, kBarSurface);
    setColour(juce::ComboBox::outlineColourId, kBarBorder);
    setColour(juce::ComboBox::textColourId, kBarInk);
    setColour(juce::ComboBox::arrowColourId, juce::Colour(0xffadb3b8));
}

void OpenAMSQ80Editor::TopBarLaf::drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour& bg,
                                                       bool hover, bool down) {
    auto r = b.getLocalBounds().toFloat().reduced(0.5f);
    juce::Colour fill = bg;
    if (b.getToggleState())
        fill = kBarAccent;
    if (hover)
        fill = fill.brighter(0.14f);
    if (down)
        fill = fill.darker(0.18f);
    g.setColour(fill);
    g.fillRoundedRectangle(r, 2.5f);
    g.setColour(b.getToggleState() ? kBarAccent.brighter(0.3f) : kBarBorder);
    g.drawRoundedRectangle(r, 2.5f, 0.9f);
}

juce::Font OpenAMSQ80Editor::TopBarLaf::getTextButtonFont(juce::TextButton&, int) {
    return sq80_ui::Sq80Fonts::make(sq80_ui::Sq80Fonts::archivoSemiCondBold(), 10.5f, 0.03f);
}

void OpenAMSQ80Editor::TopBarLaf::drawComboBox(juce::Graphics& g, int w, int h, bool, int, int, int, int,
                                               juce::ComboBox& box) {
    const juce::Rectangle<float> r(0.5f, 0.5f, static_cast<float>(w) - 1.0f, static_cast<float>(h) - 1.0f);
    g.setColour(box.findColour(juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle(r, 2.5f);
    g.setColour(box.findColour(juce::ComboBox::outlineColourId));
    g.drawRoundedRectangle(r, 2.5f, 0.9f);
    juce::Path tri;
    const float cx = static_cast<float>(w) - 10.0f;
    const float cy = static_cast<float>(h) * 0.5f;
    tri.startNewSubPath(cx - 3.5f, cy - 1.5f);
    tri.lineTo(cx + 3.5f, cy - 1.5f);
    tri.lineTo(cx, cy + 2.8f);
    tri.closeSubPath();
    g.setColour(box.findColour(juce::ComboBox::arrowColourId));
    g.fillPath(tri);
}

juce::Font OpenAMSQ80Editor::TopBarLaf::getComboBoxFont(juce::ComboBox&) {
    return sq80_ui::Sq80Fonts::make(sq80_ui::Sq80Fonts::archivoSemiCondBold(), 10.5f, 0.02f);
}

juce::Font OpenAMSQ80Editor::TopBarLaf::getPopupMenuFont() {
    return sq80_ui::Sq80Fonts::make(sq80_ui::Sq80Fonts::archivoSemiCondBold(), 12.0f);
}

int OpenAMSQ80Editor::computeFittedWidth(int logicalW, int logicalH, int availW, int availH) noexcept {
    if (logicalW <= 0 || logicalH <= 0 || availW <= 0 || availH <= 0)
        return logicalW;
    const double sx = static_cast<double>(availW) / static_cast<double>(logicalW);
    const double sy = static_cast<double>(availH) / static_cast<double>(logicalH);
    const double s = std::min({1.0, sx, sy});
    return std::max(640, static_cast<int>(std::floor(static_cast<double>(logicalW) * s)));
}

OpenAMSQ80Editor::OpenAMSQ80Editor(OpenAMSQ80Processor& processor)
    : AudioProcessorEditor(&processor),
      proc_(processor),
      stage_(*this),
      panel_(processor, {
          [this]() { openCartridgeMenu(); },
          [this]() { browseLoadRom(); },
          [this](const char* id, juce::Rectangle<int> sr) { showParamContextMenu(id, sr); }
      }),
      deck_(processor, {
          [this](const char* id, juce::Rectangle<int> sr) { showParamContextMenu(id, sr); },
          {}
      }) {
    setLookAndFeel(&laf_);
    setOpaque(true);
    setWantsKeyboardFocus(true);

    addAndMakeVisible(stage_);
    setupTopBar();
    stage_.addAndMakeVisible(panel_);
    stage_.addChildComponent(deck_);

    panel_.setKeybedVisible(proc_.isKeybedVisible());
    deck_.setVisible(proc_.isDeckExpanded());
    deckBtn_.setToggleState(proc_.isDeckExpanded(), juce::dontSendNotification);
    keysBtn_.setToggleState(proc_.isKeybedVisible(), juce::dontSendNotification);

    userScale_ = std::clamp(proc_.extendedSettings().uiScale, 0.5f, 1.5f);
    setResizable(true, true);
    setConstrainer(&constrainer_);
    updateWindowAspect(userScale_);

    refreshBankCombo();
    refreshFromProcessorNow();
    startTimerHz(30);
}

OpenAMSQ80Editor::~OpenAMSQ80Editor() {
    stopTimer();
    stopBrowserAudition();
    releaseAllQwertyNotes();
    panel_.releaseAllInputs();
    deck_.releaseAllInputs();
    juce::PopupMenu::dismissAllActiveMenus();
    activeChooser_.reset();
    settingsDialog_.reset();
    patchBrowser_.reset();
    setConstrainer(nullptr);
    setLookAndFeel(nullptr);
}

void OpenAMSQ80Editor::stopBrowserAudition() {
    ++auditionGen_;
    if (auditionActive_) {
        auditionActive_ = false;
        proc_.sendUiNoteOff(60);
    }
}

bool OpenAMSQ80Editor::isQwertyOrShortcutBlocked() const noexcept {
    return isSettingsOpen()
        || (patchBrowser_ != nullptr && patchBrowser_->isVisible())
        || dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr
        || juce::ModalComponentManager::getInstance()->getNumModalComponents() > 0;
}

void OpenAMSQ80Editor::setupTopBar() {
    auto addBtn = [this](juce::TextButton& b, const juce::String& tip, juce::Colour bg = kBarSurface) {
        b.setLookAndFeel(&laf_);
        b.setColour(juce::TextButton::buttonColourId, bg);
        b.setColour(juce::TextButton::textColourOffId, kBarInk);
        b.setTooltip(tip);
        b.setWantsKeyboardFocus(false);
        stage_.addAndMakeVisible(b);
    };

    bankCombo_.setLookAndFeel(&laf_);
    bankCombo_.setWantsKeyboardFocus(false);
    bankCombo_.onChange = [this]() {
        const auto list = proc_.bankList();
        const int idx = bankCombo_.getSelectedId() - 1;
        if (idx >= 0 && idx < static_cast<int>(list.size()))
            proc_.selectBankPatch(list[static_cast<size_t>(idx)].first, 0);
    };
    stage_.addAndMakeVisible(bankCombo_);

    addBtn(prevBtn_, "Previous patch");
    addBtn(patchBtn_, "Open Patch & Bank Browser");
    addBtn(nextBtn_, "Next patch");
    addBtn(loadRomBtn_, "Load SQ-80 ROM zip or folder");
    addBtn(importSyxBtn_, "Import SQ-80 / ESQ-1 .syx or cartridge image");
    addBtn(saveSyxBtn_, "Export current patch or bank as .syx");
    addBtn(abABtn_, "Compare slot A");
    addBtn(abBBtn_, "Compare slot B");
    addBtn(abCopyBtn_, "Copy active A/B slot to the other slot");
    addBtn(undoBtn_, "Undo edit (Cmd/Ctrl+Z)");
    addBtn(redoBtn_, "Redo edit (Cmd/Ctrl+Shift+Z)");
    addBtn(deckBtn_, "Show/hide Integrated Voice Programmer Deck");
    addBtn(keysBtn_, "Show/hide 61-key keybed and wheels");
    addBtn(panicBtn_, "All Sound Off (Esc)", juce::Colour(0xff2c1a1a));
    addBtn(settingsBtn_, "Open Extended Settings");

    zoomCombo_.setLookAndFeel(&laf_);
    zoomCombo_.setWantsKeyboardFocus(false);
    zoomCombo_.addItem("75%", 75);
    zoomCombo_.addItem("100%", 100);
    zoomCombo_.addItem("125%", 125);
    zoomCombo_.addItem("150%", 150);
    zoomCombo_.setSelectedId(100, juce::dontSendNotification);
    zoomCombo_.onChange = [this]() {
        const int pct = zoomCombo_.getSelectedId();
        if (pct > 0)
            setZoomScale(static_cast<float>(pct) / 100.0f);
    };
    stage_.addAndMakeVisible(zoomCombo_);

    prevBtn_.onClick = [this]() { proc_.stepPatch(-1); refreshFromProcessorNow(); };
    nextBtn_.onClick = [this]() { proc_.stepPatch(1); refreshFromProcessorNow(); };
    patchBtn_.onClick = [this]() { openPatchBrowser(); };
    loadRomBtn_.onClick = [this]() { browseLoadRom(); };
    importSyxBtn_.onClick = [this]() { browseImportSysex(); };
    saveSyxBtn_.onClick = [this]() { browseSaveSysex(); };
    abABtn_.onClick = [this]() { proc_.selectAbSlot(0); refreshFromProcessorNow(); };
    abBBtn_.onClick = [this]() { proc_.selectAbSlot(1); refreshFromProcessorNow(); };
    abCopyBtn_.onClick = [this]() { proc_.copyAbSlot(); showStatusBanner("Copied A/B slot"); };
    undoBtn_.onClick = [this]() { proc_.undoEdit(); refreshFromProcessorNow(); };
    redoBtn_.onClick = [this]() { proc_.redoEdit(); refreshFromProcessorNow(); };
    deckBtn_.onClick = [this]() { setDeckExpanded(!proc_.isDeckExpanded()); };
    keysBtn_.onClick = [this]() { setKeybedVisible(!proc_.isKeybedVisible()); };
    panicBtn_.onClick = [this]() {
        stopBrowserAudition();
        panel_.releaseAllInputs();
        deck_.releaseAllInputs();
        proc_.triggerPanic();
        releaseAllQwertyNotes();
        showStatusBanner("All Sound Off");
    };
    settingsBtn_.onClick = [this]() { openSettingsDialog(); };
}

int OpenAMSQ80Editor::currentLogicalH() const noexcept {
    return kTopBarH + panel_.currentLogicalH() + (proc_.isDeckExpanded() ? sq80_ui::Sq80EditorDeck::kLogicalH : 0);
}

void OpenAMSQ80Editor::updateWindowAspect(float desiredScale) {
    const int lh = currentLogicalH();
    const double aspect = static_cast<double>(kLogicalW) / static_cast<double>(lh);
    constrainer_.contentAspect = aspect;
    constrainer_.setSizeLimits(640, static_cast<int>(std::round(640.0 / aspect)) + kFooterH,
                               static_cast<int>(kLogicalW * 2), static_cast<int>(lh * 2) + kFooterH);

    int targetW = static_cast<int>(std::round(static_cast<double>(kLogicalW) * static_cast<double>(desiredScale)));
    int targetH = static_cast<int>(std::round(static_cast<double>(lh) * static_cast<double>(desiredScale))) + kFooterH;
    if (const auto* disp = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()) {
        const auto area = disp->userArea.reduced(40, 60);
        if (desiredScale <= 1.0f && (targetW > area.getWidth() || targetH > area.getHeight())) {
            targetW = computeFittedWidth(kLogicalW, lh, area.getWidth(), std::max(1, area.getHeight() - kFooterH));
            targetH = static_cast<int>(std::round(static_cast<double>(targetW) / aspect)) + kFooterH;
        }
    }
    setSize(targetW, targetH);
    layoutStage();
}

void OpenAMSQ80Editor::layoutStage() {
    const auto content = getLocalBounds().withTrimmedBottom(kFooterH);
    const int lh = currentLogicalH();
    stage_.setBounds(0, 0, kLogicalW, lh);
    const float sx = static_cast<float>(content.getWidth()) / static_cast<float>(kLogicalW);
    const float sy = static_cast<float>(std::max(1, content.getHeight())) / static_cast<float>(lh);
    const float s = std::min(sx, sy);
    const float ox = (static_cast<float>(content.getWidth()) - static_cast<float>(kLogicalW) * s) * 0.5f;
    stage_.setTransform(juce::AffineTransform::scale(s).translated(ox, 0.0f));

    int x = 148;
    const int y = 6;
    const int bh = 22;
    auto place = [&](juce::Component& c, int w, int gap = 4) {
        c.setBounds(x, y, w, bh);
        x += w + gap;
    };

    place(bankCombo_, 146, 5);
    place(prevBtn_, 22, 2);
    place(patchBtn_, 118, 2);
    place(nextBtn_, 22, 8);
    place(loadRomBtn_, 74, 4);
    place(importSyxBtn_, 80, 4);
    place(saveSyxBtn_, 66, 8);
    place(abABtn_, 22, 2);
    place(abBBtn_, 22, 2);
    place(abCopyBtn_, 42, 6);
    place(undoBtn_, 42, 2);
    place(redoBtn_, 42, 8);

    // Right-aligned view & settings controls
    int rx = kLogicalW - 10;
    auto placeR = [&](juce::Component& c, int w, int gap = 4) {
        rx -= w;
        c.setBounds(rx, y, w, bh);
        rx -= gap;
    };
    placeR(settingsBtn_, 72, 4);
    placeR(zoomCombo_, 62, 6);
    placeR(panicBtn_, 50, 6);
    placeR(keysBtn_, 44, 4);
    placeR(deckBtn_, 92, 6);

    const int ph = panel_.currentLogicalH();
    panel_.setBounds(0, kTopBarH, kLogicalW, ph);
    deck_.setVisible(proc_.isDeckExpanded());
    if (proc_.isDeckExpanded())
        deck_.setBounds(0, kTopBarH + ph, kLogicalW, sq80_ui::Sq80EditorDeck::kLogicalH);

    const auto overlay = getLocalBounds().reduced(std::max(18, getWidth() / 16), std::max(18, getHeight() / 16));
    if (settingsDialog_ != nullptr)
        settingsDialog_->setBounds(overlay);
    if (patchBrowser_ != nullptr)
        patchBrowser_->setBounds(overlay);
}

void OpenAMSQ80Editor::paintTopBar(juce::Graphics& g) const {
    g.fillAll(kBarBg);
    g.setColour(kBarBorder);
    g.drawLine(0.0f, static_cast<float>(kTopBarH) - 0.5f, static_cast<float>(kLogicalW), static_cast<float>(kTopBarH) - 0.5f, 1.0f);

    // Red accent slash + suite title
    juce::Path slash;
    slash.addQuadrilateral(13.0f, 10.0f, 16.5f, 10.0f, 12.5f, 24.0f, 9.0f, 24.0f);
    g.setColour(kBarAccent);
    g.fillPath(slash);
    g.setColour(kBarInk);
    g.setFont(sq80_ui::Sq80Fonts::make(sq80_ui::Sq80Fonts::archivoBoldItalic(), 13.5f, 0.04f));
    g.drawText("OPENAM-SQ80", 22, 6, 120, 22, juce::Justification::centredLeft);

    if (statusTicks_ > 0 && statusBanner_.isNotEmpty()) {
        g.setColour(kBarCyan);
        g.setFont(sq80_ui::Sq80Fonts::make(sq80_ui::Sq80Fonts::mono(), 9.0f));
        g.drawText(statusBanner_, 928, 6, 152, 22, juce::Justification::centred);
    }
}

void OpenAMSQ80Editor::paint(juce::Graphics& g) {
    g.fillAll(kBarBg);
    const auto footer = getLocalBounds().removeFromBottom(kFooterH);
    g.setColour(kBarBorder);
    g.fillRect(footer.getX(), footer.getY(), footer.getWidth(), 1);
    g.setColour(kBarMuted);
    g.setFont(sq80_ui::Sq80Fonts::make(sq80_ui::Sq80Fonts::mono(), 10.5f));
    g.drawText("v" JucePlugin_VersionString,
               footer.reduced(8, 1).withTrimmedRight(18),
               juce::Justification::centredRight, false);
}

void OpenAMSQ80Editor::paintOverChildren(juce::Graphics& g) {
    if (!dragOver_)
        return;
    const auto r = getLocalBounds().toFloat().reduced(8.0f);
    g.setColour(juce::Colour(0xc80a1014));
    g.fillRoundedRectangle(r, 8.0f);
    g.setColour(kBarCyan);
    g.drawRoundedRectangle(r, 8.0f, 2.5f);
    g.setColour(juce::Colours::white);
    g.setFont(sq80_ui::Sq80Fonts::make(sq80_ui::Sq80Fonts::archivoBoldItalic(), 24.0f, 0.04f));
    g.drawText("DROP SQ-80 ROM (.ZIP / .BIN) OR .SYX FILE", r.toNearestInt(), juce::Justification::centred);
}

void OpenAMSQ80Editor::resized() {
    if (getWidth() > 0)
        userScale_ = static_cast<float>(getWidth()) / static_cast<float>(kLogicalW);
    layoutStage();
}

void OpenAMSQ80Editor::setDeckExpanded(bool expanded) {
    if (!expanded)
        deck_.releaseAllInputs();
    proc_.setDeckExpanded(expanded);
    deckBtn_.setToggleState(expanded, juce::dontSendNotification);
    deckBtn_.setButtonText(expanded ? "EDIT DECK ^" : "EDIT DECK v");
    updateWindowAspect(userScale_);
    refreshFromProcessorNow();
}

void OpenAMSQ80Editor::setKeybedVisible(bool visible) {
    if (!visible)
        releaseAllQwertyNotes();
    proc_.setKeybedVisible(visible);
    panel_.setKeybedVisible(visible);
    keysBtn_.setToggleState(visible, juce::dontSendNotification);
    updateWindowAspect(userScale_);
    refreshFromProcessorNow();
}

void OpenAMSQ80Editor::setZoomScale(float scale) {
    userScale_ = std::clamp(scale, 0.5f, 1.5f);
    auto s = proc_.extendedSettings();
    s.uiScale = userScale_;
    proc_.applyExtendedSettings(s);
    const int pct = static_cast<int>(std::lround(userScale_ * 100.0f));
    zoomCombo_.setSelectedId(pct, juce::dontSendNotification);
    updateWindowAspect(userScale_);
}

void OpenAMSQ80Editor::openSettingsDialog() {
    releaseAllQwertyNotes();
    closePatchBrowser();
    if (settingsDialog_ != nullptr) {
        settingsDialog_->setVisible(true);
        settingsDialog_->toFront(true);
        return;
    }
    const auto hwInfo = proc_.buildHardwareRomInfo(
        [this]() { browseLoadRom(); },
        [this]() { browseBackupNvram(); },
        [this]() { browseRestoreNvram(); });
    suite::ExtendedSettingsDialog::Callbacks cb;
    cb.onSettingsChanged = [this](const suite::ExtendedSettings& s) {
        proc_.applyExtendedSettings(s);
        if (s.keyboardVisible != proc_.isKeybedVisible())
            setKeybedVisible(s.keyboardVisible);
        if (std::abs(s.uiScale - userScale_) > 0.02f)
            setZoomScale(s.uiScale);
    };
    cb.onSaveDefaults = [this]() { proc_.saveDefaultSettings(); showStatusBanner("Defaults saved"); };
    cb.onSaveCcProfile = [this](const juce::File& f) { proc_.midiCc().saveProfile(f); showStatusBanner("CC profile saved"); };
    cb.onLoadCcProfile = [this](const juce::File& f) { proc_.midiCc().loadProfile(f); showStatusBanner("CC profile loaded"); };
    cb.onClose = [safe = juce::Component::SafePointer<OpenAMSQ80Editor>(this)]() {
        juce::MessageManager::callAsync([safe]() {
            if (safe != nullptr)
                safe->closeSettingsDialog();
        });
    };

    settingsDialog_ = std::make_unique<suite::ExtendedSettingsDialog>(
        proc_.extendedSettings(), &proc_.midiCc(), hwInfo, std::move(cb), "OpenAM-SQ80");
    settingsDialog_->setTheme(suite::ToolbarTheme::forTheme(proc_.extendedSettings().theme, kBarAccent));
    addAndMakeVisible(*settingsDialog_);
    layoutStage();
}

void OpenAMSQ80Editor::closeSettingsDialog() {
    settingsDialog_.reset();
}

bool OpenAMSQ80Editor::isSettingsOpen() const noexcept {
    return settingsDialog_ != nullptr && settingsDialog_->isVisible();
}

void OpenAMSQ80Editor::openPatchBrowser() {
    releaseAllQwertyNotes();
    closeSettingsDialog();
    if (patchBrowser_ != nullptr) {
        proc_.rescanUserBanks();
        patchBrowser_->reload();
        patchBrowser_->setVisible(true);
        patchBrowser_->toFront(true);
        return;
    }
    suite::PatchBrowserComponent::Callbacks cb;
    cb.onLoadPatch = [this](const suite::PatchRecord& r) {
        proc_.selectBankPatch(r.bankId, r.slotIndex);
        refreshFromProcessorNow();
    };
    cb.onAutoAudition = [this]() {
        const auto gen = ++auditionGen_;
        if (auditionActive_)
            proc_.sendUiNoteOff(60);
        proc_.sendUiNoteOn(60, 100);
        auditionActive_ = true;
        juce::Timer::callAfterDelay(260, [safe = juce::Component::SafePointer<OpenAMSQ80Editor>(this), gen]() {
            if (safe == nullptr || safe->auditionGen_ != gen)
                return;
            safe->auditionActive_ = false;
            safe->proc_.sendUiNoteOff(60);
        });
    };
    cb.onStopAudition = [this]() { stopBrowserAudition(); };
    cb.onRevertPatch = [this]() { proc_.revertCurrentPatch(); refreshFromProcessorNow(); };
    cb.onInitPatch = [this]() { proc_.loadInitPatch(); refreshFromProcessorNow(); };
    cb.onMutatePatch = [this](float amt) { proc_.loadMutatedPatch(amt); refreshFromProcessorNow(); };
    cb.onImportFiles = [this]() { browseImportSysex(); };
    cb.onExportSyx = [this]() { browseSaveSysex(); };
    cb.onLoadCartridge = [this](const juce::String& slotId) { browseImportSysex(slotId); };
    cb.onRescan = [this]() { proc_.rescanUserBanks(); };
    cb.onClose = [safe = juce::Component::SafePointer<OpenAMSQ80Editor>(this)]() {
        juce::MessageManager::callAsync([safe]() {
            if (safe != nullptr)
                safe->closePatchBrowser();
        });
    };

    patchBrowser_ = std::make_unique<suite::PatchBrowserComponent>(proc_.patchManager(), std::move(cb));
    patchBrowser_->setTheme(suite::ToolbarTheme::forTheme(proc_.extendedSettings().theme, kBarAccent));
    patchBrowser_->setCurrentPatchUri(proc_.currentBankId() + "::" + juce::String(proc_.currentPatchIndex()), false);
    addAndMakeVisible(*patchBrowser_);
    layoutStage();
}

void OpenAMSQ80Editor::closePatchBrowser() {
    stopBrowserAudition();
    patchBrowser_.reset();
}

void OpenAMSQ80Editor::refreshBankCombo() {
    const auto list = proc_.bankList();
    const auto curId = proc_.currentBankId();
    if (static_cast<int>(list.size()) == lastBankCount_ && curId == lastBankId_)
        return;
    lastBankCount_ = static_cast<int>(list.size());
    lastBankId_ = curId;
    bankCombo_.clear(juce::dontSendNotification);
    int selId = 1;
    for (size_t i = 0u; i < list.size(); ++i) {
        bankCombo_.addItem(list[i].second, static_cast<int>(i) + 1);
        if (list[i].first == curId)
            selId = static_cast<int>(i) + 1;
    }
    bankCombo_.setSelectedId(selId, juce::dontSendNotification);
}

void OpenAMSQ80Editor::showStatusBanner(const juce::String& text) {
    statusBanner_ = text;
    statusTicks_ = 90;
    stage_.repaint(880, 0, 220, kTopBarH);
}

void OpenAMSQ80Editor::refreshFromProcessorNow() {
    // Wait-free UI snapshot read (never locks boardMutex_ on the UI thread).
    const auto& snap = proc_.readUiSnapshot();
    panel_.setSnapshot(snap);
    if (deck_.isVisible())
        deck_.setSnapshot(snap);

    refreshBankCombo();
    const int pi = proc_.currentPatchIndex();
    const juce::String name = juce::String(snap.patchName).trim();
    const juce::String num = juce::String(pi + 1).paddedLeft('0', 2);
    const juce::String label = num + " " + (name.isEmpty() ? juce::String("INIT") : name);
    if (pi != lastPatchIdx_ || patchBtn_.getButtonText() != label) {
        lastPatchIdx_ = pi;
        patchBtn_.setButtonText(label);
    }
    if (patchBrowser_ != nullptr && patchBrowser_->isVisible())
        patchBrowser_->setCurrentPatchUri(proc_.currentBankId() + "::" + juce::String(pi), false);

    const int ab = proc_.activeAbSlot();
    abABtn_.setToggleState(ab == 0, juce::dontSendNotification);
    abBBtn_.setToggleState(ab == 1, juce::dontSendNotification);
    deckBtn_.setButtonText(proc_.isDeckExpanded() ? "EDIT DECK ^" : "EDIT DECK v");
    deckBtn_.setToggleState(proc_.isDeckExpanded(), juce::dontSendNotification);
    keysBtn_.setToggleState(proc_.isKeybedVisible(), juce::dontSendNotification);
}

void OpenAMSQ80Editor::timerCallback() {
    proc_.syncPendingMidiProgramMessageThread();
    sq80::Sq80Patch boardPatch;
    if (proc_.consumeBoardPatchChanged(boardPatch))
        proc_.syncApvtsFromPatch(boardPatch);

    refreshFromProcessorNow();

    ++blinkTick_;
    if (blinkTick_ >= 8) {
        blinkTick_ = 0;
        blinkOn_ = !blinkOn_;
        panel_.setBlinkPhase(blinkOn_);
    }
    if (statusTicks_ > 0) {
        --statusTicks_;
        if (statusTicks_ == 0)
            stage_.repaint(880, 0, 220, kTopBarH);
    }

    syncQwertyKeys();
}

bool OpenAMSQ80Editor::isQwertyActive() const noexcept {
    if (proc_.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
        return true;
    return proc_.extendedSettings().qwertyCaptureEnabled;
}

int OpenAMSQ80Editor::heldQwertyCount() const noexcept {
    int count = 0;
    for (bool d : qwertyDown_) {
        if (d)
            ++count;
    }
    return count;
}

void OpenAMSQ80Editor::releaseAllQwertyNotes() {
    for (size_t i = 0u; i < qwertyDown_.size(); ++i) {
        if (!qwertyDown_[i])
            continue;
        qwertyDown_[i] = false;
        proc_.sendUiNoteOff(kQwertyMap[i].midiNote);
    }
}

void OpenAMSQ80Editor::processQwertyKeyStateForTest(int keyCode, bool down, bool modifierHeld) {
    if (modifierHeld) {
        releaseAllQwertyNotes();
        return;
    }
    for (size_t i = 0u; i < qwertyDown_.size(); ++i) {
        if (kQwertyMap[i].code != keyCode)
            continue;
        if (down && !qwertyDown_[i]) {
            qwertyDown_[i] = true;
            proc_.sendUiNoteOn(kQwertyMap[i].midiNote, 100);
        }
        if (!down && qwertyDown_[i]) {
            qwertyDown_[i] = false;
            proc_.sendUiNoteOff(kQwertyMap[i].midiNote);
        }
        return;
    }
}

void OpenAMSQ80Editor::syncQwertyKeys() {
    if (!isQwertyActive() || isQwertyOrShortcutBlocked() || !hasKeyboardFocus(true)) {
        releaseAllQwertyNotes();
        return;
    }
    const auto mods = juce::ModifierKeys::getCurrentModifiersRealtime();
    if (mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown()) {
        releaseAllQwertyNotes();
        return;
    }
    for (size_t i = 0u; i < qwertyDown_.size(); ++i) {
        const bool down = juce::KeyPress::isKeyCurrentlyDown(kQwertyMap[i].code);
        if (down && !qwertyDown_[i]) {
            qwertyDown_[i] = true;
            proc_.sendUiNoteOn(kQwertyMap[i].midiNote, 100);
        }
        if (!down && qwertyDown_[i]) {
            qwertyDown_[i] = false;
            proc_.sendUiNoteOff(kQwertyMap[i].midiNote);
        }
    }
}

void OpenAMSQ80Editor::focusLost(FocusChangeType) {
    releaseAllQwertyNotes();
    panel_.releaseAllInputs();
    deck_.releaseAllInputs();
}

bool OpenAMSQ80Editor::keyPressed(const juce::KeyPress& key) {
    if (key == juce::KeyPress::escapeKey) {
        if (proc_.midiCc().isLearning()) { proc_.midiCc().cancelLearn(); return true; }
        if (isSettingsOpen()) { closeSettingsDialog(); return true; }
        if (patchBrowser_ != nullptr && patchBrowser_->isVisible()) { closePatchBrowser(); return true; }
        stopBrowserAudition();
        panel_.releaseAllInputs();
        deck_.releaseAllInputs();
        proc_.triggerPanic();
        releaseAllQwertyNotes();
        return true;
    }
    if (isQwertyOrShortcutBlocked()) {
        releaseAllQwertyNotes();
        return false;
    }
    if (key == juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0)) {
        proc_.undoEdit();
        refreshFromProcessorNow();
        return true;
    }
    if (key == juce::KeyPress('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0)) {
        proc_.redoEdit();
        refreshFromProcessorNow();
        return true;
    }
    return false;
}

void OpenAMSQ80Editor::showParamContextMenu(const char* paramId, juce::Rectangle<int> screenRect) {
    if (paramId == nullptr)
        return;
    proc_.midiCc().showMenu(paramId, *this, &laf_, screenRect);
}

void OpenAMSQ80Editor::browseLoadRom() {
    activeChooser_ = std::make_unique<juce::FileChooser>(
        "Select SQ-80 ROM (.zip, .low, .hig, .bin, or folder)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
        "*.zip;*.bin;*.rom;*.low;*.hig", true);
    const int flags = juce::FileBrowserComponent::openMode
                    | juce::FileBrowserComponent::canSelectFiles
                    | juce::FileBrowserComponent::canSelectDirectories;
    juce::Component::SafePointer<OpenAMSQ80Editor> safe(this);
    activeChooser_->launchAsync(flags, [safe](const juce::FileChooser& fc) {
        if (safe == nullptr)
            return;
        const auto f = fc.getResult();
        if (!f.exists())
            return;
        juce::String msg;
        safe->proc_.loadRomFileOrDir(f, msg);
        safe->showStatusBanner(msg);
        safe->refreshFromProcessorNow();
    });
}

void OpenAMSQ80Editor::browseImportSysex(const juce::String& targetCartSlot) {
    activeChooser_ = std::make_unique<juce::FileChooser>(
        "Import SQ-80 / ESQ-1 SysEx or Cartridge Image",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
        "*.syx;*.bin;*.rom", true);
    const int flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
    juce::Component::SafePointer<OpenAMSQ80Editor> safe(this);
    activeChooser_->launchAsync(flags, [safe, targetCartSlot](const juce::FileChooser& fc) {
        if (safe == nullptr)
            return;
        const auto f = fc.getResult();
        if (!f.existsAsFile())
            return;
        juce::String msg;
        safe->proc_.importSysexFile(f, msg, targetCartSlot);
        safe->showStatusBanner(msg);
        safe->lastBankCount_ = -1;
        safe->refreshFromProcessorNow();
        if (safe->patchBrowser_ != nullptr)
            safe->patchBrowser_->reload();
    });
}

void OpenAMSQ80Editor::browseSaveSysex() {
    juce::PopupMenu m;
    m.setLookAndFeel(&laf_);
    m.addItem(1, "Save Current Patch (.syx)");
    m.addItem(2, "Save Current 40-Patch Bank (.syx)");
    juce::Component::SafePointer<OpenAMSQ80Editor> safe(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&saveSyxBtn_).withDeletionCheck(*this),
        [safe](int sel) {
            if (safe == nullptr || sel <= 0)
                return;
            const bool isBank = (sel == 2);
            safe->activeChooser_ = std::make_unique<juce::FileChooser>(
                isBank ? "Export 40-Patch Bank (.syx)" : "Export Current Patch (.syx)",
                juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                    .getChildFile(isBank ? "sq80_bank.syx" : "sq80_patch.syx"),
                "*.syx", true);
            const int flags = juce::FileBrowserComponent::saveMode
                            | juce::FileBrowserComponent::canSelectFiles
                            | juce::FileBrowserComponent::warnAboutOverwriting;
            safe->activeChooser_->launchAsync(flags, [safe, isBank](const juce::FileChooser& fc) {
                if (safe == nullptr)
                    return;
                const auto f = fc.getResult();
                if (f == juce::File())
                    return;
                const bool ok = isBank ? safe->proc_.exportCurrentBankSysex(f)
                                       : safe->proc_.exportCurrentPatchSysex(f);
                safe->showStatusBanner(ok ? "Saved " + f.getFileName() : "Save failed");
            });
        });
}

void OpenAMSQ80Editor::browseBackupNvram() {
    activeChooser_ = std::make_unique<juce::FileChooser>(
        "Backup 8 KB SQ-80 OSRAM (NVRAM)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("sq80_osram.bin"),
        "*.bin", true);
    const int flags = juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                    | juce::FileBrowserComponent::warnAboutOverwriting;
    juce::Component::SafePointer<OpenAMSQ80Editor> safe(this);
    activeChooser_->launchAsync(flags, [safe](const juce::FileChooser& fc) {
        if (safe == nullptr || fc.getResult() == juce::File())
            return;
        const bool ok = safe->proc_.backupOsRam(fc.getResult());
        safe->showStatusBanner(ok ? "NVRAM backed up" : "Backup failed");
    });
}

void OpenAMSQ80Editor::browseRestoreNvram() {
    activeChooser_ = std::make_unique<juce::FileChooser>(
        "Restore 8 KB SQ-80 OSRAM (NVRAM)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
        "*.bin", true);
    const int flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
    juce::Component::SafePointer<OpenAMSQ80Editor> safe(this);
    activeChooser_->launchAsync(flags, [safe](const juce::FileChooser& fc) {
        if (safe == nullptr || !fc.getResult().existsAsFile())
            return;
        const bool ok = safe->proc_.restoreOsRam(fc.getResult());
        safe->showStatusBanner(ok ? "NVRAM restored" : "Restore failed (need 8192 B)");
    });
}

void OpenAMSQ80Editor::openCartridgeMenu() {
    juce::PopupMenu m;
    m.setLookAndFeel(&laf_);
    m.addItem(1, "Load Cartridge A (.syx / .bin)...");
    m.addItem(2, "Load Cartridge B (.syx / .bin)...");
    juce::Component::SafePointer<OpenAMSQ80Editor> safe(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&panel_).withDeletionCheck(*this),
        [safe](int sel) {
            if (safe == nullptr || sel <= 0)
                return;
            safe->browseImportSysex(sel == 1 ? "cart_a" : "cart_b");
        });
}

bool OpenAMSQ80Editor::isInterestedInFileDrag(const juce::StringArray& files) {
    for (const auto& s : files) {
        if (hasRomOrSysexExtension(juce::File(s)))
            return true;
    }
    return false;
}

void OpenAMSQ80Editor::fileDragEnter(const juce::StringArray&, int, int) {
    dragOver_ = true;
    repaint();
}

void OpenAMSQ80Editor::fileDragExit(const juce::StringArray&) {
    dragOver_ = false;
    repaint();
}

void OpenAMSQ80Editor::filesDropped(const juce::StringArray& files, int, int) {
    dragOver_ = false;
    repaint();
    for (const auto& s : files) {
        const juce::File f(s);
        if (!f.exists())
            continue;
        juce::String msg;
        if (f.getFileExtension().toLowerCase() == ".syx") {
            proc_.importSysexFile(f, msg);
            showStatusBanner(msg);
            lastBankCount_ = -1;
            continue;
        }
        if (proc_.loadRomFileOrDir(f, msg)) {
            showStatusBanner(msg);
            continue;
        }
        proc_.importSysexFile(f, msg);
        showStatusBanner(msg);
        lastBankCount_ = -1;
    }
    refreshFromProcessorNow();
}

} // namespace sq80_plugin
