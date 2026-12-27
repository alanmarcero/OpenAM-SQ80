// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <cstddef>

#include "hw/Cpu6809e.h"
#include "hw/Es5503Doc.h"
#include "hw/Mc68681Duart.h"
#include "hw/Sq80KpcVfd.h"
#include "hw/Sq80Rom.h"

#include <array>
#include <cstdint>
#include <vector>

namespace sq80 {

// All 51 physical SQ-80 front-panel button IDs (KPC wire byte = id + 2), verified on OS v1.80.
enum class Sq80Button : uint8_t {
    Seq = 0,
    CartA = 1,
    CartB = 2,
    Internal = 3,
    Bank1 = 4,
    Bank2 = 5,
    Bank3 = 6,
    Bank4 = 7,
    Compare = 8,
    Up = 9,
    Down = 10,
    Write = 11,
    SoftTop1 = 12,
    SoftTop2 = 13,
    SoftTop3 = 14,
    SoftTop4 = 15,
    SoftBot1 = 16,
    SoftBot2 = 17,
    SoftBot3 = 18,
    SoftBot4 = 19,
    SoftBot5 = 20,
    SoftTop5 = 21,
    Lfo1 = 22,
    Env2 = 23,
    Master = 24,
    CreateErase = 25,
    Select = 26,
    Record = 27,
    Storage = 28,
    Edit = 29,
    MixMidi = 30,
    StopCont = 31,
    Midi = 32,
    Control = 33,
    Locate = 34,
    Play = 35,
    Osc1 = 36,
    Osc2 = 37,
    Osc3 = 38,
    Env1 = 39,
    Dca1 = 40,
    Dca2 = 41,
    Dca3 = 42,
    Lfo2 = 43,
    Lfo3 = 44,
    Filter = 45,
    Env4 = 46,
    Env3 = 47,
    Dca4 = 48,
    Modes = 49,
    SplitLayer = 50
};

// Full 1987 SQ-80 digital mainboard: MC68B09E @ 2 MHz, ES5503 DOC @ 8 MHz,
// MC68681 DUART @ 4 MHz, AD7524 CV_MUX, WD1772 FDC stub, 8 KB OSRAM, 8 KB DOSRAM,
// 64 KB banked SEQRAM, cartridge slot, and KPC/VFD HLE.
class Sq80Board {
public:
    static constexpr double kCpuClockHz = 2000000.0;
    static constexpr int kNumVoices = 8;
    static constexpr size_t kOsRamSize = 8192u;
    static constexpr size_t kDosRamSize = 8192u;
    static constexpr size_t kSeqRamSize = 65536u;
    static constexpr size_t kCartBankSize = 8192u;
    static constexpr uint16_t kEditBufferAddr = 0x0D30u;
    static constexpr uint16_t kInternalPatchesAddr = 0x1010u;
    // Internal program 0-39 that the firmware plays.
    static constexpr uint16_t kCurrentProgramAddr = 0x00D1u;
    static constexpr uint16_t kColdBootMagicAddr = 0x100Cu;

    struct VoiceCv {
        uint8_t cutoff = 0x80u;
        uint8_t resonance = 0x00u;
        uint8_t pan = 0x80u;
        uint8_t vca = 0x00u;
    };

    Sq80Board() noexcept;
    Sq80Board(const Sq80Board&) = delete;
    Sq80Board& operator=(const Sq80Board&) = delete;

    void loadRomSet(const Sq80RomSet& set);
    bool romLoaded() const noexcept { return romLoaded_; }
    const Sq80RomSet& romSet() const noexcept { return rom_; }

    void reset(bool preserveOsRam = true) noexcept;
    void coldReset() noexcept { reset(false); }

    // Runs at least `cycles` E-clock cycles (2 MHz); returns actual cycles executed.
    int stepCycles(int cycles, bool turboMidi = true) noexcept;

    // Steps the board until the KPC handshake finishes and the VFD moves past calibration.
    bool bootUntilReady(int maxMs = 2500) noexcept;

    // MIDI (DUART Ch A) & KPC (DUART Ch B) inputs.
    void sendMidiByte(uint8_t byte) noexcept { duart_.enqueueRxA(byte); }
    void sendButton(Sq80Button btn, bool pressed) noexcept { kpc_.sendButton(static_cast<uint8_t>(btn), pressed); }
    void sendButton(uint8_t buttonId, bool pressed) noexcept { kpc_.sendButton(buttonId, pressed); }
    void setSysexEnabled(bool enabled) noexcept { osram_[0x00E3u] = enabled ? 4u : 3u; }
    void sendKey(uint8_t key0To60, uint8_t vel1To127, bool noteOn) noexcept { kpc_.sendKey(key0To60, vel1To127, noteOn); }
    void sendPolyAftertouch(uint8_t key0To60, uint8_t pressure) noexcept { kpc_.sendPolyAftertouch(key0To60, pressure); }
    void sendChannelAftertouch(uint8_t pressure) noexcept { kpc_.sendChannelAftertouch(pressure); }
    void sendSustain(bool down) noexcept { kpc_.sendSustain(down); }
    void sendSeqFootswitch(bool down) noexcept { kpc_.sendSeqFootswitch(down); }

