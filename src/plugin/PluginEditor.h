// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "plugin/PluginProcessor.h"
#include "suite/ExtendedSettingsDialog.h"
#include "suite/PatchBrowserComponent.h"
#include "ui/Sq80EditorDeck.h"
#include "ui/Sq80Panel.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <memory>

namespace sq80_plugin {

class OpenAMSQ80Editor final : public juce::AudioProcessorEditor,
                               public juce::FileDragAndDropTarget,
                               private juce::Timer {
public:
    static constexpr int kLogicalW = sq80_ui::Sq80Panel::kLogicalW;
    static constexpr int kTopBarH = 34;
    static constexpr int kFooterH = 20;

    static int computeFittedWidth(int logicalW, int logicalH, int availW, int availH) noexcept;

    explicit OpenAMSQ80Editor(OpenAMSQ80Processor& processor);
    ~OpenAMSQ80Editor() override;

    void setDeckExpanded(bool expanded);
    void setKeybedVisible(bool visible);
    void setZoomScale(float scale);
    void openSettingsDialog();
    void closeSettingsDialog();
    void openPatchBrowser();
    void closePatchBrowser();
    bool isSettingsOpen() const noexcept;
    void refreshFromProcessorNow();

    sq80_ui::Sq80Panel& panel() noexcept { return panel_; }
    sq80_ui::Sq80EditorDeck& deck() noexcept { return deck_; }
    bool isQwertyActive() const noexcept;
    int heldQwertyCount() const noexcept;
    void processQwertyKeyStateForTest(int keyCode, bool down, bool modifierHeld);

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;
    void focusLost(FocusChangeType cause) override;
    bool keyPressed(const juce::KeyPress& key) override;

private:
    class TopBarLaf final : public juce::LookAndFeel_V4 {
    public:
        TopBarLaf();
        void drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour& bg,
                                  bool hover, bool down) override;
        juce::Font getTextButtonFont(juce::TextButton& b, int buttonHeight) override;
        void drawComboBox(juce::Graphics& g, int w, int h, bool isDown, int bx, int by, int bw, int bh,
                          juce::ComboBox& box) override;
        juce::Font getComboBoxFont(juce::ComboBox& box) override;
        juce::Font getPopupMenuFont() override;
    };

    class Stage final : public juce::Component {
    public:
        explicit Stage(OpenAMSQ80Editor& owner) : owner_(owner) { setOpaque(true); }
        void paint(juce::Graphics& g) override { owner_.paintTopBar(g); }
    private:
        OpenAMSQ80Editor& owner_;
    };

    void timerCallback() override;
    void setupTopBar();
    void layoutStage();
    void paintTopBar(juce::Graphics& g) const;
    int currentLogicalH() const noexcept;
    void updateWindowAspect(float desiredScale);
    void refreshBankCombo();
    void showStatusBanner(const juce::String& text);
    void syncQwertyKeys();
    void releaseAllQwertyNotes();
    void stopBrowserAudition();
    bool isQwertyOrShortcutBlocked() const noexcept;
    void showParamContextMenu(const char* paramId, juce::Rectangle<int> screenRect);

    void browseLoadRom();
    void browseImportSysex(const juce::String& targetCartSlot = {});
    void browseSaveSysex();
    void browseBackupNvram();
    void browseRestoreNvram();
    void openCartridgeMenu();

