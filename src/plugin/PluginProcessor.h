// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "dsp/Sq80Engine.h"
#include "dsp/Sq80StandaloneEngine.h"
#include "hw/Sq80Board.h"
#include "hw/Sq80Rom.h"
#include "plugin/Sq80Params.h"
#include "suite/AbSlots.h"
#include "suite/AnalogUnisonEnsemble.h"
#include "suite/AnalogUnisonStrip.h"
#include "suite/ExtendedSettings.h"
#include "suite/ExtendedSettingsDialog.h"
#include "suite/LastSessionState.h"
#include "suite/LockFreeQueue.h"
#include "suite/MidiCcMapping.h"
#include "suite/MidiOutFramer.h"
#include "suite/ParameterUndo.h"
#include "suite/PatchBankManager.h"
#include "suite/PostFxRack.h"
#include "suite/SafetyLimiter.h"
#include "suite/StandaloneAudioBridge.h"
#include "sysex/Sq80Patch.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace sq80_plugin {

struct ProcessorOptions {
    bool disableRomAutoDiscovery = false;
    bool disableLastSession = false;
    juce::File isolatedDataDir;
};

struct UiSnapshot {
    std::array<char, 80> vfdChars{};
    std::array<bool, 80> vfdUnderline{};
    int vfdCursorPos = 0;
    bool vfdCursorVisible = false;
    bool vfdCursorBlink = false;
    uint32_t vfdRevision = 0u;

    std::array<float, 8> voiceLevels{};
    float peakL = 0.0f;
    float peakR = 0.0f;
    std::array<float, 256> scope{};
    uint64_t heldNotesLo = 0u;
    uint64_t heldNotesHi = 0u;
    int pitchBend14 = 8192;
    int modWheel7 = 0;
    int dataSlider7 = 64;
    float masterVol01 = 0.80f;

    bool romLoaded = false;
    bool authenticDac = true;
    bool deckExpanded = false;
    bool keybedVisible = true;
    bool cartALoaded = false;
    bool cartBLoaded = false;
    bool midiActivity = false;

    int currentBankIdx = 0;
    int currentPatchIdx = 0;
    char patchName[8] = "BMANUS";
    char romVersion[40] = "NO ROM - SYNTH MODE";
    sq80::Sq80Patch patch = sq80::makeInitPatch();
    std::array<std::array<float, 128>, 3> oscWavePreview{};
};