    // Analog controllers read via ES5503 ADC ($60E2), muxed by OP3:OP1.
    void setDataSlider(uint8_t v) noexcept { adcDataSlider_ = v; }
    void setPedal(uint8_t v) noexcept { adcPedal_ = v; }
    void setPitchWheel(uint8_t v) noexcept { adcPitchWheel_ = v; }
    void setModWheel(uint8_t v) noexcept { adcModWheel_ = v; }

    // Optional virtual ROM/EEPROM cartridge (8 KB or 16 KB+ in CART A / CART B banks).
    void setCartridge(const std::vector<uint8_t>& data);
    void clearCartridge() noexcept;
    void setCartridgeBank(int bank) noexcept { cartBank_ = (bank > 0) ? bank : 0; }
    bool cartridgeInserted() const noexcept { return !cartRom_.empty(); }
    const std::vector<uint8_t>& cartRom() const noexcept { return cartRom_; }

    // Direct OSRAM / patch inspection and persistence.
    std::array<uint8_t, kOsRamSize>& osRam() noexcept { return osram_; }
    const std::array<uint8_t, kOsRamSize>& osRam() const noexcept { return osram_; }
    void readEditBuffer(uint8_t out102[102]) const noexcept;
    void writeEditBuffer(const uint8_t in102[102]) noexcept;
    void writeInternalBank(const uint8_t in4080[4080]) noexcept;

    // Pop outgoing MIDI bytes transmitted on DUART Ch A.
    bool popMidiOut(uint8_t& out) noexcept;

    const std::array<VoiceCv, kNumVoices>& voiceCv() const noexcept { return voiceCv_; }
    Cpu6809e& cpu() noexcept { return cpu_; }
    const Cpu6809e& cpu() const noexcept { return cpu_; }
    Es5503Doc& doc() noexcept { return doc_; }
    const Es5503Doc& doc() const noexcept { return doc_; }
    Mc68681Duart& duart() noexcept { return duart_; }
    const Mc68681Duart& duart() const noexcept { return duart_; }
    Sq80KpcVfd& kpc() noexcept { return kpc_; }
    const Sq80KpcVfd& kpc() const noexcept { return kpc_; }

    uint8_t readBus(uint16_t addr) noexcept;
    void writeBus(uint16_t addr, uint8_t val) noexcept;

    uint32_t swi2Count() const noexcept { return swi2Count_; }
    uint32_t swi3Count() const noexcept { return swi3Count_; }
    uint32_t cvWriteCount() const noexcept { return cvWriteCount_; }
    uint32_t docWriteCount() const noexcept { return docWriteCount_; }

    // Optional TXDB trace buffer (disabled by default; used in diagnostics/tests).
    void enableTxBTrace(bool on) noexcept { traceTxB_ = on; }
    const std::vector<uint8_t>& txBTrace() const noexcept { return txBTrace_; }
    void clearTxBTrace() noexcept { txBTrace_.clear(); }

private:
    static uint8_t cpuReadThunk(void* ctx, uint16_t addr) noexcept;
    static void cpuWriteThunk(void* ctx, uint16_t addr, uint8_t val) noexcept;
    static void duartTxAThunk(void* ctx, uint8_t byte) noexcept;
    static void duartTxBThunk(void* ctx, uint8_t byte) noexcept;
    static void duartOpChangedThunk(void* ctx, uint8_t pins) noexcept;
    static uint8_t docAdcThunk(void* ctx) noexcept;
    static void kpcSendThunk(void* ctx, uint8_t byte) noexcept;

    void writeCvMux(uint16_t addr, uint8_t val) noexcept;
    uint8_t readFdc(uint8_t reg) noexcept;
    void writeFdc(uint8_t reg, uint8_t val) noexcept;
    uint8_t sampleAdc() noexcept;
    void pushMidiOut(uint8_t byte) noexcept;
    void updateIrqLines() noexcept;
    void refreshFastMemory() noexcept;

    Sq80RomSet rom_{};
    bool romLoaded_ = false;
    Cpu6809e cpu_{};
    Es5503Doc doc_{};
    Mc68681Duart duart_{};
    Sq80KpcVfd kpc_{};

    std::array<uint8_t, kOsRamSize> osram_{};
    std::array<uint8_t, kDosRamSize> dosram_{};
    std::array<uint8_t, kSeqRamSize> seqram_{};
    std::vector<uint8_t> cartRom_;
    int cartBank_ = 0;

    bool mapperSeqRam_ = false;
    bool floppyMotorOn_ = false;
    std::array<VoiceCv, kNumVoices> voiceCv_{};

    uint8_t fdcStatus_ = 0u;
    uint8_t fdcTrack_ = 0u;
    uint8_t fdcSector_ = 1u;
    uint8_t fdcData_ = 0u;

    uint8_t adcDataSlider_ = 0x80u;
    uint8_t adcPedal_ = 0x00u;
    uint8_t adcPitchWheel_ = 0x80u;
    uint8_t adcModWheel_ = 0x00u;
    uint32_t autotunePhase_ = 0u;

    std::array<uint8_t, 16384> midiOut_{};
    size_t midiOutHead_ = 0u;
    size_t midiOutTail_ = 0u;
    size_t midiOutCount_ = 0u;

    uint32_t swi2Count_ = 0u;
    uint32_t swi3Count_ = 0u;
    uint32_t cvWriteCount_ = 0u;
    uint32_t docWriteCount_ = 0u;
    bool traceTxB_ = false;
    std::vector<uint8_t> txBTrace_;
};

} // namespace sq80
