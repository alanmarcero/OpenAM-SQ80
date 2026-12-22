// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <cstddef>

#include <array>
#include <cstdint>

namespace sq80 {

// MC68681 / SCN2681 Dual UART with counter/timer, active-low SOPBC/ROPBC output port,
// and separate MIDI (Ch A, 31,250 bps) and KPC/VFD (Ch B, 62,500 bps) serial channels.
class Mc68681Duart {
public:
    static constexpr uint8_t kIsrTxRdyA = 0x01u;
    static constexpr uint8_t kIsrRxRdyA = 0x02u;
    static constexpr uint8_t kIsrDeltaBrkA = 0x04u;
    static constexpr uint8_t kIsrCounterRdy = 0x08u;
    static constexpr uint8_t kIsrTxRdyB = 0x10u;
    static constexpr uint8_t kIsrRxRdyB = 0x20u;
    static constexpr uint8_t kIsrDeltaBrkB = 0x40u;
    static constexpr uint8_t kIsrIpChange = 0x80u;

    static constexpr uint8_t kSrRxRdy = 0x01u;
    static constexpr uint8_t kSrFfull = 0x02u;
    static constexpr uint8_t kSrTxRdy = 0x04u;
    static constexpr uint8_t kSrTxEmt = 0x08u;

    // 2 MHz E-clock vs 31,250 bps (10 bits/byte) MIDI and 62,500 bps KPC.
    static constexpr int kMidiByteCycles = 640;
    static constexpr int kTurboMidiByteCycles = 12;
    static constexpr int kKpcByteCycles = 320;

    struct Callbacks {
        void* ctx = nullptr;
        void (*onTxA)(void* ctx, uint8_t byte) = nullptr;
        void (*onTxB)(void* ctx, uint8_t byte) = nullptr;
        void (*onOutputPortChanged)(void* ctx, uint8_t pins) = nullptr;
    };

    void setCallbacks(Callbacks cb) noexcept { cb_ = cb; }
    void reset() noexcept;

    uint8_t read(uint8_t reg) noexcept;
    void write(uint8_t reg, uint8_t val) noexcept;

    // Advances the counter/timer (X1/CLK = 2 * E-clock) and UART byte shift timing.
    void stepCpuCycles(int eCycles, bool turboMidi) noexcept;

    void setInputPort(uint8_t pins) noexcept;
    uint8_t inputPort() const noexcept { return ip_; }

    // Active-low hardware pins: pin = ~OPR (verified from SQ-80 bank select $0E04 -> bank 2).
    uint8_t outputPortPins() const noexcept { return static_cast<uint8_t>(~opr_); }
    uint8_t opr() const noexcept { return opr_; }

    // Bank index OP3:OP1 (0..7) used for OSROM low, SEQRAM, and ES5503 ADC mux.
    uint8_t bankSelect() const noexcept { return static_cast<uint8_t>((outputPortPins() >> 1) & 0x07u); }

    bool enqueueRxA(uint8_t byte) noexcept;
    bool enqueueRxB(uint8_t byte) noexcept;
    size_t rxAQueued() const noexcept { return chA_.rxExt.size(); }
    size_t rxBQueued() const noexcept { return chB_.rxExt.size(); }

    bool irqAsserted() const noexcept { return (isr_ & imr_) != 0u; }
    uint8_t isr() const noexcept { return isr_; }
    uint8_t imr() const noexcept { return imr_; }
    uint8_t sra() const noexcept { return chA_.sr; }
    uint8_t srb() const noexcept { return chB_.sr; }

private:
    template <size_t N>
    struct Ring {
        std::array<uint8_t, N> data{};
        size_t head = 0;
        size_t tail = 0;
        size_t count = 0;

        void clear() noexcept { head = 0; tail = 0; count = 0; }
        size_t size() const noexcept { return count; }
        bool empty() const noexcept { return count == 0; }
        bool full() const noexcept { return count == N; }

        bool push(uint8_t v) noexcept {
            if (count == N)
                return false;
            data[tail] = v;
            tail = (tail + 1u) % N;
            ++count;
            return true;
        }

        uint8_t pop() noexcept {
            if (count == 0)
                return 0;
            const uint8_t v = data[head];
            head = (head + 1u) % N;
            --count;
            return v;
        }
    };

    struct Channel {
        uint8_t mr[2]{};
        uint8_t mrPtr = 0;
        uint8_t csr = 0;
        uint8_t sr = 0;
        bool rxEnabled = false;
        bool txEnabled = false;
        bool txBusy = false;
        int txCooldown = 0;
        int rxCooldown = 0;
        Ring<3> rxFifo{};
        Ring<16384> rxExt{};
    };

    uint8_t readMr(Channel& ch) noexcept;
    void writeMr(Channel& ch, uint8_t val) noexcept;
    void writeCr(Channel& ch, uint8_t val, uint8_t isrTxBit, uint8_t isrRxBit) noexcept;
    uint8_t readRhr(Channel& ch, uint8_t isrRxBit) noexcept;
    void writeThr(Channel& ch, uint8_t val, uint8_t isrTxBit, int byteCycles,
                  void (*cb)(void*, uint8_t)) noexcept;
    void stepChannel(Channel& ch, int eCycles, int byteCycles,
                     uint8_t isrTxBit, uint8_t isrRxBit) noexcept;
    void stepTimer(int eCycles) noexcept;
    uint32_t timerPreset() const noexcept;
    void notifyOutputPort(uint8_t prevOpr) noexcept;

    Callbacks cb_{};
    Channel chA_{};
    Channel chB_{};
    uint8_t acr_ = 0;
    uint8_t isr_ = 0;
    uint8_t imr_ = 0;
    uint8_t ipcr_ = 0;
    uint8_t ip_ = 0;
    uint8_t opcr_ = 0;
    uint8_t opr_ = 0;
    uint8_t ivr_ = 0x0Fu;
    uint8_t ctur_ = 0;
    uint8_t ctlr_ = 0;
    uint32_t ctValue_ = 0xFFFFu;
    uint32_t ctSubDiv_ = 0;
    bool ctRunning_ = false;
    bool ctOutHigh_ = true;
};

} // namespace sq80
