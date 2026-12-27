// SPDX-License-Identifier: MPL-2.0
#include "plugin/PluginEditor.h"
#include "plugin/PluginProcessor.h"
#include "sysex/Sq80Patch.h"

#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <iostream>
#include <memory>

namespace {

bool savePng(const juce::Image& img, const juce::File& file) {
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    juce::FileOutputStream os(file);
    if (!os.openedOk())
        return false;
    juce::PNGImageFormat png;
    return png.writeImageToStream(img, os);
}

juce::Image renderComponent(juce::Component& comp, float scale) {
    const int pw = std::max(1, static_cast<int>(std::lround(static_cast<float>(comp.getWidth()) * scale)));
    const int ph = std::max(1, static_cast<int>(std::lround(static_cast<float>(comp.getHeight()) * scale)));
    juce::Image img(juce::Image::ARGB, pw, ph, true, juce::SoftwareImageType());
    {
        juce::Graphics g(img);
        g.addTransform(juce::AffineTransform::scale(scale));
        comp.paintEntireComponent(g, false);
    }
    return img;
}

void saveCrop(const juce::Image& full2x, const juce::File& out, int x1x, int y1x, int w1x, int h1x) {
    const juce::Rectangle<int> r(x1x * 2, y1x * 2, w1x * 2, h1x * 2);
    const auto clamped = r.getIntersection(full2x.getBounds());
    if (clamped.isEmpty())
        return;
    juce::Image crop(juce::Image::ARGB, clamped.getWidth(), clamped.getHeight(), true, juce::SoftwareImageType());
    {
        juce::Graphics g(crop);
        g.drawImage(full2x, 0, 0, clamped.getWidth(), clamped.getHeight(),
                    clamped.getX(), clamped.getY(), clamped.getWidth(), clamped.getHeight());
    }
    savePng(crop, out);
}

} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI guiInit;

    bool noRom = false;
    bool selfTestOnly = false;
    juce::String settingsHwOut;
    juce::String romArg;
    juce::String outArg = "shots";

    for (int i = 1; i < argc; ++i) {
        const juce::String a(argv[i]);
        if (a == "--norom") { noRom = true; continue; }
        if (a == "--self-test") { selfTestOnly = true; continue; }
        if (a == "--settings-hw" && i + 1 < argc) { settingsHwOut = argv[++i]; continue; }
        if (a == "--rom" && i + 1 < argc) { romArg = argv[++i]; continue; }
        if (a == "--out" && i + 1 < argc) { outArg = argv[++i]; continue; }
    }

    const juce::File tmpDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                  .getChildFile("openam_sq80_shot_" + juce::String(juce::Random::getSystemRandom().nextInt(999999)));
    tmpDir.createDirectory();

    int exitCode = 0;
    {
        sq80_plugin::ProcessorOptions opts;
        opts.disableRomAutoDiscovery = true;
        opts.disableLastSession = true;
        opts.isolatedDataDir = tmpDir;
        sq80_plugin::OpenAMSQ80Processor::globalDefaultOptions() = opts;

        auto proc = std::make_unique<sq80_plugin::OpenAMSQ80Processor>(opts);
        proc->prepareToPlay(48000.0, 256);

        if (noRom && proc->isRomLoaded()) {
            std::cerr << "[FAIL] --norom did not suppress ROM auto-discovery\n";
            exitCode = 1;
        }
        if (!noRom && romArg.isNotEmpty()) {
            juce::String msg;
            if (!proc->loadRomFileOrDir(juce::File(romArg), msg))
                std::cerr << "[WARN] ROM load failed: " << msg << "\n";
            if (proc->isRomLoaded())
                std::cout << "[INFO] " << msg << "\n";
        }

        auto editor = std::make_unique<sq80_plugin::OpenAMSQ80Editor>(*proc);
        const int contentCollapsedH = sq80_plugin::OpenAMSQ80Editor::kTopBarH + sq80_ui::Sq80Panel::kPanelWithKeysH;
        const int collapsedH = contentCollapsedH + sq80_plugin::OpenAMSQ80Editor::kFooterH;
        const int expandedH = contentCollapsedH + sq80_ui::Sq80EditorDeck::kLogicalH
                            + sq80_plugin::OpenAMSQ80Editor::kFooterH;

        const juce::String geomErr = editor->panel().runGeometrySelfTest();
        if (geomErr.isNotEmpty()) {
            std::cerr << "[FAIL] Geometry self-test: " << geomErr << "\n";
            exitCode = 1;
        }
        if (editor->deck().hasAnyOverlap()) {
            std::cerr << "[FAIL] Editor deck has overlapping controls\n";
            exitCode = 1;
        }
        if (selfTestOnly)
            std::cout << "[OK] Self-test complete (romLoaded=" << (proc->isRomLoaded() ? 1 : 0) << ")\n";

        if (settingsHwOut.isNotEmpty()) {
            editor->setDeckExpanded(false);
            editor->setKeybedVisible(true);
            editor->setSize(1440, collapsedH);
            editor->openSettingsDialog();
            editor->resized();
            std::function<void(juce::Component&)> selectHwTab = [&](juce::Component& c) {
                if (auto* tabs = dynamic_cast<juce::TabbedComponent*>(&c))
                    for (int ti = 0; ti < tabs->getNumTabs(); ++ti)
                        if (tabs->getTabNames()[ti].containsIgnoreCase("Interface"))
                            tabs->setCurrentTabIndex(ti, false);
                for (auto* ch : c.getChildren())
                    selectHwTab(*ch);
            };
            selectHwTab(*editor);
            savePng(renderComponent(*editor, 1.0f), juce::File(settingsHwOut));
            tmpDir.deleteRecursively();
            return exitCode;
        }

        if (!selfTestOnly) {
            const juce::File outDir(outArg);
            outDir.createDirectory();

            // Select SQ-BRS (index 9 in factory v1.80) or keep BELTOM (0) with clean INT1 display
            editor->setDeckExpanded(false);
            editor->setKeybedVisible(true);
            editor->setSize(1440, collapsedH);
            editor->resized();
            editor->refreshFromProcessorNow();

            const juce::String baseName = noRom ? "norom.png" : "preview.png";
            const auto col1x = renderComponent(*editor, 1.0f);
            savePng(col1x, outDir.getChildFile(baseName));

            if (!noRom) {
                const auto col2x = renderComponent(*editor, 2.0f);
                saveCrop(col2x, outDir.getChildFile("crop_left.png"), 0, 34, 520, 296);
                saveCrop(col2x, outDir.getChildFile("crop_vfd.png"), 520, 56, 456, 224);
                saveCrop(col2x, outDir.getChildFile("crop_right.png"), 968, 56, 464, 240);
                saveCrop(col2x, outDir.getChildFile("crop_wheels.png"), 8, 356, 178, 194);

                // 0.75x scaled clean preview
                editor->setSize(1080, static_cast<int>(std::lround(static_cast<float>(contentCollapsedH) * 0.75f))
                                      + sq80_plugin::OpenAMSQ80Editor::kFooterH);
                editor->resized();
                editor->refreshFromProcessorNow();
                savePng(renderComponent(*editor, 1.0f), outDir.getChildFile("scale_075x.png"));

                // Expanded programmer deck
                editor->setDeckExpanded(true);
                editor->setSize(1440, expandedH);
                editor->resized();
                editor->refreshFromProcessorNow();
                const auto exp1x = renderComponent(*editor, 1.0f);
                savePng(exp1x, outDir.getChildFile("expanded.png"));

                const auto exp2x = renderComponent(*editor, 2.0f);
                saveCrop(exp2x, outDir.getChildFile("crop_deck_osc.png"), 8, contentCollapsedH, 740, 270);
                saveCrop(exp2x, outDir.getChildFile("crop_deck_env.png"), 8, contentCollapsedH + 258, 990, 238);

                // Lit showcase state (active Cmaj9 chord, deflected wheels, glowing scope & voice LEDs)
                auto patch = proc->readUiSnapshot().patch;
                const uint64_t heldLo = (1ull << 48) | (1ull << 52) | (1ull << 55) | (1ull << 59) | (1ull << 62);
                proc->setShowcaseState(patch, heldLo, 0u, 11800, 88, true);
                editor->refreshFromProcessorNow();
                savePng(renderComponent(*editor, 1.0f), outDir.getChildFile("lit.png"));
            }
            std::cout << "[OK] Rendered screenshots to " << outDir.getFullPathName() << "\n";
        }
    }

    tmpDir.deleteRecursively();
    return exitCode;
}
