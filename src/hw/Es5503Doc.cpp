// SPDX-License-Identifier: MPL-2.0
#include "hw/Es5503Doc.h"

#include <algorithm>

namespace sq80 {

void Es5503Doc::reset() noexcept {
    for (Osc& o : osc_)
        o = Osc{};
    oscEnable_ = 0u;
    adcLatched_ = 0x80u;
    lastIrqReg_ = 0x81u;
}

uint8_t Es5503Doc::readOscIrq() noexcept {
    const int active = activeOscCount();
    for (int i = 0; i < active; ++i) {
        Osc& o = osc_[static_cast<size_t>(i)];
        if (!o.irqPending)
            continue;
        o.irqPending = false;
        lastIrqReg_ = static_cast<uint8_t>((i << 1) | 0x01u);
        return lastIrqReg_;
    }
    return static_cast<uint8_t>(lastIrqReg_ | 0x80u);
}

uint8_t Es5503Doc::read(uint8_t reg) noexcept {
    const size_t n = static_cast<size_t>(reg & 0x1Fu);
    if (reg <= 0x1Fu) return osc_[n].freqLo;
    if (reg <= 0x3Fu) return osc_[n].freqHi;
    if (reg <= 0x5Fu) return osc_[n].volume;
    if (reg <= 0x7Fu) return osc_[n].data;
    if (reg <= 0x9Fu) return osc_[n].ptr;
    if (reg <= 0xBFu) return osc_[n].ctrl;
    if (reg <= 0xDFu) return osc_[n].wtsRes;
    if (reg == 0xE0u) return readOscIrq();
    if (reg == 0xE1u) return oscEnable_;
    if (reg == 0xE2u) {
        const uint8_t prev = adcLatched_;
        adcLatched_ = (cb_.sampleAdc != nullptr) ? cb_.sampleAdc(cb_.ctx) : 0x80u;
        return prev;
    }
    return 0xFFu;
}

void Es5503Doc::write(uint8_t reg, uint8_t val) noexcept {
    const size_t n = static_cast<size_t>(reg & 0x1Fu);
    if (reg <= 0x1Fu) { osc_[n].freqLo = val; return; }
    if (reg <= 0x3Fu) { osc_[n].freqHi = val; return; }
    if (reg <= 0x5Fu) { osc_[n].volume = val; return; }
    if (reg <= 0x7Fu) { osc_[n].data = val; return; }
    if (reg <= 0x9Fu) { osc_[n].ptr = val; return; }
    if (reg <= 0xBFu) {
        const bool wasHalted = (osc_[n].ctrl & 0x01u) != 0u;
        const bool nowHalted = (val & 0x01u) != 0u;
        osc_[n].ctrl = val;
        if (wasHalted && !nowHalted)
            osc_[n].acc = 0u;
        return;
    }
    if (reg <= 0xDFu) { osc_[n].wtsRes = val; return; }
    if (reg == 0xE1u) { oscEnable_ = static_cast<uint8_t>(val & 0x3Eu); return; }
}

uint32_t Es5503Doc::resolveBank(int n, int active) const noexcept {
    // Verified at SQ-80 $ED75..$ED92: osc N's CA3 (A17) lives in osc (N-1) mod active bit 7.
    const int prev = (n == 0) ? (active - 1) : (n - 1);
    const uint32_t ca3 = (osc_[static_cast<size_t>(prev)].ctrl >> 7) & 1u;
    const uint32_t bs = (osc_[static_cast<size_t>(n)].wtsRes >> 6) & 1u;
    return (ca3 << 1) | bs;
}

void Es5503Doc::haltAndNotify(int n, uint8_t mode) noexcept {
    Osc& o = osc_[static_cast<size_t>(n)];
    o.ctrl |= 0x01u;
    o.acc = 0u;
    if ((o.ctrl & 0x08u) != 0u)
        o.irqPending = true;
    if (mode == 3u) {
        Osc& partner = osc_[static_cast<size_t>(n ^ 1)];
        partner.ctrl &= static_cast<uint8_t>(~0x01u);
        partner.acc = 0u;
    }
}

float Es5503Doc::sampleOsc(int n, int active, bool authenticDac) noexcept {
    Osc& o = osc_[static_cast<size_t>(n)];
    if ((o.ctrl & 0x01u) != 0u)
        return 0.0f;

    const uint32_t wts = (o.wtsRes >> 3) & 0x07u;
    const uint32_t res = o.wtsRes & 0x07u;
    const uint32_t sizeBits = 8u + wts;
    const uint32_t sizeMask = (1u << sizeBits) - 1u;
    const uint32_t shift = (9u + res) - wts;
    const uint32_t accLimit = 1u << (17u + res);
    const uint8_t mode = static_cast<uint8_t>((o.ctrl >> 1) & 0x03u);

    const uint32_t offset = (o.acc >> shift) & sizeMask;
    const uint32_t base16 = (uint32_t(o.ptr) << 8) & ~sizeMask;
    const uint32_t bank = resolveBank(n, active);
    const uint32_t addr18 = (bank << 16) | base16 | offset;

    const bool isAmMod = (mode == 2u && (n & 1) == 1);
    const auto writeAmVolume = [this, n, active](uint8_t val) noexcept {
        if ((n + 1) < active && (osc_[static_cast<size_t>(n + 1)].ctrl & 0x01u) == 0u)
            osc_[static_cast<size_t>(n + 1)].volume = val;
    };

    const uint8_t raw = (waveRom_ != nullptr) ? waveRom_[addr18 & (kWaveRomSize - 1u)] : 0x80u;
    if (raw == 0x00u) {
        o.data = 0x00u;
        if (isAmMod)
            writeAmVolume(0x00u);
        haltAndNotify(n, mode);
        return 0.0f;
    }

    float pcm = static_cast<float>(raw);
    if (!authenticDac && shift > 0u && waveRom_ != nullptr) {
        const uint32_t nextOff = offset + 1u;
        const bool canWrap = (mode == 0u || mode == 2u);
        if (nextOff <= sizeMask || canWrap) {
            const uint32_t nextAddr = (bank << 16) | base16 | (nextOff & sizeMask);
            const uint8_t nextRaw = waveRom_[nextAddr & (kWaveRomSize - 1u)];
            // Never interpolate past a 0x00 sentinel (multiple one-shots share a table).
            if (nextRaw != 0x00u) {
                const float frac = static_cast<float>(o.acc & ((1u << shift) - 1u))
                                 / static_cast<float>(1u << shift);
                pcm += frac * (static_cast<float>(nextRaw) - pcm);
            }
        }
    }

    o.data = raw;

    const uint32_t freq = uint32_t(o.freqLo) | (uint32_t(o.freqHi) << 8);
    o.acc += freq;
    if (o.acc >= accLimit) {
        if (mode == 1u || mode == 3u) {
            haltAndNotify(n, mode);
        }
        if (mode == 0u || mode == 2u) {
            o.acc &= (accLimit - 1u);
            if ((o.ctrl & 0x08u) != 0u)
                o.irqPending = true;
            if (mode == 2u && (n & 1) == 0 && (n + 1) < active)
                osc_[static_cast<size_t>(n + 1)].acc = 0u;
        }
    }

    // In AM mode (mode 2, odd osc), silence the modulator and write its raw byte to osc n+1 volume.
    if (isAmMod) {
        writeAmVolume(raw);
        return 0.0f;
    }

    const float vol = static_cast<float>(o.volume) * (1.0f / 255.0f);
    return (pcm - 128.0f) * (1.0f / 128.0f) * vol;
}

void Es5503Doc::stepScan(std::array<float, kNumVoices>& voiceOut, bool authenticDac) noexcept {
    voiceOut.fill(0.0f);
    const int active = activeOscCount();
    for (int n = 0; n < active; ++n) {
        const float s = sampleOsc(n, active, authenticDac);
        const size_t ca = static_cast<size_t>((osc_[static_cast<size_t>(n)].ctrl >> 4) & 0x07u);
        voiceOut[ca] += s;
    }
}

} // namespace sq80
