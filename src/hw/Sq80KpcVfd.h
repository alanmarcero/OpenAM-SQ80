// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace sq80 {

// HLE for the SQ-80 MC68HC11 KPC (v1.50) and 1380-65003 / NEC FIP80B5R 2x40 VFD.
class Sq80KpcVfd {
public:
    static constexpr int kCols = 40;
    static constexpr int kRows = 2;
    static constexpr int kCells = kCols * kRows;

    struct Callbacks {
        void* ctx = nullptr;
        void (*sendToCpu)(void* ctx, uint8_t byte) = nullptr;
    };

    void setCallbacks(Callbacks cb) noexcept { cb_ = cb; }
    void reset() noexcept;

    // Processes a byte transmitted by the 6809E over DUART Channel B (TXDB).
    void onCpuTxByte(uint8_t byte) noexcept;

    // Queues normal-mode 2-byte frames to the 6809E over DUART Channel B (RXDB).
    void sendButton(uint8_t buttonId, bool pressed) noexcept;
    void sendKey(uint8_t keyIndex0To60, uint8_t velocity1To127, bool noteOn) noexcept;
    void sendPolyAftertouch(uint8_t keyIndex0To60, uint8_t pressure0To127) noexcept;
    void sendChannelAftertouch(uint8_t pressure0To127) noexcept;
    void sendSustain(bool down) noexcept;
    void sendSeqFootswitch(bool down) noexcept;

    const std::array<char, kCells>& chars() const noexcept { return chars_; }
    const std::array<bool, kCells>& underline() const noexcept { return underline_; }
    int cursorPos() const noexcept { return cursorPos_; }
    bool cursorVisible() const noexcept { return cursorVisible_; }
    bool cursorBlink() const noexcept { return cursorBlink_; }
    bool calibrated() const noexcept { return calibrated_; }
    uint32_t revision() const noexcept { return revision_; }

    std::string lineString(int row) const;
    void setTextForFallback(const char* line0, const char* line1) noexcept;

    // Returns the raw TXDB log count for diagnostic tests.
    uint32_t txByteCount() const noexcept { return txByteCount_; }

private:
    void emit(uint8_t b) const noexcept;
    void emitFrame(uint8_t b0, uint8_t b1) const noexcept;
    void clearDisplay(bool hideCursor) noexcept;
    void handleCommand(uint8_t cmd) noexcept;

    Callbacks cb_{};
    std::array<char, kCells> chars_{};
    std::array<bool, kCells> underline_{};
    int cursorPos_ = 0;
    bool cursorVisible_ = false;
    bool cursorBlink_ = false;
    bool highlightOn_ = false;
    bool calibrated_ = false;
    uint8_t pendingParamCmd_ = 0u;
    int pendingParamCount_ = 0;
    uint32_t revision_ = 0u;
    uint32_t txByteCount_ = 0u;
};

} // namespace sq80
