// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <cstddef>

#include <array>
#include <cstdint>

namespace sq80 {

// Ensoniq ES5503 DOC (Digital Oscillator Chip) with 32 oscillators (24 active on SQ-80),
// 256 KB SQ-80 wave-ROM addressing (A17 = previous osc's CA3, A16 = own BS), and 8-ch ADC.
class Es5503Doc {
public:
    static constexpr int kMaxOscs = 32;
    static constexpr int kNumVoices = 8;
    static constexpr double kClockHz = 8000000.0;
    static constexpr size_t kWaveRomSize = 262144u;

    struct Osc {
        uint8_t freqLo = 0;
        uint8_t freqHi = 0;
        uint8_t volume = 0;
        uint8_t data = 0x80u;
        uint8_t ptr = 0;
        uint8_t ctrl = 0x01u;   // bit 0 = HALT (reset halted)
        uint8_t wtsRes = 0;     // bit 6 = BS, bits 5..3 = WTS, bits 2..0 = RES
        uint32_t acc = 0;
        bool irqPending = false;
    };

    struct Callbacks {
        void* ctx = nullptr;
        uint8_t (*sampleAdc)(void* ctx) = nullptr;
    };

    void setCallbacks(Callbacks cb) noexcept { cb_ = cb; }
    void setWaveRom(const uint8_t* rom256k) noexcept { waveRom_ = rom256k; }
    void reset() noexcept;

    uint8_t read(uint8_t reg) noexcept;
    void write(uint8_t reg, uint8_t val) noexcept;

    int activeOscCount() const noexcept { return static_cast<int>(((oscEnable_ >> 1) & 0x1Fu) + 1u); }
    double scanRateHz() const noexcept { return kClockHz / (8.0 * static_cast<double>(activeOscCount() + 2)); }

    // Advances all active oscillators by one DOC scan frame and sums into 8 voice channels.
    void stepScan(std::array<float, kNumVoices>& voiceOut, bool authenticDac) noexcept;

    const Osc& osc(int index) const noexcept { return osc_[static_cast<size_t>(index & 31)]; }
    uint8_t oscEnableReg() const noexcept { return oscEnable_; }

private:
    uint8_t readOscIrq() noexcept;
    uint32_t resolveBank(int n, int active) const noexcept;
    void haltAndNotify(int n, uint8_t mode) noexcept;
    float sampleOsc(int n, int active, bool authenticDac) noexcept;

    Callbacks cb_{};
    const uint8_t* waveRom_ = nullptr;
    std::array<Osc, kMaxOscs> osc_{};
    uint8_t oscEnable_ = 0u;
    uint8_t adcLatched_ = 0x80u;
    uint8_t lastIrqReg_ = 0x81u;
};

} // namespace sq80