class OpenAMSQ80Processor final : public juce::AudioProcessor,
                                  private juce::AudioProcessorValueTreeState::Listener {
public:
    static constexpr size_t kNumHwBoards = 3u;
    static ProcessorOptions& globalDefaultOptions() noexcept;

    OpenAMSQ80Processor();
    explicit OpenAMSQ80Processor(const ProcessorOptions& opts);
    ~OpenAMSQ80Processor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    void processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    // T4 63 (22.5 s) + 92 s Post-FX ring sums to 115 s, but the render reaches -60 dBFS at 132.2 s; +10%.
    double getTailLengthSeconds() const override { return 146.0; }

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int index, const juce::String& newName) override;

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // UI -> Audio lock-free event pushers.
    void sendUiButton(sq80::Sq80Button btn, bool pressed);
    void sendUiNoteOn(int midiNote, int velocity) noexcept;
    void sendUiNoteOff(int midiNote) noexcept;
    void sendUiPolyAftertouch(int midiNote, int pressure) noexcept;
    void sendUiPitchBend(int value14) noexcept;
    void sendUiModWheel(int value7) noexcept;
    void sendUiDataSlider(int value7) noexcept;
    void sendUiSustain(bool down) noexcept;
    void triggerPanic() noexcept;

    // Non-RT patch / bank / ROM management (called on message thread).
    bool loadRomFileOrDir(const juce::File& file, juce::String& outMessage);
    bool importSysexFile(const juce::File& file, juce::String& outMessage, const juce::String& targetCartSlot = {});
    bool exportCurrentPatchSysex(const juce::File& file) const;
    bool exportCurrentBankSysex(const juce::File& file) const;
    bool backupOsRam(const juce::File& file) const;
    bool restoreOsRam(const juce::File& file);
    void selectBankPatch(const juce::String& bankId, int slotIdx);
    void stepPatch(int delta);
    void loadInitPatch();
    void loadMutatedPatch(float amount01);
    void revertCurrentPatch();

    void setDeckExpanded(bool expanded) noexcept;
    bool isDeckExpanded() const noexcept { return deckExpanded_.load(std::memory_order_acquire); }
    void setKeybedVisible(bool visible) noexcept;
    bool isKeybedVisible() const noexcept { return keybedVisible_.load(std::memory_order_acquire); }
    void applyExtendedSettings(const suite::ExtendedSettings& s);
    void saveDefaultSettings();
    void selectAbSlot(int slot);
    void copyAbSlot();
    int activeAbSlot() const noexcept { return abSlots_.activeSlot(); }
    void undoEdit();
    void redoEdit();
    void pushUndoSnapshot(const juce::String& tag = {});

    // Wait-free UI snapshot consumer.
    const UiSnapshot& readUiSnapshot() noexcept { return snapshotBuf_.read(); }
    bool isRomLoaded() const noexcept { return romLoaded_.load(std::memory_order_acquire); }
    bool consumeBoardPatchChanged(sq80::Sq80Patch& outPatch) noexcept;
    void syncPendingMidiProgramMessageThread();
    void syncApvtsFromPatch(const sq80::Sq80Patch& p);
    void setShowcaseState(const sq80::Sq80Patch& p, uint64_t heldLo, uint64_t heldHi,
                          int bend14, int mod7, bool freezeScope);

    juce::AudioProcessorValueTreeState& apvts() noexcept { return apvts_; }
    MidiCcMapping& midiCc() noexcept { return midiCc_; }
    suite::ExtendedSettings& extendedSettings() noexcept { return settings_; }
    suite::PatchBankManager& patchManager() noexcept { return patchManager_; }
    suite::HardwareRomInfo buildHardwareRomInfo(std::function<void()> onBrowse,
                                                std::function<void()> onBackup,
                                                std::function<void()> onRestore) const;
    juce::File settingsFile() const;
    juce::String lastRomPath() const;
    juce::String currentBankId() const;
    int currentPatchIndex() const noexcept { return currentPatchIdx_; }
    std::vector<std::pair<juce::String, juce::String>> bankList() const;
    void rescanUserBanks();

    // Test-only seam: hold the board lock so processBlock's try_to_lock misses.
    std::unique_lock<std::mutex> lockBoardForTest() { return std::unique_lock<std::mutex>(boardMutex_); }

