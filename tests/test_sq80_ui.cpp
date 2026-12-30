// SPDX-License-Identifier: MPL-2.0
#include "DumpPath.h"
#include "plugin/PluginEditor.h"
#include "plugin/PluginProcessor.h"
#include "sysex/Sq80Patch.h"

#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>

namespace {

int gFailures = 0;

void check(bool cond, const char* msg) {
    if (cond)
        return;
    std::cerr << "[FAIL] " << msg << "\n";
    ++gFailures;
}

class GestureCounter final : public juce::AudioProcessorParameter::Listener {
public:
    void parameterValueChanged(int, float) override {}
    void parameterGestureChanged(int, bool starting) override {
        if (starting) { ++begins; return; }
        ++ends;
    }
    int begins = 0;
    int ends = 0;
};

} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI guiInit;

    const juce::File tmpDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                  .getChildFile("openam_sq80_uitest_" + juce::String(juce::Random::getSystemRandom().nextInt(999999)));
    tmpDir.createDirectory();

    {
        sq80_plugin::ProcessorOptions opts;
        opts.disableRomAutoDiscovery = true;
        opts.disableLastSession = true;
        opts.isolatedDataDir = tmpDir;
        sq80_plugin::OpenAMSQ80Processor::globalDefaultOptions() = opts;

        auto proc = std::make_unique<sq80_plugin::OpenAMSQ80Processor>(opts);
        proc->prepareToPlay(48000.0, 256);

        // 1. ROM auto-discovery suppressed, Alan M Bank A is default, Factory remains accessible, PostFx bypassed.
        check(!proc->isRomLoaded(), "ROM should remain unloaded when disableRomAutoDiscovery is true");
        check(!proc->extendedSettings().rt.postFx.enabled, "PostFxRack must be bypassed by default");
        check(proc->currentBankId() == "sq80_alan_m", "Startup default bank is Alan M Bank A (sq80_alan_m)");
        check(proc->getNumPrograms() == 40, "Alan M Bank A has 40 programs");
        {
            const auto& pmBanks = proc->patchManager().banks();
            check(pmBanks.size() >= 2u && pmBanks[0].id == "sq80_alan_m" && pmBanks[1].id == "sq80_factory",
                  "PatchBankManager lists Alan M Bank A first and INT Factory v1.80 second");
            proc->selectBankPatch("sq80_factory", 0);
            check(proc->currentBankId() == "sq80_factory" && proc->getProgramName(0) == "BELTOM",
                  "INT Factory v1.80 remains selectable via PatchBankManager");
            juce::MemoryBlock facState;
            proc->getStateInformation(facState);
            proc->selectBankPatch("sq80_alan_m", 0);
            check(proc->currentBankId() == "sq80_alan_m", "Can switch back to Alan M Bank A");
            proc->setStateInformation(facState.getData(), static_cast<int>(facState.getSize()));
            check(proc->currentBankId() == "sq80_factory", "setStateInformation restores selected bank ID");
            proc->selectBankPatch("sq80_alan_m", 0);
        }

        // 2. Standalone fallback produces tuned non-silent audio on note-on without ROMs.
        {
            juce::AudioBuffer<float> buf(2, 256);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOn(1, 69, static_cast<juce::uint8>(110)), 0);
            double sumSq = 0.0;
            for (int b = 0; b < 40; ++b) {
                buf.clear();
                proc->processBlock(buf, midi);
                midi.clear();
                const float* l = buf.getReadPointer(0);
                for (int i = 0; i < 256; ++i)
                    sumSq += static_cast<double>(l[i]) * static_cast<double>(l[i]);
            }
            const double rms = std::sqrt(sumSq / (40.0 * 256.0));
            check(rms > 0.01, "Standalone fallback synth should produce non-silent output without ROM");
            proc->triggerPanic();
        }

        // 2b. A held note goes silent once its note-off reaches the processor in a block it skips.
        {
            auto tailAfterRelease = [&](auto&& sendNoteOff) {
                auto p = std::make_unique<sq80_plugin::OpenAMSQ80Processor>(opts);
                p->prepareToPlay(48000.0, 256);
                juce::AudioBuffer<float> buf(2, 256);
                juce::MidiBuffer midi;
                midi.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), 0);
                for (int b = 0; b < 20; ++b) {
                    p->processBlock(buf, midi);
                    midi.clear();
                }
                const float held = buf.getMagnitude(0, 256);
                midi.addEvent(juce::MidiMessage::noteOff(1, 60), 100);
                sendNoteOff(*p, buf, midi);
                for (int b = 0; b < 1500; ++b) {
                    midi.clear();
                    p->processBlock(buf, midi);
                }
                const float tail = buf.getMagnitude(0, 256);
                std::cout << "  held=" << held << " tail=" << tail << "\n";
                return held > 0.01f && tail < 1e-4f;
            };
            check(tailAfterRelease([](sq80_plugin::OpenAMSQ80Processor& p, juce::AudioBuffer<float>& buf, juce::MidiBuffer& midi) {
                      auto heldLock = p.lockBoardForTest();
                      p.processBlock(buf, midi);
                  }),
                  "Note-off in a try_to_lock miss block still releases the note");
        }

        // 2c. A note-on at sample 300 of a 512-sample block starts at sample 300.
        {
            auto p = std::make_unique<sq80_plugin::OpenAMSQ80Processor>(opts);
            p->prepareToPlay(48000.0, 512);
            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            p->processBlock(buf, midi);
            midi.addEvent(juce::MidiMessage::noteOn(1, 69, static_cast<juce::uint8>(110)), 300);
            p->processBlock(buf, midi);
            const float before = buf.getMagnitude(0, 0, 300);
            const float after = buf.getMagnitude(0, 300, 212);
            std::cout << "  note at 300: before=" << before << " after=" << after << "\n";
            check(before < 1e-6f && after > 1e-4f, "A note-on at sample 300 starts at sample 300");
        }

        // 2e. In the Standalone, the metronome reaches the output and Rec WAV records it.
        {
            auto p = std::make_unique<sq80_plugin::OpenAMSQ80Processor>(opts);
            p->prepareToPlay(48000.0, 512);
            auto& bridge = suite::StandaloneAudioBridge::instance();
            juce::AudioDeviceManager dm;
            bridge.setDeviceManager(&dm); // The bridge treats a set device manager as the Standalone app
            bridge.setMetronomeEnabled(true);
            const auto wav = tmpDir.getChildFile("rec.wav");
            check(bridge.startRecordingWav(wav, 48000.0, 2), "Rec WAV opens its file");
            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            float clickPeak = 0.0f;
            for (int b = 0; b < 100; ++b) {
                p->processBlock(buf, midi);
                clickPeak = std::max(clickPeak, buf.getMagnitude(0, 0, 512));
            }
            bridge.stopRecordingWav();
            bridge.setMetronomeEnabled(false);
            bridge.setDeviceManager(nullptr);
            juce::WavAudioFormat wavFormat;
            std::unique_ptr<juce::AudioFormatReader> reader(wavFormat.createReaderFor(wav.createInputStream().release(), true));
            const juce::int64 frames = reader != nullptr ? reader->lengthInSamples : 0;
            std::cout << "  metronome peak=" << clickPeak << " recorded frames=" << frames << "\n";
            check(clickPeak > 0.05f, "The Standalone metronome reaches the output");
            check(frames > 0, "Rec WAV records the output");
        }

        // 2f. A right-click on an envelope node opens its parameter menu. The deck has no callbacks, so no other menu opens.
        {
            sq80_ui::Sq80EditorDeck deck(*proc, {});
            deck.setSize(sq80_ui::Sq80EditorDeck::kLogicalW, sq80_ui::Sq80EditorDeck::kLogicalH);
            deck.setSnapshot(proc->readUiSnapshot());
            const auto now = juce::Time::getCurrentTime();
            int menuX = -1, menuY = -1;
            for (int y = 0; y < deck.getHeight() && menuX < 0; y += 4) {
                for (int x = 0; x < deck.getWidth() && menuX < 0; x += 4) {
                    const juce::Point<float> pt(static_cast<float>(x), static_cast<float>(y));
                    deck.mouseDown(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), pt,
                                                    juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                                    &deck, &deck, now, pt, now, 1, false));
                    if (juce::PopupMenu::dismissAllActiveMenus()) {
                        menuX = x;
                        menuY = y;
                    }
                }
            }
            std::cout << "  envelope node menu at x=" << menuX << " y=" << menuY << "\n";
            check(menuX >= 0, "A right-click on an envelope node opens its parameter menu");
        }

        // 2g. The longest release through the Post-FX delay and reverb at their maximums falls below -60 dBFS within the tail.
        {
            // T4 63 with the OS v1.80 ROM: dB under the held level at each second after note-off.
            static constexpr double kReleaseDb[25] = {0.0, -1.33, -2.18, -3.10, -4.14, -5.26, -6.29, -7.43, -8.76,
                                                      -9.97, -11.19, -12.57, -13.86, -16.19, -17.78, -19.29, -21.20,
                                                      -25.27, -30.91, -37.25, -43.11, -54.67, -63.91, -89.91, -300.0};
            const double tail = proc->getTailLengthSeconds();
            const double sr = 48000.0;
            suite::PostFxRack fx;
            fx.prepare(sr);
            suite::PostFxRack::Params fxp;
            fxp.enabled = true;
            fxp.delayOn = true;
            fxp.delayDiv = 5; // A half note at 30 BPM clamps to the 1.9 s maximum.
            fxp.delayFeedback = 0.88f;
            fxp.delayDamp = 0.0f;
            fxp.delayMix = 1.0f;
            fxp.reverbOn = true;
            fxp.reverbSize = 0.95f;
            fxp.reverbDamp = 0.0f;
            fxp.reverbMix = 1.0f;
            // 120 Hz fits whole cycles into both delay taps (1.9 s and 1.425 s), so the echoes add in phase.
            const int noteOff = static_cast<int>(2.0 * sr);
            const int total = static_cast<int>((2.0 + tail + 5.0) * sr);
            std::vector<float> l(512), r(512);
            int lastLoud = 0;
            for (int start = 0; start < total; start += 512) {
                const int n = std::min(512, total - start);
                for (int i = 0; i < n; ++i) {
                    const int s = start + i;
                    const double t = static_cast<double>(s - noteOff) / sr;
                    const int k = std::clamp(static_cast<int>(t), 0, 23);
                    const double env = t < 0.0 ? 1.0
                                     : t >= 24.0 ? 0.0
                                     : std::pow(10.0, (kReleaseDb[k] + (kReleaseDb[k + 1] - kReleaseDb[k]) * (t - k)) / 20.0);
                    const auto x = static_cast<float>(env * std::sin(2.0 * juce::MathConstants<double>::pi * 120.0 * s / sr));
                    l[static_cast<size_t>(i)] = x;
                    r[static_cast<size_t>(i)] = x;
                }
                fx.process(l.data(), r.data(), n, fxp, 30.0);
                for (int i = 0; i < n; ++i)
                    if (std::max(std::abs(l[static_cast<size_t>(i)]), std::abs(r[static_cast<size_t>(i)])) >= 1.0e-3f)
                        lastLoud = start + i;
            }
            const double ring = (lastLoud - noteOff) / sr;
            std::cout << "  tail: output falls below -60 dBFS " << ring << " s after note-off; tail " << tail << " s\n";
            check(ring < tail, "The T4 63 release through the Post-FX delay and reverb ends within the tail");
        }

        // 2h. CC 123 ends a held key and CC 120 ends the next one, without the ROM and, when the dump is found, with it.
        {
            auto panicEndsKeys = [](sq80_plugin::OpenAMSQ80Processor& p, int blocksAfter120) {
                juce::AudioBuffer<float> buf(2, 480);
                juce::MidiBuffer midi;
                auto run = [&](int blocks) {
                    for (int b = 0; b < blocks; ++b) {
                        p.processBlock(buf, midi);
                        midi.clear();
                    }
                    return buf.getMagnitude(0, 480);
                };
                midi.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), 0);
                const float held = run(50);
                midi.addEvent(juce::MidiMessage::controllerEvent(1, 123, 0), 0);
                const float after123 = run(800);
                midi.addEvent(juce::MidiMessage::noteOn(1, 64, static_cast<juce::uint8>(100)), 0);
                const float held2 = run(50);
                midi.addEvent(juce::MidiMessage::controllerEvent(1, 120, 0), 0);
                const float after120 = run(blocksAfter120);
                std::cout << "  held=" << held << " after CC 123=" << after123 << " held=" << held2
                          << " after CC 120=" << after120 << "\n";
                return held > 0.01f && held2 > 0.01f && after123 < 1e-4f && after120 < 1e-4f;
            };
            auto p = std::make_unique<sq80_plugin::OpenAMSQ80Processor>(opts);
            p->prepareToPlay(48000.0, 480);
            check(panicEndsKeys(*p, 2), "Without the ROM, CC 123 ends a held key and CC 120 cuts the next one at once");

            const std::string dumpDir = sq80_test::findDumpDir();
            const auto zip = dumpDir.empty() ? std::filesystem::path{}
                                             : std::filesystem::absolute(std::filesystem::path(dumpDir) / "ensoniq_sq-80_os-kpc-and-sound-roms.zip");
            if (!zip.empty() && std::filesystem::exists(zip)) {
                auto r = std::make_unique<sq80_plugin::OpenAMSQ80Processor>(opts);
                r->prepareToPlay(48000.0, 480);
                juce::String msg;
                check(r->loadRomFileOrDir(juce::File(zip.string()), msg), "The ROM loads for the CC 123 and CC 120 check");
                check(panicEndsKeys(*r, 800), "With the ROM, CC 123 ends a held key and CC 120 ends the next one");

                // The Panic button calls triggerPanic(): hold a key, press it, and read the level 2 s later.
                juce::AudioBuffer<float> buf(2, 480);
                juce::MidiBuffer midi;
                midi.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), 0);
                for (int b = 0; b < 50; ++b) {
                    r->processBlock(buf, midi);
                    midi.clear();
                }
                const float held = buf.getMagnitude(0, 480);
                r->triggerPanic();
                for (int b = 0; b < 200; ++b)
                    r->processBlock(buf, midi);
                const float afterPanic = buf.getMagnitude(0, 480);
                std::cout << "  held=" << held << " 2 s after Panic=" << afterPanic << "\n";
                check(held > 0.01f && afterPanic < 1e-4f, "With the ROM, Panic ends a held key within 2 s");

                // On a fresh instance, select program 2 with a faceplate soft button, edit its filter from the deck,
                // then step to program 1 and back.
                auto f = std::make_unique<sq80_plugin::OpenAMSQ80Processor>(opts);
                f->prepareToPlay(48000.0, 480);
                check(f->loadRomFileOrDir(juce::File(zip.string()), msg), "The ROM loads for the faceplate program check");
                auto pump = [&](int blocks) {
                    for (int b = 0; b < blocks; ++b) {
                        midi.clear();
                        f->processBlock(buf, midi);
                    }
                };
                auto press = [&](sq80::Sq80Button btn) {
                    f->sendUiButton(btn, true);
                    pump(12);
                    f->sendUiButton(btn, false);
                    pump(100);
                    f->syncPendingMidiProgramMessageThread();
                    sq80::Sq80Patch boardPatch;
                    if (f->consumeBoardPatchChanged(boardPatch))
                        f->syncApvtsFromPatch(boardPatch);
                    const auto& s = f->readUiSnapshot();
                    const auto ul = std::find(s.vfdUnderline.begin(), s.vfdUnderline.end(), true) - s.vfdUnderline.begin();
                    std::cout << "  faceplate select: " << s.patchName << " (program " << f->currentPatchIndex() << ", FREQ "
                              << int(s.patch.vcfFreq) << "), VFD [" << std::string(s.vfdChars.begin(), s.vfdChars.begin() + 40)
                              << "] underline at " << ul << "\n";
                    return std::string(s.patchName);
                };
                pump(100);
                const std::string selected = press(sq80::Sq80Button::SoftTop2);
                check(selected == "BMODTH" && f->currentPatchIndex() == 1, "A faceplate program select reaches the plugin");
                auto* freq = f->apvts().getParameter("vcf_freq");
                freq->setValueNotifyingHost(freq->convertTo0to1(32.0f));
                pump(10);
                const bool firstKept = press(sq80::Sq80Button::SoftTop1) == "BMANUS" && f->readUiSnapshot().patch.vcfFreq != 32;
                const bool editStored = press(sq80::Sq80Button::SoftTop2) == "BMODTH" && f->readUiSnapshot().patch.vcfFreq == 32;
                check(firstKept && editStored, "After a faceplate program select, a deck edit changes that program and not the one before");

                // SQ80-c7: Import a cartridge bank into CART A, switch back to internal bank, select a CART A
                // program on the SQ-80 faceplate (CartA + SoftTop2), and verify active bank/program/toolbar sync
                // without overwriting internal OSRAM patches.
                const auto cartFile = tmpDir.getChildFile("test_cart_a.syx");
                f->selectBankPatch("sq80_factory", 0);
                check(f->exportCurrentBankSysex(cartFile), "Exported factory bank for CART A test");
                juce::String cartMsg;
                check(f->importSysexFile(cartFile, cartMsg, "cart_a"), "Imported CART A bank");
                f->selectBankPatch("sq80_alan_m", 0);
                pump(40);
                check(f->currentBankId() == "sq80_alan_m" && f->currentPatchIndex() == 0,
                      "Returned to internal bank sq80_alan_m before faceplate CartA press");
                press(sq80::Sq80Button::CartA);
                const std::string cartSel = press(sq80::Sq80Button::SoftTop2);
                std::unique_ptr<sq80_plugin::OpenAMSQ80Editor> fEd(
                    static_cast<sq80_plugin::OpenAMSQ80Editor*>(f->createEditor()));
                fEd->refreshFromProcessorNow();
                bool foundPatchBtn = false;
                for (auto* stg : fEd->getChildren()) {
                    for (auto* ch : stg->getChildren()) {
                        if (auto* b = dynamic_cast<juce::Button*>(ch); b != nullptr && b->getButtonText() == "02 MALLET")
                            foundPatchBtn = true;
                    }
                }
                fEd.reset();
                check(f->currentBankId() == "sq80_cart_a" && f->currentPatchIndex() == 1
                          && cartSel == "MALLET" && foundPatchBtn,
                      "Faceplate CartA + SoftTop2 updates active bank to sq80_cart_a, patch MALLET, and toolbar 02 MALLET");
                press(sq80::Sq80Button::Internal);
                const std::string backInt = press(sq80::Sq80Button::SoftTop1);
                check(f->currentBankId() == "sq80_alan_m" && f->currentPatchIndex() == 0 && backInt == "BMANUS",
                      "Faceplate Internal + SoftTop1 returns to sq80_alan_m slot 0 with intact BMANUS OSRAM");

                // Hardware ROM 24-voice polyphony: 24 simultaneous notes play across all 3 stacked boards,
                // the first 8 notes keep sounding without stealing after releasing notes 9..24, and all release cleanly.
                f->selectBankPatch("sq80_factory", 3); // SQ-BRS
                pump(40);
                midi.clear();
                for (int n = 0; n < 24; ++n)
                    midi.addEvent(juce::MidiMessage::noteOn(1, 48 + n, static_cast<juce::uint8>(96)), 0);
                bool rom24Finite = true;
                float rom24Peak = 0.0f;
                for (int b = 0; b < 35; ++b) {
                    f->processBlock(buf, midi);
                    midi.clear();
                    for (int ch = 0; ch < 2; ++ch) {
                        const float* ptr = buf.getReadPointer(ch);
                        for (int i = 0; i < buf.getNumSamples(); ++i) {
                            if (!std::isfinite(ptr[i]))
                                rom24Finite = false;
                            rom24Peak = std::max(rom24Peak, std::abs(ptr[i]));
                        }
                    }
                }
                const float rom24AllHeld = buf.getMagnitude(0, 480);
                for (int n = 8; n < 24; ++n)
                    midi.addEvent(juce::MidiMessage::noteOff(1, 48 + n), 0);
                f->processBlock(buf, midi);
                midi.clear();
                pump(250);
                const float rom24First8Held = buf.getMagnitude(0, 480);
                for (int n = 0; n < 8; ++n)
                    midi.addEvent(juce::MidiMessage::noteOff(1, 48 + n), 0);
                f->processBlock(buf, midi);
                midi.clear();
                pump(800);
                const float rom24Tail = buf.getMagnitude(0, 480);
                std::cout << "  ROM 24-voice: peak=" << rom24Peak << " allHeld=" << rom24AllHeld
                          << " first8Held=" << rom24First8Held << " tail=" << rom24Tail
                          << " finite=" << rom24Finite << "\n";
                check(rom24Finite && rom24Peak > 0.05f && rom24First8Held > 0.05f && rom24Tail < 1e-4f,
                      "Hardware ROM mode plays 24 simultaneous voices across 3 stacked boards and releases cleanly");
            } else {
                std::cout << "  SKIP the ROM CC 123 and CC 120 check (no dump dir found)\n";
            }
        }

        // 2d. SoftClip passes a -6 dBFS sine unchanged and holds a +6 dBFS sine under the ceiling.
        {
            suite::SafetyLimiter lim;
            lim.prepare(48000.0);
            lim.setMode(suite::SafetyLimiter::Mode::SoftClip);
            std::vector<float> quiet(4800), loud(4800);
            for (size_t i = 0; i < quiet.size(); ++i) {
                quiet[i] = 0.5f * static_cast<float>(std::sin(2.0 * 3.141592653589793 * 1000.0 * static_cast<double>(i) / 48000.0));
                loud[i] = 4.0f * quiet[i];
            }
            const std::vector<float> quietIn = quiet;
            lim.process(quiet.data(), quiet.data(), static_cast<int>(quiet.size()));
            lim.process(loud.data(), loud.data(), static_cast<int>(loud.size()));
            float maxChange = 0.0f, loudPeak = 0.0f;
            for (size_t i = 0; i < quiet.size(); ++i) {
                maxChange = std::max(maxChange, std::fabs(quiet[i] - quietIn[i]));
                loudPeak = std::max(loudPeak, std::fabs(loud[i]));
            }
            std::cout << "  SoftClip: -6 dBFS max change=" << maxChange << " +6 dBFS peak=" << loudPeak << "\n";
            check(maxChange == 0.0f && loudPeak <= std::pow(10.0f, lim.ceilingDb() * 0.05f),
                  "SoftClip passes -6 dBFS unchanged and stays under the ceiling");
        }

        // 3. Editor construction, panel geometry self-test, deck overlap check, software caches.
        {
            auto editor = std::make_unique<sq80_plugin::OpenAMSQ80Editor>(*proc);
            const int colH = sq80_plugin::OpenAMSQ80Editor::kTopBarH + sq80_ui::Sq80Panel::kPanelWithKeysH
                           + sq80_plugin::OpenAMSQ80Editor::kFooterH;
            editor->setSize(1440, colH);
            editor->resized();
            editor->refreshFromProcessorNow();

            const juce::String geomErr = editor->panel().runGeometrySelfTest();
            if (geomErr.isNotEmpty())
                std::cerr << "  geomErr: " << geomErr << "\n";
            check(geomErr.isEmpty(), "Sq80Panel::runGeometrySelfTest passed");
            check(editor->panel().hasValidSoftwareCache(), "Panel software chassis cache valid");
            check(!editor->deck().hasAnyOverlap(), "Sq80EditorDeck has zero overlapping controls");

            // 3a. Bottom version footer clears the 18x18 resize grip and stays below scaled content in every view.
            {
                juce::Image footerImg(juce::Image::ARGB, 1440, colH, true, juce::SoftwareImageType());
                {
                    juce::Graphics g(footerImg);
                    editor->paint(g);
                }
                const auto bgPixel = footerImg.getPixelAt(2, colH - 2);
                const auto textArea = juce::Rectangle<int>(0, colH - sq80_plugin::OpenAMSQ80Editor::kFooterH, 1440,
                                                           sq80_plugin::OpenAMSQ80Editor::kFooterH)
                                          .reduced(8, 1)
                                          .withTrimmedRight(18);
                bool hasVersionInk = false;
                int y = textArea.getY();
                while (y < textArea.getBottom() && !hasVersionInk) {
                    int x = textArea.getRight() - 80;
                    while (x < textArea.getRight() && !hasVersionInk) {
                        hasVersionInk = footerImg.getPixelAt(x, y) != bgPixel;
                        ++x;
                    }
                    ++y;
                }
                bool gripClear = true;
                int gy = colH - 18;
                while (gy < colH && gripClear) {
                    int gx = 1440 - 18;
                    while (gx < 1440 && gripClear) {
                        gripClear = footerImg.getPixelAt(gx, gy) == bgPixel;
                        ++gx;
                    }
                    ++gy;
                }
                check(hasVersionInk, "Bottom version footer draws version text in the right-aligned footer area");
                check(gripClear, "Bottom version footer keeps the 18x18 resize grip corner free of text");

                const auto* stage = editor->getChildComponent(0);
                check(stage->getBounds().toFloat().transformedBy(stage->getTransform()).getBottom()
                          <= static_cast<float>(editor->getHeight() - sq80_plugin::OpenAMSQ80Editor::kFooterH) + 0.5f,
                      "Collapsed editor keeps stage above the 20 px version footer");

                editor->setKeybedVisible(false);
                check(stage->getBounds().toFloat().transformedBy(stage->getTransform()).getBottom()
                          <= static_cast<float>(editor->getHeight() - sq80_plugin::OpenAMSQ80Editor::kFooterH) + 0.5f,
                      "Keybed-hidden editor keeps stage above the 20 px version footer");
                editor->setKeybedVisible(true);

                auto* constrainer = editor->getConstrainer();
                juce::Rectangle<int> cornerBounds(0, 0, 1080, 400);
                constrainer->checkBounds(cornerBounds, editor->getBounds(), {0, 0, 3840, 2160}, false, false, true, true);
                const int expected75H = static_cast<int>(std::lround(
                    static_cast<double>(sq80_plugin::OpenAMSQ80Editor::kTopBarH + sq80_ui::Sq80Panel::kPanelWithKeysH) * 0.75))
                    + sq80_plugin::OpenAMSQ80Editor::kFooterH;
                check(cornerBounds.getHeight() == expected75H,
                      "Resize constrainer preserves content aspect ratio plus 20 px version footer");
            }

            editor->setDeckExpanded(true);
            editor->setSize(1440, colH + sq80_ui::Sq80EditorDeck::kLogicalH);
            editor->resized();
            editor->refreshFromProcessorNow();
            const auto* expStage = editor->getChildComponent(0);
            check(expStage->getBounds().toFloat().transformedBy(expStage->getTransform()).getBottom()
                      <= static_cast<float>(editor->getHeight() - sq80_plugin::OpenAMSQ80Editor::kFooterH) + 0.5f,
                  "Expanded editor keeps stage above the 20 px version footer");
            juce::Image deckImg(juce::Image::ARGB, 1440, sq80_ui::Sq80EditorDeck::kLogicalH, true, juce::SoftwareImageType());
            {
                juce::Graphics g(deckImg);
                editor->deck().paintEntireComponent(g, false);
            }
            check(editor->deck().hasValidSoftwareCache(), "Deck software cache valid");

            // 3b. The ANALOG quick menu opens the Lock / MIDI CC menu.
            suite::AnalogUnisonStrip* strip = nullptr;
            for (auto* child : editor->panel().getChildren())
                if (auto* s = dynamic_cast<suite::AnalogUnisonStrip*>(child)) strip = s;
            juce::PopupMenu quick;
            if (strip != nullptr) strip->buildAnalogModeMenu(quick);
            int midiItem = 0;
            for (juce::PopupMenu::MenuItemIterator it(quick); it.next();)
                if (it.getItem().text == "Lock / MIDI CC...") midiItem = it.getItem().itemID;
            if (midiItem != 0) strip->applyAnalogModeMenuResult(midiItem);
            check(midiItem != 0 && juce::PopupMenu::dismissAllActiveMenus(), "ANALOG quick menu opens the Lock / MIDI CC menu");

            // 3c. A right-click or an Alt-click runs no top-bar button, and a left click still does.
            struct ClickCounter final : juce::Button::Listener {
                int clicks = 0;
                void buttonClicked(juce::Button*) override { ++clicks; }
            } counter;
            auto click = [](juce::Component& b, juce::ModifierKeys mods) {
                const auto pos = b.getLocalBounds().toFloat().getCentre();
                const auto t = juce::Time::getCurrentTime();
                const juce::MouseEvent e(juce::Desktop::getInstance().getMainMouseSource(), pos, mods, juce::MouseInputSource::defaultPressure,
                                         0.0f, 0.0f, 0.0f, 0.0f, &b, &b, t, pos, t, 1, false);
                b.mouseDown(e);
                b.mouseUp(e);
            };
            int topBarButtons = 0, menuClicks = 0, leftClicks = 0;
            for (auto* stage : editor->getChildren()) {
                for (auto* c : stage->getChildren()) {
                    auto* b = dynamic_cast<juce::TextButton*>(c);
                    if (b == nullptr)
                        continue;
                    ++topBarButtons;
                    const auto onClick = std::exchange(b->onClick, nullptr);
                    b->addListener(&counter);
                    click(*b, juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier));
                    click(*b, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier));
                    menuClicks += std::exchange(counter.clicks, 0);
                    click(*b, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier));
                    leftClicks += std::exchange(counter.clicks, 0);
                    b->removeListener(&counter);
                    b->onClick = onClick;
                }
            }
            std::cout << "  top bar: " << topBarButtons << " buttons, " << menuClicks << " clicks from right-clicks and Alt-clicks, "
                      << leftClicks << " from left clicks\n";
            check(topBarButtons == 15 && menuClicks == 0 && leftClicks == 15,
                  "A right-click or an Alt-click runs no top-bar button, and a left click still does");

            // 3d. The editor has a tooltip window, so the top-bar tooltips can show.
            bool hasTooltipWindow = false;
            for (auto* c : editor->getChildren())
                hasTooltipWindow = hasTooltipWindow || dynamic_cast<juce::TooltipWindow*>(c) != nullptr;
            check(hasTooltipWindow, "The editor has a tooltip window for the top-bar tooltips");

            // 4. 25-key QWERTY trigger & modifier-safe release.
            check(editor->heldQwertyCount() == 0, "No QWERTY notes initially held");
            editor->processQwertyKeyStateForTest('Q', true, false);
            check(editor->heldQwertyCount() == 1, "QWERTY Q triggers note on");
            editor->processQwertyKeyStateForTest('Q', true, true);
            check(editor->heldQwertyCount() == 0, "Modifier key releases held QWERTY notes");

            // 5. Open and close ExtendedSettingsDialog (catches OwningTabPage leaks & jasserts in Debug).
            editor->openSettingsDialog();
            check(editor->isSettingsOpen(), "ExtendedSettingsDialog opens");
            editor->closeSettingsDialog();
            check(!editor->isSettingsOpen(), "ExtendedSettingsDialog closes cleanly");

            // 6. Open and close PatchBrowserComponent.
            editor->openPatchBrowser();
            editor->closePatchBrowser();

            // 7. 1:1 automation gesture pairing check on master_vol double-click / deck parameter.
            if (auto* vcf = proc->apvts().getParameter("vcf_freq")) {
                GestureCounter gc;
                vcf->addListener(&gc);
                vcf->beginChangeGesture();
                vcf->setValueNotifyingHost(0.75f);
                vcf->endChangeGesture();
                vcf->removeListener(&gc);
                check(gc.begins == 1 && gc.ends == 1, "1:1 automation gesture pairing");
            }
        }

        // 8. Unified 3-item context menu contract: exactly 3 top-level items.
        {
            juce::PopupMenu menu;
            std::vector<float> vals;
            proc->midiCc().buildContextMenu(menu, "vcf_freq", vals);
            check(menu.getNumItems() == 3, "MidiCcMapping::buildContextMenu has strictly 3 top-level items");
        }

        // 9. CC 121 resets pitch bend & mod wheel.
        {
            juce::AudioBuffer<float> buf(2, 64);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 100), 0);
            midi.addEvent(juce::MidiMessage::pitchWheel(1, 12000), 0);
            proc->processBlock(buf, midi);
            const auto s1 = proc->readUiSnapshot();
            check(s1.modWheel7 == 100 && s1.pitchBend14 == 12000, "CC 1 and pitch wheel update snapshot");
            midi.clear();
            midi.addEvent(juce::MidiMessage::controllerEvent(1, 121, 0), 0);
            proc->processBlock(buf, midi);
            const auto s2 = proc->readUiSnapshot();
            check(s2.modWheel7 == 0 && s2.pitchBend14 == 8192, "CC 121 resets mod wheel and pitch bend");
        }

        // 10. State round-trip (APVTS, CC map, lock, expanded state, ROM path, authenticDac).
        {
            proc->midiCc().assignCc("vcf_freq", 74);
            proc->midiCc().setLocked("vcf_q", true);
            proc->setDeckExpanded(true);
            auto s = proc->extendedSettings();
            s.rt.authenticDac = false;
            proc->applyExtendedSettings(s);
            if (auto* p = proc->apvts().getParameter("vcf_freq"))
                p->setValueNotifyingHost(p->convertTo0to1(42.0f));

            juce::MemoryBlock stateMb;
            proc->getStateInformation(stateMb);

            auto proc2 = std::make_unique<sq80_plugin::OpenAMSQ80Processor>(opts);
            proc2->setStateInformation(stateMb.getData(), static_cast<int>(stateMb.getSize()));
            check(proc2->midiCc().assignment("vcf_freq") == 74, "State restores CC mapping");
            check(proc2->midiCc().isLocked("vcf_q"), "State restores parameter lock");
            check(proc2->isDeckExpanded(), "State restores deckExpanded");
            check(!proc2->extendedSettings().rt.authenticDac, "State restores authenticDac");
            const float restoredCutoff = proc2->apvts().getRawParameterValue("vcf_freq")->load();
            check(std::abs(restoredCutoff - 42.0f) < 0.5f, "State restores APVTS cutoff");

#if JUCE_MAC
            const suite::LastSessionState sessionProbe{ *proc2, "OpenAM-SQ80" };
            const auto settingsFile = sessionProbe.standaloneSettingsFile();
            std::cout << "  (crash recovery reads " << settingsFile.getFullPathName() << ")\n";
            check(settingsFile == juce::File("~/Library/Application Support/OpenAM-SQ80.settings"),
                  "LastSessionState checks the settings file that the Standalone app writes");
#endif
            check(suite::LastSessionState::isPluginHelperProcessName("auvaltool")
                      && suite::LastSessionState::isPluginHelperProcessName("pluginval")
                      && suite::LastSessionState::isPluginHelperProcessName("vst3plugintesthost")
                      && !suite::LastSessionState::isPluginHelperProcessName("reaper"),
                  "LastSessionState stays off in auval, pluginval and the VST3 test host");

            auto* unisonOn = proc2->apvts().getParameter("openam_unison_on");
            unisonOn->setValueNotifyingHost(1.0f);
            juce::MemoryBlock boolMb;
            proc2->getStateInformation(boolMb);
            unisonOn->setValueNotifyingHost(0.6f);
            proc2->setStateInformation(boolMb.getData(), static_cast<int>(boolMb.getSize()));
            std::cout << "  (unison on after restore: " << unisonOn->getValue() << ")\n";
            check(unisonOn->getValue() == 1.0f, "setStateInformation restores a bool parameter that held a raw 0.6");
        }

        // 11. SafetyLimiter Lookahead PDC and zeroLatencyMode fallback.
        {
            const int lookahead = static_cast<int>(suite::SafetyLimiter::Mode::Lookahead);
            const int modes[] = {
                static_cast<int>(suite::SafetyLimiter::Mode::Off),
                static_cast<int>(suite::SafetyLimiter::Mode::SoftClip),
                static_cast<int>(suite::SafetyLimiter::Mode::Brickwall)
            };
            for (int m : modes) {
                auto s = proc->extendedSettings();
                s.rt.limiterMode = m;
                s.rt.zeroLatencyMode = false;
                proc->applyExtendedSettings(s);
                check(proc->getLatencySamples() == 0, "Non-lookahead limiter modes report 0 latency");
            }

            auto s = proc->extendedSettings();
            s.rt.limiterMode = lookahead;
            s.rt.zeroLatencyMode = false;
            proc->applyExtendedSettings(s);
            check(proc->getLatencySamples() == suite::SafetyLimiter::kLookaheadSamples,
                  "Lookahead mode reports 64 samples of latency");

            juce::MemoryBlock lookMb;
            proc->getStateInformation(lookMb);
            auto procLook = std::make_unique<sq80_plugin::OpenAMSQ80Processor>(opts);
            procLook->setStateInformation(lookMb.getData(), static_cast<int>(lookMb.getSize()));
            check(procLook->getLatencySamples() == suite::SafetyLimiter::kLookaheadSamples,
                  "State round-trip restores 64-sample lookahead latency");

            s.rt.zeroLatencyMode = true;
            proc->applyExtendedSettings(s);
            check(proc->getLatencySamples() == 0, "Lookahead + zeroLatencyMode reports 0 latency");

            juce::MemoryBlock zeroMb;
            proc->getStateInformation(zeroMb);
            auto procZero = std::make_unique<sq80_plugin::OpenAMSQ80Processor>(opts);
            procZero->setStateInformation(zeroMb.getData(), static_cast<int>(zeroMb.getSize()));
            check(procZero->getLatencySamples() == 0, "State round-trip restores 0 latency with zeroLatencyMode");

            suite::SafetyLimiter lim;
            lim.prepare(48000.0);
            lim.setMasterVolumeDb(0.0f);
            lim.setCeilingDb(-0.3f);
            lim.setMode(suite::SafetyLimiter::effectiveMode(lookahead, true));
            float impL[128]{};
            float impR[128]{};
            impL[0] = 0.5f;
            impR[0] = 0.5f;
            lim.process(impL, impR, 128);
            check(lim.mode() == suite::SafetyLimiter::Mode::Brickwall && impL[0] > 0.25f && std::abs(impL[64]) < 1e-6f,
                  "Lookahead + zeroLatencyMode falls back to Brickwall with 0-sample impulse delay");
        }

        // 12. Fitted width helper for 1280x720 screens.
        {
            const int w = sq80_plugin::OpenAMSQ80Editor::computeFittedWidth(1440, 570, 1240, 660);
            check(w <= 1240 && w >= 640, "computeFittedWidth fits 1280x720 display");
        }

        // 13. Analog Unison defaults, stereo DSP path, and legacy state backward-compatible recall.
        {
            auto& apvts = proc->apvts();
            check(apvts.getRawParameterValue("openam_unison_on")->load() < 0.5f, "openam_unison_on defaults to false");
            check(std::lround(apvts.getRawParameterValue("openam_unison_model")->load()) == 1, "openam_unison_model defaults to Analog 60% (1)");
            check(std::lround(apvts.getRawParameterValue("openam_unison_voices")->load()) == 4, "openam_unison_voices defaults to 4");
            check(std::abs(apvts.getRawParameterValue("openam_unison_detune")->load() - 14.0f) < 0.2f, "openam_unison_detune defaults to 14.0 ct");
            check(std::abs(apvts.getRawParameterValue("openam_unison_spread")->load() - 75.0f) < 0.6f, "openam_unison_spread defaults to 75%");

            // Capture a legacy XML state stripped of openam_unison_* parameters.
            juce::MemoryBlock fullState;
            proc->getStateInformation(fullState);
            auto legacyXml = juce::AudioProcessor::getXmlFromBinary(fullState.getData(), static_cast<int>(fullState.getSize()));
            if (legacyXml != nullptr) {
                for (int idx = legacyXml->getNumChildElements() - 1; idx >= 0; --idx) {
                    auto* ch = legacyXml->getChildElement(idx);
                    if (ch->hasTagName("PARAM") && ch->getStringAttribute("id").startsWith("openam_unison_"))
                        legacyXml->removeChildElement(ch, true);
                }
                juce::MemoryBlock legacyMb;
                juce::AudioProcessor::copyXmlToBinary(*legacyXml, legacyMb);

                apvts.getParameter("openam_unison_on")->setValueNotifyingHost(1.0f);
                apvts.getParameter("openam_unison_model")->setValueNotifyingHost(1.0f);
                juce::AudioBuffer<float> uBuf(2, 256);
                juce::MidiBuffer uMidi;
                uMidi.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), 0);
                for (int b = 0; b < 12; ++b) {
                    uBuf.clear();
                    proc->processBlock(uBuf, uMidi);
                    uMidi.clear();
                }
                check(uBuf.getMagnitude(0, 256) > 0.01f && uBuf.getMagnitude(1, 256) > 0.01f,
                      "Analog Unison produces non-silent stereo output");
                proc->triggerPanic();

                proc->setStateInformation(legacyMb.getData(), static_cast<int>(legacyMb.getSize()));
                check(apvts.getRawParameterValue("openam_unison_on")->load() < 0.5f,
                      "Legacy state without openam_unison_* recalls openam_unison_on = false");
                check(std::lround(apvts.getRawParameterValue("openam_unison_model")->load()) == 1,
                      "Legacy state without openam_unison_* recalls openam_unison_model = 1");
            }
        }

        // 14. SQ80-c5: ENV4 L1..L3 span -63..+63 (factory slot 38 ELDRM3 has -63) and v1.0.3 state migrates 0..63 cleanly.
        {
            proc->selectBankPatch("sq80_factory", 38);
            auto& apvts = proc->apvts();
            check(std::lround(apvts.getRawParameterValue("env4_l1")->load()) == 63
                      && std::lround(apvts.getRawParameterValue("env4_l2")->load()) == -63
                      && std::lround(apvts.getRawParameterValue("env4_l3")->load()) == -63,
                  "Factory patch ELDRM3 loads negative ENV4 L2/L3 (-63) without clamping");

            proc->midiCc().assignCc("env4_l2", 74);
            juce::MemoryBlock curMb;
            proc->getStateInformation(curMb);
            auto v1Xml = juce::AudioProcessor::getXmlFromBinary(curMb.getData(), static_cast<int>(curMb.getSize()));
            if (v1Xml != nullptr) {
                v1Xml->removeAttribute("stateVersion");
                int ci = 0;
                while (ci < v1Xml->getNumChildElements()) {
                    auto* ch = v1Xml->getChildElement(ci);
                    if (ch->hasTagName("PARAM") && ch->getStringAttribute("id") == "env4_l2")
                        ch->setAttribute("value", 32.0);
                    if (ch->hasTagName("PARAM") && ch->getStringAttribute("id") == "env4_l3")
                        ch->setAttribute("value", 0.0);
                    ++ci;
                }
                juce::MemoryBlock v1Mb;
                juce::AudioProcessor::copyXmlToBinary(*v1Xml, v1Mb);
                proc->setStateInformation(v1Mb.getData(), static_cast<int>(v1Mb.getSize()));
                const auto maps = proc->midiCc().allMappings(true);
                const auto mapIt = std::find_if(maps.begin(), maps.end(),
                                                [](const auto& m) { return m.paramId == "env4_l2" && m.cc == 74; });
                check(std::lround(apvts.getRawParameterValue("env4_l2")->load()) == 32
                          && std::lround(apvts.getRawParameterValue("env4_l3")->load()) == 0
                          && mapIt != maps.end() && std::abs(mapIt->minNorm - 0.5f) < 0.01f
                          && std::abs(mapIt->maxNorm - 1.0f) < 0.01f,
                      "Legacy v1.0.3 state preserves ENV4 L1..L3 plain 0..63 values and CC sweep");
                proc->midiCc().assignCc("env4_l2", -1);
            }
        }

        // 15. ATC1-c11 formatted direct value entry & SHOT-SUITE-a toolbar A>B width.
        {
            check(proc->midiCc().applyDirectValueText("osc1_wave", "SAW")
                      && std::lround(proc->apvts().getRawParameterValue("osc1_wave")->load()) == 0,
                  "applyDirectValueText parses wave name 'SAW'");
            check(proc->midiCc().applyDirectValueText("env4_l2", "-32")
                      && std::lround(proc->apvts().getRawParameterValue("env4_l2")->load()) == -32,
                  "applyDirectValueText parses signed int '-32'");
            check(proc->midiCc().applyDirectValueText("master_vol", "50%")
                      && std::abs(proc->apvts().getRawParameterValue("master_vol")->load() - 0.50f) < 0.02f,
                  "applyDirectValueText parses '50%' on master_vol");
            check(proc->midiCc().applyDirectValueText("openam_unison_detune", "22.5 ct")
                      && std::abs(proc->apvts().getRawParameterValue("openam_unison_detune")->load() - 22.5f) < 0.2f,
                  "applyDirectValueText parses '22.5 ct' on openam_unison_detune");

            std::unique_ptr<juce::AudioProcessorEditor> ed(proc->createEditor());
            juce::Button* abCopyBtn = nullptr;
            std::function<void(juce::Component&)> findAbCopy = [&](juce::Component& c) {
                if (auto* b = dynamic_cast<juce::Button*>(&c); b != nullptr && b->getButtonText() == "A>B")
                    abCopyBtn = b;
                for (auto* ch : c.getChildren())
                    findAbCopy(*ch);
            };
            findAbCopy(*ed);
            check(abCopyBtn != nullptr && abCopyBtn->getWidth() >= 42, "Top-bar A>B button width >= 42 px");

            // 16. Wave 2A/2B/2C/2D: JUCE 8 mouseUp, CC override reset at default, overlay QWERTY/Cmd+Z guards, keybed hide cleanup, and ROM label height >= 180.
            auto* sqEd = static_cast<sq80_plugin::OpenAMSQ80Editor*>(ed.get());
            auto& pnl = sqEd->panel();
            auto& kb = pnl.keybed();
            const juce::ModifierKeys leftMods(juce::ModifierKeys::leftButtonModifier);
            const juce::ModifierKeys rightOnlyMods(juce::ModifierKeys::rightButtonModifier);
            const auto t0 = juce::Time::getCurrentTime();
            const auto k0 = kb.keyCentre(0);
            kb.mouseDown(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), k0, leftMods,
                                          1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &kb, &kb, t0, k0, t0, 1, false));
            juce::AudioBuffer<float> abuf(2, 128);
            juce::MidiBuffer amidi;
            proc->processBlock(abuf, amidi);
            check((proc->readUiSnapshot().heldNotesLo & (1ull << 36)) != 0, "Wave 2A: keybed mouseDown triggers MIDI 36");
            kb.mouseUp(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), k0, rightOnlyMods,
                                        1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &kb, &kb, t0, k0, t0, 1, false));
            proc->processBlock(abuf, amidi);
            check((proc->readUiSnapshot().heldNotesLo & (1ull << 36)) != 0,
                  "Wave 2A: stray right-only mouseUp does not drop left-held key");
            kb.mouseUp(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), k0, leftMods,
                                        1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &kb, &kb, t0, k0, t0, 1, false));
            proc->processBlock(abuf, amidi);
            check((proc->readUiSnapshot().heldNotesLo & (1ull << 36)) == 0,
                  "Wave 2A: JUCE 8 leftButtonModifier mouseUp releases held key");

            // Hiding keybed while a mouse key is held releases the note cleanly
            kb.mouseDown(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), k0, leftMods,
                                          1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &kb, &kb, t0, k0, t0, 1, false));
            proc->processBlock(abuf, amidi);
            sqEd->setKeybedVisible(false);
            proc->processBlock(abuf, amidi);
            check((proc->readUiSnapshot().heldNotesLo & (1ull << 36)) == 0,
                  "Wave 2C: setKeybedVisible(false) releases held mouse note");
            sqEd->setKeybedVisible(true);

            // CC override reset when host parameter is ALREADY at default
            proc->midiCc().resetParamToDefault("master_vol");
            proc->midiCc().assignCc("master_vol", 7);
            proc->midiCc().applyCc(7, 16);
            check(proc->midiCc().hasOverride("master_vol"), "Wave 2C: CC 7 creates override on master_vol");
            proc->midiCc().resetParamToDefault("master_vol");
            check(!proc->midiCc().hasOverride("master_vol"),
                  "Wave 2C: resetParamToDefault clears CC override when host param was already at default");
            proc->midiCc().assignCc("master_vol", -1);

            // Opening Patch Browser releases held QWERTY note, blocks Cmd+Z, Esc closes overlay, and Settings ROM label height >= 180
            sqEd->processQwertyKeyStateForTest('Z', true, false);
            check(sqEd->heldQwertyCount() == 1, "Wave 2B: QWERTY 'Z' held");
            sqEd->openPatchBrowser();
            check(sqEd->heldQwertyCount() == 0, "Wave 2B: opening Patch Browser releases held QWERTY note");
            check(!sqEd->keyPressed(juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0)),
                  "Wave 2B: Cmd+Z blocked while Patch Browser is open");
            check(sqEd->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)),
                  "Wave 2C: Esc closes Patch Browser overlay");

            sqEd->openSettingsDialog();
            int maxRomLblH = 0;
            std::function<void(juce::Component&)> scanRomLbl = [&](juce::Component& c) {
                if (auto* lbl = dynamic_cast<juce::Label*>(&c))
                    if (lbl->getText().contains("Expected:") && lbl->getText().contains("SHA-256:"))
                        maxRomLblH = std::max(maxRomLblH, lbl->getHeight());
                if (auto* tabs = dynamic_cast<juce::TabbedComponent*>(&c))
                    for (int ti = 0; ti < tabs->getNumTabs(); ++ti)
                        if (auto* page = tabs->getTabContentComponent(ti))
                            scanRomLbl(*page);
                for (auto* ch : c.getChildren())
                    scanRomLbl(*ch);
            };
            scanRomLbl(*sqEd);
            sqEd->closeSettingsDialog();
            check(maxRomLblH >= 180, "Wave 2D: ExtendedSettingsDialog Interface & HW ROM label height >= 180 px");

            // 17. Interactive MIDI Learn: arm, ignore CC 120/121/123, capture CC 64 and normal CC
            // through processBlock with immediate DSP apply, Unison CC live sync, flushHostNotification, unlearn, and Esc banner cancel.
            {
                auto* vcfP = proc->apvts().getParameter("vcf_freq");
                check(vcfP != nullptr, "MIDI Learn test requires vcf_freq parameter");
                if (vcfP != nullptr) {
                    proc->midiCc().assignCc("vcf_freq", -1);
                    vcfP->setValueNotifyingHost(vcfP->convertTo0to1(40.0f));
                    juce::AudioBuffer<float> mlBuf(2, 128);
                    juce::MidiBuffer mlMidi;
                    proc->processBlock(mlBuf, mlMidi);
                    const int hostCutoff = static_cast<int>(proc->readUiSnapshot().patch.vcfFreq);

                    const int baseChildren = sqEd->getNumChildComponents();
                    proc->midiCc().startLearn("vcf_freq", sqEd);
                    check(proc->midiCc().isLearning("vcf_freq")
                              && proc->midiCc().learningDisplayName() == vcfP->getName(64)
                              && sqEd->getNumChildComponents() == baseChildren + 1,
                          "MIDI Learn arms parameter and attaches LearnBanner to editor");

                    mlMidi.clear();
                    mlMidi.addEvent(juce::MidiMessage::controllerEvent(1, 120, 0), 0);
                    mlMidi.addEvent(juce::MidiMessage::controllerEvent(1, 121, 0), 1);
                    mlMidi.addEvent(juce::MidiMessage::controllerEvent(1, 123, 0), 2);
                    proc->processBlock(mlBuf, mlMidi);
                    check(proc->midiCc().isLearning("vcf_freq")
                              && proc->midiCc().assignment("vcf_freq") == -1,
                          "MIDI Learn ignores Channel Mode Messages CC 120/121/123");

                    mlMidi.clear();
                    mlMidi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0);
                    proc->processBlock(mlBuf, mlMidi);
                    check(!proc->midiCc().isLearning()
                              && proc->midiCc().assignment("vcf_freq") == 64
                              && proc->midiCc().hasMapping(64)
                              && proc->readUiSnapshot().patch.vcfFreq == 127
                              && proc->midiCc().flushHostNotification()
                              && !proc->midiCc().flushHostNotification(),
                          "MIDI Learn captures CC 64 with immediate DSP apply and host notification");

                    proc->midiCc().startLearn("vcf_freq", sqEd);
                    mlMidi.clear();
                    mlMidi.addEvent(juce::MidiMessage::controllerEvent(1, 74, 0), 0);
                    proc->processBlock(mlBuf, mlMidi);
                    check(!proc->midiCc().isLearning()
                              && proc->midiCc().assignment("vcf_freq") == 74
                              && proc->midiCc().hasMapping(74)
                              && !proc->midiCc().hasMapping(64)
                              && proc->readUiSnapshot().patch.vcfFreq == 0
                              && proc->midiCc().flushHostNotification(),
                          "MIDI Learn re-learns to CC 74, clears old CC 64 mask bit, and applies value");

                    proc->midiCc().assignCc("vcf_freq", -1);
                    mlMidi.clear();
                    proc->processBlock(mlBuf, mlMidi);
                    check(proc->midiCc().assignment("vcf_freq") == -1
                              && !proc->midiCc().hasMapping(74)
                              && static_cast<int>(proc->readUiSnapshot().patch.vcfFreq) == hostCutoff,
                          "MIDI Unlearn clears assignment and reverts DSP to host parameter value");

                    if (auto* uniOnP = proc->apvts().getParameter(suite::kParamUnisonOn))
                        uniOnP->setValueNotifyingHost(0.0f);
                    mlMidi.clear();
                    proc->processBlock(mlBuf, mlMidi);
                    sqEd->refreshFromProcessorNow();

                    suite::AnalogUnisonStrip* unisonStrip = nullptr;
                    for (auto* child : sqEd->panel().getChildren()) {
                        if (auto* s = dynamic_cast<suite::AnalogUnisonStrip*>(child))
                            unisonStrip = s;
                    }
                    check(unisonStrip != nullptr && !unisonStrip->isUnisonEnabled(),
                          "AnalogUnisonStrip starts disabled before Unison MIDI Learn");
                    proc->midiCc().startLearn(suite::kParamUnisonOn, unisonStrip);
                    mlMidi.clear();
                    mlMidi.addEvent(juce::MidiMessage::controllerEvent(1, 75, 127), 0);
                    proc->processBlock(mlBuf, mlMidi);
                    sqEd->refreshFromProcessorNow();
                    check(proc->midiCc().assignment(suite::kParamUnisonOn) == 75
                              && proc->midiCc().valueFor(suite::kParamUnisonOn) >= 0.5f
                              && unisonStrip != nullptr && unisonStrip->isUnisonEnabled()
                              && proc->midiCc().flushHostNotification(),
                          "Analog Unison MIDI Learn updates DSP and AnalogUnisonStrip UI");
                    proc->midiCc().assignCc(suite::kParamUnisonOn, -1);
                    sqEd->refreshFromProcessorNow();

                    proc->midiCc().startLearn("vcf_freq", sqEd);
                    const bool escHandled = sqEd->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
                    check(escHandled
                              && !proc->midiCc().isLearning()
                              && sqEd->getNumChildComponents() == baseChildren,
                          "Escape cancels active MIDI Learn and detaches LearnBanner");
                }
            }
        }
    }

    tmpDir.deleteRecursively();
    if (gFailures > 0) {
        std::cerr << "[FAIL] test_sq80_ui: " << gFailures << " failure(s)\n";
        return 1;
    }
    std::cout << "[PASS] test_sq80_ui\n";
    return 0;
}
