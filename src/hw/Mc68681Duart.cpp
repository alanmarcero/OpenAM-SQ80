// SPDX-License-Identifier: MPL-2.0
#include "hw/Mc68681Duart.h"

namespace sq80 {

void Mc68681Duart::reset() noexcept {
    chA_ = Channel{};
    chB_ = Channel{};
    acr_ = 0;
    isr_ = 0;
    imr_ = 0;
    ipcr_ = static_cast<uint8_t>(ip_ & 0x0Fu);
    opcr_ = 0;
    const uint8_t prevOpr = opr_;
    opr_ = 0;
    ivr_ = 0x0Fu;
    ctur_ = 0;
    ctlr_ = 0;
    ctValue_ = 0xFFFFu;
    ctSubDiv_ = 0;
    ctRunning_ = false;
    ctOutHigh_ = true;
    notifyOutputPort(prevOpr);
}

uint8_t Mc68681Duart::read(uint8_t reg) noexcept {
    switch (reg & 0x0Fu) {
        case 0x0u: return readMr(chA_);
        case 0x1u: return chA_.sr;
        case 0x2u: return 0u;
        case 0x3u: return readRhr(chA_, kIsrRxRdyA);
        case 0x4u: {
            const uint8_t val = ipcr_;
            ipcr_ &= 0x0Fu;
            isr_ &= static_cast<uint8_t>(~kIsrIpChange);
            return val;
        }
        case 0x5u: return isr_;
        case 0x6u: return static_cast<uint8_t>((ctValue_ >> 8) & 0xFFu);
        case 0x7u: return static_cast<uint8_t>(ctValue_ & 0xFFu);
        case 0x8u: return readMr(chB_);
        case 0x9u: return chB_.sr;
        case 0xAu: return 0u;
        case 0xBu: return readRhr(chB_, kIsrRxRdyB);
        case 0xCu: return ivr_;
        case 0xDu: return ip_;
        case 0xEu:
            // Start Counter Command: loads preset in counter mode; guarantees timer is running.
            ctValue_ = timerPreset();
            ctSubDiv_ = 0;
            ctRunning_ = true;
            return 0u;
        case 0xFu:
            // Stop Counter Command: clears ISR[3]; stops only when in counter mode (ACR[6] == 0).
            isr_ &= static_cast<uint8_t>(~kIsrCounterRdy);
            if ((acr_ & 0x40u) == 0u)
                ctRunning_ = false;
            return 0u;
        default:
            return 0u;
    }
}

void Mc68681Duart::write(uint8_t reg, uint8_t val) noexcept {
    switch (reg & 0x0Fu) {
        case 0x0u: writeMr(chA_, val); return;
        case 0x1u: chA_.csr = val; return;
        case 0x2u: writeCr(chA_, val, kIsrTxRdyA, kIsrRxRdyA); return;
        case 0x3u: writeThr(chA_, val, kIsrTxRdyA, kMidiByteCycles, cb_.onTxA); return;
        case 0x4u: {
            const uint8_t prevMode = static_cast<uint8_t>(acr_ & 0x70u);
            acr_ = val;
            const uint8_t nextMode = static_cast<uint8_t>(acr_ & 0x70u);
            if ((nextMode & 0x40u) != 0u && prevMode != nextMode) {
                ctValue_ = timerPreset();
                ctSubDiv_ = 0;
                ctRunning_ = true;
            }
            return;
        }
        case 0x5u: imr_ = val; return;
        case 0x6u: ctur_ = val; return;
        case 0x7u: ctlr_ = val; return;
        case 0x8u: writeMr(chB_, val); return;
        case 0x9u: chB_.csr = val; return;
        case 0xAu: writeCr(chB_, val, kIsrTxRdyB, kIsrRxRdyB); return;
        case 0xBu: writeThr(chB_, val, kIsrTxRdyB, kKpcByteCycles, cb_.onTxB); return;
        case 0xCu: ivr_ = val; return;
        case 0xDu: opcr_ = val; return;
        case 0xEu: {
            const uint8_t prev = opr_;
            opr_ |= val;
            notifyOutputPort(prev);
            return;
        }
        case 0xFu: {
            const uint8_t prev = opr_;
            opr_ &= static_cast<uint8_t>(~val);
            notifyOutputPort(prev);
            return;
        }
        default:
            return;
    }
}

void Mc68681Duart::stepCpuCycles(int eCycles, bool turboMidi) noexcept {
    if (eCycles <= 0)
        return;
    stepTimer(eCycles);
    const int midiCycles = turboMidi ? kTurboMidiByteCycles : kMidiByteCycles;
    stepChannel(chA_, eCycles, midiCycles, kIsrTxRdyA, kIsrRxRdyA);
    stepChannel(chB_, eCycles, kKpcByteCycles, kIsrTxRdyB, kIsrRxRdyB);
}

void Mc68681Duart::setInputPort(uint8_t pins) noexcept {
    const uint8_t changed = static_cast<uint8_t>((pins ^ ip_) & 0x0Fu);
    ip_ = static_cast<uint8_t>(pins & 0x3Fu);
    ipcr_ = static_cast<uint8_t>((ipcr_ & 0xF0u) | (changed << 4) | (ip_ & 0x0Fu));
    if ((changed & acr_ & 0x0Fu) != 0u)
        isr_ |= kIsrIpChange;
}

bool Mc68681Duart::enqueueRxA(uint8_t byte) noexcept {
    return chA_.rxExt.push(byte);
}

bool Mc68681Duart::enqueueRxB(uint8_t byte) noexcept {
    return chB_.rxExt.push(byte);
}

uint8_t Mc68681Duart::readMr(Channel& ch) noexcept {
    const uint8_t val = ch.mr[ch.mrPtr & 1u];
    ch.mrPtr = 1u;
    return val;
}

void Mc68681Duart::writeMr(Channel& ch, uint8_t val) noexcept {
    ch.mr[ch.mrPtr & 1u] = val;
    ch.mrPtr = 1u;
}

void Mc68681Duart::writeCr(Channel& ch, uint8_t val, uint8_t isrTxBit, uint8_t isrRxBit) noexcept {
    if ((val & 0x01u) != 0u)
        ch.rxEnabled = true;
    if ((val & 0x02u) != 0u)
        ch.rxEnabled = false;
    if ((val & 0x04u) != 0u) {
        ch.txEnabled = true;
        if (!ch.txBusy) {
            ch.sr |= static_cast<uint8_t>(kSrTxRdy | kSrTxEmt);
            isr_ |= isrTxBit;
        }
    }
    if ((val & 0x08u) != 0u) {
        ch.txEnabled = false;
        ch.txBusy = false;
        ch.txCooldown = 0;
        ch.sr &= static_cast<uint8_t>(~(kSrTxRdy | kSrTxEmt));
        isr_ &= static_cast<uint8_t>(~isrTxBit);
    }

    switch ((val >> 4) & 0x07u) {
        case 1u:
            ch.mrPtr = 0u;
            return;
        case 2u:
            ch.rxEnabled = false;
            ch.rxFifo.clear();
            ch.rxCooldown = 0;
            ch.sr &= static_cast<uint8_t>(~(kSrRxRdy | kSrFfull | 0xF0u));
            isr_ &= static_cast<uint8_t>(~isrRxBit);
            return;
        case 3u:
            ch.txEnabled = false;
            ch.txBusy = false;
            ch.txCooldown = 0;
            ch.sr &= static_cast<uint8_t>(~(kSrTxRdy | kSrTxEmt));
            isr_ &= static_cast<uint8_t>(~isrTxBit);
            return;
        case 4u:
            ch.sr &= 0x0Fu;
            return;
        case 5u:
            isr_ &= static_cast<uint8_t>(~(isrRxBit << 1));
            return;
        default:
            return;
    }
}

uint8_t Mc68681Duart::readRhr(Channel& ch, uint8_t isrRxBit) noexcept {
    const uint8_t val = ch.rxFifo.pop();
    if (!ch.rxFifo.full())
        ch.sr &= static_cast<uint8_t>(~kSrFfull);
    if (ch.rxFifo.empty()) {
        ch.sr &= static_cast<uint8_t>(~kSrRxRdy);
        isr_ &= static_cast<uint8_t>(~isrRxBit);
    }
    return val;
}

void Mc68681Duart::writeThr(Channel& ch, uint8_t val, uint8_t isrTxBit, int byteCycles,
                            void (*cb)(void*, uint8_t)) noexcept {
    if (cb != nullptr)
        cb(cb_.ctx, val);
    ch.txBusy = true;
    ch.txCooldown = byteCycles;
    ch.sr &= static_cast<uint8_t>(~(kSrTxRdy | kSrTxEmt));
    isr_ &= static_cast<uint8_t>(~isrTxBit);
}

void Mc68681Duart::stepChannel(Channel& ch, int eCycles, int byteCycles,
                               uint8_t isrTxBit, uint8_t isrRxBit) noexcept {
    if (ch.txBusy) {
        ch.txCooldown -= eCycles;
        if (ch.txCooldown <= 0) {
            ch.txCooldown = 0;
            ch.txBusy = false;
            if (ch.txEnabled) {
                ch.sr |= static_cast<uint8_t>(kSrTxRdy | kSrTxEmt);
                isr_ |= isrTxBit;
            }
        }
    }

    if (ch.rxCooldown > 0)
        ch.rxCooldown -= eCycles;

    if (!ch.rxEnabled || ch.rxExt.empty() || ch.rxFifo.full() || ch.rxCooldown > 0)
        return;

    // Never overflow the 3-byte hardware FIFO; SR upper nibble stays 0 on clean RX.
    ch.rxFifo.push(ch.rxExt.pop());
    ch.sr |= kSrRxRdy;
    if (ch.rxFifo.full())
        ch.sr |= kSrFfull;
    isr_ |= isrRxBit;
    ch.rxCooldown = byteCycles;
}

uint32_t Mc68681Duart::timerPreset() const noexcept {
    const uint32_t raw = (uint32_t(ctur_) << 8) | uint32_t(ctlr_);
    return (raw == 0u) ? 65536u : raw;
}

void Mc68681Duart::stepTimer(int eCycles) noexcept {
    if (!ctRunning_)
        return;
    const uint8_t mode = static_cast<uint8_t>((acr_ >> 4) & 0x07u);
    uint32_t ticks = 0u;
    // X1/CLK is 4 MHz = 2 * E-clock (2 MHz).
    if (mode == 2u || mode == 3u)
        ticks = static_cast<uint32_t>(eCycles) * 2u;
    if (mode == 6u)
        ticks = static_cast<uint32_t>(eCycles) * 2u;
    if (mode == 7u) {
        ctSubDiv_ += static_cast<uint32_t>(eCycles) * 2u;
        ticks = ctSubDiv_ >> 4;
        ctSubDiv_ &= 0x0Fu;
    }
    if (ticks == 0u)
        return;

    const bool isTimer = (mode & 0x04u) != 0u;
    while (ticks >= ctValue_) {
        ticks -= ctValue_;
        ctValue_ = isTimer ? timerPreset() : 65536u;
        if (!isTimer) {
            isr_ |= kIsrCounterRdy;
            continue;
        }
        // In timer mode, output toggles every preset ticks; ISR[3] sets once per full period.
        ctOutHigh_ = !ctOutHigh_;
        if (!ctOutHigh_)
            isr_ |= kIsrCounterRdy;
    }
    ctValue_ -= ticks;
}

void Mc68681Duart::notifyOutputPort(uint8_t prevOpr) noexcept {
    if (opr_ == prevOpr || cb_.onOutputPortChanged == nullptr)
        return;
    cb_.onOutputPortChanged(cb_.ctx, outputPortPins());
}

} // namespace sq80