private:
    struct UiCmd {
        enum class Type : uint8_t {
            Button = 0,
            NoteOn,
            NoteOff,
            PolyAt,
            PitchBend,
            ModWheel,
            DataSlider,
            Sustain,
            Panic,
            SelectProgram,
            ApplyPatch
        };
        Type type = Type::Panic;
        uint8_t a = 0u;
        uint8_t b = 0u;
        int16_t v16 = 0;
        sq80::RawPatch raw{};
    };

    struct StoredBank {
        juce::String id;
        juce::String name;
        suite::BankKind kind = suite::BankKind::Factory;
        bool readOnly = false;
        bool fromDiskScan = false;
        juce::File folderPath;
        std::vector<sq80::RawPatch> patches;
        std::vector<juce::File> patchFiles;
    };

    struct HwNoteOwner {
        bool active = false;
        bool sustained = false;
        bool fromUi = false;
        uint8_t ch = 0u;
        uint8_t note = 0u;
        uint8_t board = 0u;
        uint32_t age = 0u;
    };

    void initAfterConstruction();
    juce::File userBanksRoot() const;
    void loadFactoryBank();
    void scanDiskUserBanks();
    void rebuildPatchManager();
    void runRomAutoDiscovery();
    void tryLoadEmbeddedRom(sq80::Sq80RomSet& set) const;
    bool commitRomSet(const sq80::Sq80RomSet& set, const juce::String& label, juce::String& outMsg);
    void parameterChanged(const juce::String& paramID, float newValue) override;
    void queuePatchToAudio(const sq80::Sq80Patch& p, bool pushUndo = false);
    void drainUiCommandsRt(bool romReady) noexcept;
    void processIncomingMidiRt(juce::MidiBufferIterator first, juce::MidiBufferIterator last, bool romReady) noexcept;
    void handleNrpnRt(int cc, int val, bool romReady) noexcept;
    void updateHeldMask(int note, bool down) noexcept;
    void resetHwRoutingStateRt() noexcept;
    bool boardNeedsStepRt(size_t boardIdx) const noexcept;
    void syncEditBufferToBoardsRt(const sq80::RawPatch& raw, bool writeInternalSlot, size_t firstBoard = 0u) noexcept;
    void dispatchHwNoteOnRt(bool fromUi, uint8_t ch, uint8_t note, uint8_t vel) noexcept;
    void dispatchHwNoteOffRt(bool fromUi, uint8_t ch, uint8_t note, uint8_t vel) noexcept;
    void dispatchHwPolyAtRt(bool fromUi, uint8_t ch, uint8_t note, uint8_t pressure) noexcept;
    void setHwSustainRt(bool down, const std::array<bool, kNumHwBoards>& activeBefore) noexcept;
    void releaseHeldKeysRt(int ch) noexcept;
    void publishSnapshot(bool romReady) noexcept;
    void fillWavePreviews(UiSnapshot& snap, const sq80::Sq80Patch& p, bool romReady) const noexcept;
    void refreshFallbackVfdLocked();
    void syncFallbackVfd(UiSnapshot& snap) const noexcept;
    sq80::RawPatch packCurrentApvtsRaw() const;
    juce::MemoryBlock capturePatchBlock() const;
    void applyPatchBlock(const juce::MemoryBlock& mb);
    void pushRtSettings() noexcept;
    void updateReportedLatency();
    const StoredBank* findBank(const juce::String& id) const noexcept;
    StoredBank* findBankMut(const juce::String& id) noexcept;
    void seedInternalBankLocked(const StoredBank& bank, bool writeBoard) noexcept;
    void syncBoardCartridgeLocked() noexcept;
    void ensureCartBankFromRaw(const juce::String& bankId, const juce::String& label, const std::vector<uint8_t>& raw);

    ProcessorOptions opts_;
    juce::AudioProcessorValueTreeState apvts_;
    MidiCcMapping midiCc_;
    suite::ExtendedSettings settings_;
    suite::PatchBankManager patchManager_;
    suite::AbCompareSlots abSlots_;
    suite::StateUndoManager undo_;
    std::unique_ptr<suite::LastSessionState> lastSession_;

    std::mutex boardMutex_;
    std::array<std::unique_ptr<sq80::Sq80Board>, kNumHwBoards> boards_;
    std::array<sq80::Sq80Engine, kNumHwBoards> hwEngines_;
    sq80::Sq80StandaloneEngine standalone_;
    suite::AnalogUnisonEnsemble analogUnison_;
    suite::AnalogUnisonParamRefs unisonRefs_;
    suite::PostFxRack postFx_;
    suite::SafetyLimiter limiter_;
    suite::MidiOutFramer<16384> midiOutFramer_;
    juce::MidiBuffer deferredMidi_;
    bool bypassReleased_ = false;
    suite::SpscRing<UiCmd, 256> uiQueue_;
    suite::TripleBuffer<UiSnapshot> snapshotBuf_;
    suite::TripleBuffer<suite::RtSettings> rtSettingsBuf_;

    std::vector<sq80_params::Spec> specs_;
    std::vector<std::atomic<float>*> rawParams_;
    std::atomic<float>* masterVolRaw_ = nullptr;
    std::atomic<float>* dataSliderRaw_ = nullptr;

    std::vector<StoredBank> banks_;
    juce::String currentBankId_{"sq80_alan_m"};
    juce::String lastInternalBankId_{"sq80_alan_m"};
    int currentPatchIdx_ = 0;
    sq80::RawPatch currentRawPatch_{};
    std::vector<uint8_t> cartARaw_;
    std::vector<uint8_t> cartBRaw_;
    std::atomic<bool> cartALoaded_{false};
    std::atomic<bool> cartBLoaded_{false};

    std::atomic<bool> romLoaded_{false};
    std::atomic<bool> deckExpanded_{false};
    std::atomic<bool> keybedVisible_{true};
    std::atomic<bool> suppressParamListener_{false};
    std::atomic<bool> apvtsDirty_{false};
    std::atomic<bool> boardPatchDirty_{false};
    std::atomic<int> pendingDataSlider_{-1};
    std::atomic<int> pendingMidiPcSlot_{-1};

    mutable std::mutex metaMutex_;
    juce::String savedRomPath_;
    juce::String romVersionStr_{"NO ROM - SYNTH MODE"};
    juce::String romCrcStr_{"-"};
    juce::String romShaStr_{"-"};
    juce::String romWarningStr_;

    // Audio-thread only state.
    std::array<sq80::RawPatch, 40> rtFactoryPatches_{};
    int rtFactoryPatchCount_ = 0;
    sq80::RawPatch rtLastEditBuf_{};
    sq80::RawPatch rtBoardPatchCopy_{};
    sq80::RawPatch rtPendingPcRaw_{};
    uint8_t rtPendingPcMask_ = 0u;
    int rtPendingPcCountdown_ = 0;
    std::array<HwNoteOwner, 64> rtHwNotes_{};
    uint32_t rtHwNoteAge_ = 0u;
    std::array<int, kNumHwBoards> rtBoardHeldCount_{};
    std::array<int, kNumHwBoards> rtBoardSustainedCount_{};
    std::array<int, kNumHwBoards> rtBoardWakeSamples_{};
    size_t rtHwStealRr_ = 0u;
    bool rtSustainDown_ = false;
    int rtChannelAt7_ = 0;
    int rtMidiVol7_ = 127;
    uint8_t rtLastPitchBendCh_ = 0u;
    uint8_t rtLastModCh_ = 0u;
    uint8_t rtLastChanAtCh_ = 0u;
    uint8_t rtLastMidiVolCh_ = 0u;
    std::array<int, kNumHwBoards> rtBoardLastPitchBend_{8192, 8192, 8192};
    std::array<int, kNumHwBoards> rtBoardLastModWheel_{0, 0, 0};
    std::array<int, kNumHwBoards> rtBoardLastChanAt_{0, 0, 0};
    std::array<int, kNumHwBoards> rtBoardLastMidiVol_{127, 127, 127};
    std::array<bool, kNumHwBoards> rtBoardLastSustain_{false, false, false};
    std::array<float, sq80::Sq80Engine::kScopeSize> rtHwScopeRing_{};
    int rtHwScopePos_ = 0;
    std::atomic<bool> rtBoardPatchSeq_{false};
    uint64_t rtHeldLo_ = 0u;
    uint64_t rtHeldHi_ = 0u;
    int rtPitchBend14_ = 8192;
    int rtModWheel7_ = 0;
    int rtDataSlider7_ = 64;
    int rtLastDataSliderCc7_ = -1;
    int rtCurrentSlot_ = 0;
    int rtCurrentProgram_ = 0;
    uint8_t rtLastFwProgram_ = 0u;
    int rtNrpnMsb_ = 127;
    int rtNrpnLsb_ = 127;
    int rtNrpnVal_ = 64;
    int rtMidiActivityHold_ = 0;
    std::uint32_t rtLastCcRev_ = 0u;
    double sampleRate_ = 48000.0;
    std::array<char, 80> rtFallbackChars_{};
    std::array<bool, 80> rtFallbackUnder_{};
    uint32_t rtFallbackRev_ = 0u;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OpenAMSQ80Processor)
};

} // namespace sq80_plugin
