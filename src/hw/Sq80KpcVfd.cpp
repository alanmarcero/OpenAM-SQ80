// SPDX-License-Identifier: MPL-2.0
#include "hw/Sq80KpcVfd.h"

#include <algorithm>
#include <cstring>

namespace sq80 {

void Sq80KpcVfd::reset() noexcept {
    chars_.fill(' ');
    underline_.fill(false);
    cursorPos_ = 0;
    cursorVisible_ = false;
    cursorBlink_ = false;
    highlightOn_ = false;
    calibrated_ = false;
    pendingParamCmd_ = 0u;
    pendingParamCount_ = 0;
    txByteCount_ = 0u;
    ++revision_;
}

void Sq80KpcVfd::emit(uint8_t b) const noexcept {
    if (cb_.sendToCpu != nullptr)
        cb_.sendToCpu(cb_.ctx, b);
}

void Sq80KpcVfd::emitFrame(uint8_t b0, uint8_t b1) const noexcept {
    if (!calibrated_)
        return;
    emit(b0);
    emit(b1);
}

void Sq80KpcVfd::clearDisplay(bool hideCursor) noexcept {
    chars_.fill(' ');
    underline_.fill(false);
    cursorPos_ = 0;
    highlightOn_ = false;
    if (hideCursor) {
        cursorVisible_ = false;
        cursorBlink_ = false;
    }
    ++revision_;
}

void Sq80KpcVfd::handleCommand(uint8_t cmd) noexcept {
    // 0x80..0xCF: direct cursor address 0..79 (2 rows x 40 columns).
    if (cmd >= 0x80u && cmd <= 0xCFu) {
        cursorPos_ = static_cast<int>(cmd - 0x80u);
        ++revision_;
        return;
    }
    switch (cmd) {
        case 0xD0u: // Highlight / underline ON
            highlightOn_ = true;
            return;
        case 0xD1u: // Highlight / underline OFF
            highlightOn_ = false;
            return;
        case 0xD2u: // Cursor / underline ON at current position
            cursorVisible_ = true;
            cursorBlink_ = false;
            ++revision_;
            return;
        case 0xD3u: // Cursor OFF
            cursorVisible_ = false;
            cursorBlink_ = false;
            ++revision_;
            return;
        case 0xD5u: // Blinking cursor ON (or clear single line / blink)
            cursorVisible_ = true;
            cursorBlink_ = true;
            ++revision_;
            return;
        case 0xD6u: // Clear display and home cursor
            clearDisplay(false);
            return;
        case 0xD8u: // Clear display, home, and turn cursor off
            clearDisplay(true);
            return;
        case 0xD9u: // Clear underline/highlight attributes or cursor off
            underline_.fill(false);
            highlightOn_ = false;
            ++revision_;
            return;
        case 0xDBu: // Set brightness / display mode (no payload on 65003)
        case 0xDEu: // Blink toggle / normal display
            cursorBlink_ = false;
            return;
        case 0xE7u: // Boot keyboard calibration request (replied with $C7 when $FB $F0 enables KPC)
            return;
        case 0xE8u: // Display enable / unblank
            return;
        case 0xF0u: // Reset / sync KPC ($875C expects $FF -> sets [$0014]=$8766 with zero error)
            calibrated_ = true;
            emit(0xFFu);
            return;
        case 0xF9u: // Clear underline on next N characters from cursor
        case 0xFAu: // Set underline on next N characters from cursor (e.g. $FA $06 highlights selected patch)
            pendingParamCmd_ = cmd;
            pendingParamCount_ = 1;
            return;
        case 0xFBu: // Prefix for KPC/display command byte (forwarded on next byte)
            pendingParamCmd_ = cmd;
            pendingParamCount_ = 1;
            return;
        case 0xFCu: // Query KPC firmware revision -> v1.50 ($FC $96)
            emit(0xFCu);
            emit(0x96u);
            return;
        case 0xFDu: // Recalibrate keyboard ($86EC awaits >= $C0; $FF = OK, $C7/$C8 = KPC error 01/02)
            calibrated_ = true;
            emit(0xFFu);
            return;
        default:
            return;
    }
}

void Sq80KpcVfd::onCpuTxByte(uint8_t byte) noexcept {
    ++txByteCount_;
    if (pendingParamCount_ > 0) {
        --pendingParamCount_;
        if (pendingParamCmd_ == 0xF9u || pendingParamCmd_ == 0xFAu) {
            // Verified at SQ-80 $BBD2 and ms=3630: $FA <n> underlines n cells from cursor, $F9 <n> clears.
            const bool setOn = (pendingParamCmd_ == 0xFAu);
            const int count = std::min<int>(byte, kCells);
            for (int i = 0; i < count; ++i)
                underline_[static_cast<size_t>((cursorPos_ + i) % kCells)] = setOn;
            pendingParamCmd_ = 0u;
            ++revision_;
            return;
        }
        if (pendingParamCmd_ == 0xFBu) {
            // Verified at SQ-80 $86F4: $FB addresses the KPC command byte (e.g. $FB $FD, $FB $FC).
            pendingParamCmd_ = 0u;
            handleCommand(byte);
            return;
        }
        return;
    }

    if (byte >= 0x20u && byte <= 0x7Fu) {
        const char ch = (byte == 0x7Fu) ? ' ' : static_cast<char>(byte);
        chars_[static_cast<size_t>(cursorPos_)] = ch;
        underline_[static_cast<size_t>(cursorPos_)] = highlightOn_;
        cursorPos_ = (cursorPos_ + 1) % kCells;
        ++revision_;
        return;
    }

    handleCommand(byte);
}

void Sq80KpcVfd::sendButton(uint8_t buttonId, bool pressed) noexcept {
    // Verified at SQ-80 $8766..$88E5: panel buttons use codes 2..61 with second byte 0x00.
    const uint8_t code = static_cast<uint8_t>(std::min<int>(buttonId + 2, 0x3Fu));
    const uint8_t b0 = pressed ? static_cast<uint8_t>(0x80u | code) : code;
    emitFrame(b0, 0x00u);
}

void Sq80KpcVfd::sendKey(uint8_t keyIndex0To60, uint8_t velocity1To127, bool noteOn) noexcept {
    const uint8_t key = static_cast<uint8_t>(std::min<int>(keyIndex0To60, 60));
    const uint8_t vel = static_cast<uint8_t>(std::clamp<int>(velocity1To127, 1, 127));
    const uint8_t b0 = noteOn ? static_cast<uint8_t>(0x80u | key) : key;
    emitFrame(b0, vel);
}

void Sq80KpcVfd::sendPolyAftertouch(uint8_t keyIndex0To60, uint8_t pressure0To127) noexcept {
    const uint8_t key = static_cast<uint8_t>(std::min<int>(keyIndex0To60, 60));
    const uint8_t p = static_cast<uint8_t>(std::min<int>(pressure0To127, 127));
    emitFrame(static_cast<uint8_t>(0x40u | key), p);
}

void Sq80KpcVfd::sendChannelAftertouch(uint8_t pressure0To127) noexcept {
    const uint8_t p = static_cast<uint8_t>(std::min<int>(pressure0To127, 127));
    emitFrame(static_cast<uint8_t>(0x40u | 61u), p);
}

void Sq80KpcVfd::sendSustain(bool down) noexcept {
    emitFrame(down ? 0x80u : 0x00u, 0x00u);
}

void Sq80KpcVfd::sendSeqFootswitch(bool down) noexcept {
    emitFrame(down ? 0x81u : 0x01u, 0x00u);
}

std::string Sq80KpcVfd::lineString(int row) const {
    const int r = std::clamp(row, 0, kRows - 1);
    return std::string(chars_.data() + r * kCols, static_cast<size_t>(kCols));
}

void Sq80KpcVfd::setTextForFallback(const char* line0, const char* line1) noexcept {
    chars_.fill(' ');
    underline_.fill(false);
    cursorVisible_ = false;
    cursorBlink_ = false;
    if (line0 != nullptr) {
        const size_t n = std::min<size_t>(std::strlen(line0), static_cast<size_t>(kCols));
        std::memcpy(chars_.data(), line0, n);
    }
    if (line1 != nullptr) {
        const size_t n = std::min<size_t>(std::strlen(line1), static_cast<size_t>(kCols));
        std::memcpy(chars_.data() + kCols, line1, n);
    }
    ++revision_;
}

} // namespace sq80