    struct FooterConstrainer final : juce::ComponentBoundsConstrainer {
        double contentAspect = 0.0;
        void checkBounds(juce::Rectangle<int>& bounds, const juce::Rectangle<int>& prev,
                         const juce::Rectangle<int>& limits, bool top, bool left,
                         bool bottom, bool right) override {
            juce::ComponentBoundsConstrainer::checkBounds(bounds, prev, limits, top, left, bottom, right);
            if (contentAspect <= 0.0)
                return;
            if ((top || bottom) && !(left || right)) {
                const int contentW = static_cast<int>(std::lround(
                    static_cast<double>(std::max(1, bounds.getHeight() - kFooterH)) * contentAspect));
                bounds.setWidth(std::clamp(contentW, getMinimumWidth(), getMaximumWidth()));
                bounds.setHeight(static_cast<int>(std::lround(
                    static_cast<double>(bounds.getWidth()) / contentAspect)) + kFooterH);
                bounds.setX(prev.getX() + (prev.getWidth() - bounds.getWidth()) / 2);
                if (top)
                    bounds.setY(prev.getBottom() - bounds.getHeight());
                return;
            }
            const int targetH = static_cast<int>(std::lround(
                static_cast<double>(bounds.getWidth()) / contentAspect)) + kFooterH;
            const int clampedH = std::clamp(targetH, getMinimumHeight(), getMaximumHeight());
            bounds.setHeight(clampedH);
            if (clampedH != targetH) {
                const int clampedW = static_cast<int>(std::lround(
                    static_cast<double>(std::max(1, clampedH - kFooterH)) * contentAspect));
                bounds.setWidth(std::clamp(clampedW, getMinimumWidth(), getMaximumWidth()));
                if (left)
                    bounds.setX(prev.getRight() - bounds.getWidth());
            }
            if (top)
                bounds.setY(prev.getBottom() - bounds.getHeight());
        }
    };

    OpenAMSQ80Processor& proc_;
    TopBarLaf laf_;
    Stage stage_;
    sq80_ui::Sq80Panel panel_;
    sq80_ui::Sq80EditorDeck deck_;
    FooterConstrainer constrainer_;

    // Right-click and Alt-click open parameter menus in the suite, so these buttons ignore them.
    struct NoMenuClickButton final : juce::TextButton {
        using juce::TextButton::TextButton;
        // Decide at mouseDown so a mid-drag modifier change cannot leave the button pressed.
        void mouseDown(const juce::MouseEvent& e) override {
            menuGesture_ = e.mods.isPopupMenu() || e.mods.isAltDown();
            if (!menuGesture_)
                juce::TextButton::mouseDown(e);
        }
        void mouseDrag(const juce::MouseEvent& e) override {
            if (!menuGesture_)
                juce::TextButton::mouseDrag(e);
        }
        void mouseUp(const juce::MouseEvent& e) override {
            if (!menuGesture_)
                juce::TextButton::mouseUp(e);
        }
        bool menuGesture_ = false;
    };

    juce::ComboBox bankCombo_;
    NoMenuClickButton prevBtn_{"<"};
    NoMenuClickButton patchBtn_{"01 BELTOM"};
    NoMenuClickButton nextBtn_{">"};
    NoMenuClickButton loadRomBtn_{"LOAD ROM"};
    NoMenuClickButton importSyxBtn_{"IMPORT .SYX"};
    NoMenuClickButton saveSyxBtn_{"SAVE .SYX"};
    NoMenuClickButton abABtn_{"A"};
    NoMenuClickButton abBBtn_{"B"};
    NoMenuClickButton abCopyBtn_{"A>B"};
    NoMenuClickButton undoBtn_{"UNDO"};
    NoMenuClickButton redoBtn_{"REDO"};
    NoMenuClickButton deckBtn_{"EDIT DECK"};
    NoMenuClickButton keysBtn_{"KEYS"};
    NoMenuClickButton panicBtn_{"PANIC"};
    juce::ComboBox zoomCombo_;
    NoMenuClickButton settingsBtn_{"SETTINGS"};
    juce::TooltipWindow tooltipWindow_{this};

    std::unique_ptr<suite::ExtendedSettingsDialog> settingsDialog_;
    std::unique_ptr<suite::PatchBrowserComponent> patchBrowser_;
    std::unique_ptr<juce::FileChooser> activeChooser_;

    float userScale_ = 1.0f;
    bool dragOver_ = false;
    bool blinkOn_ = true;
    int blinkTick_ = 0;
    int lastBankCount_ = -1;
    juce::String lastBankId_;
    int lastPatchIdx_ = -1;
    juce::String statusBanner_;
    int statusTicks_ = 0;
    bool auditionActive_ = false;
    std::uint64_t auditionGen_ = 0;
    std::array<bool, 25> qwertyDown_{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OpenAMSQ80Editor)
};

} // namespace sq80_plugin
