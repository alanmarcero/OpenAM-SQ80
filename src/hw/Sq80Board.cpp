// SPDX-License-Identifier: MPL-2.0
#include "hw/Sq80Board.h"

#include <cstring>

namespace sq80 {

Sq80Board::Sq80Board() noexcept {
    cpu_.setBus({this, &Sq80Board::cpuReadThunk, &Sq80Board::cpuWriteThunk});
    duart_.setCallbacks({this, &Sq80Board::duartTxAThunk, &Sq80Board::duartTxBThunk, &Sq80Board::duartOpChangedThunk});
    doc_.setCallbacks({this, &Sq80Board::docAdcThunk});
    kpc_.setCallbacks({this, &Sq80Board::kpcSendThunk});
    refreshFastMemory();
}

void Sq80Board::loadRomSet(const Sq80RomSet& set) {
    rom_ = set;
    romLoaded_ = set.isComplete();
    doc_.setWaveRom(romLoaded_ ? rom_.waveRom.data() : nullptr);
    reset(true);
}

void Sq80Board::reset(bool preserveOsRam) noexcept {
    if (!preserveOsRam)
        osram_.fill(0u);
    dosram_.fill(0u);
    seqram_.fill(0u);
    mapperSeqRam_ = false;
    floppyMotorOn_ = false;
    for (VoiceCv& vc : voiceCv_)
        vc = VoiceCv{};
    fdcStatus_ = 0u;
    fdcTrack_ = 0u;
    fdcSector_ = 1u;
    fdcData_ = 0u;
    autotunePhase_ = 0u;
    midiOutHead_ = 0u;
    midiOutTail_ = 0u;
    midiOutCount_ = 0u;
    swi2Count_ = 0u;
    swi3Count_ = 0u;
    cvWriteCount_ = 0u;
    docWriteCount_ = 0u;
    txBTrace_.clear();

    // Keep IP2 = 0 when no cartridge is inserted ($8314 jumps $2000 if IP2==1 && $3FFF==$55).
    duart_.reset();
    duart_.setInputPort(cartRom_.empty() ? 0u : 0x04u);
    doc_.reset();
    kpc_.reset();
    refreshFastMemory();
    if (romLoaded_)
        cpu_.reset();
}

void Sq80Board::refreshFastMemory() noexcept {
    const size_t bank = static_cast<size_t>(duart_.bankSelect());
    uint8_t* seqBank = seqram_.data() + bank * kDosRamSize;
    uint8_t* dosBase = dosram_.data();
    uint8_t* midRam = mapperSeqRam_ ? seqBank : dosBase;
    const uint8_t* highBase = rom_.osHigh.data();
    const uint8_t* lowBank = rom_.osLow.data() + bank * 4096u;
    const uint8_t* highRom = romLoaded_ ? highBase : nullptr;
    const uint8_t* bankRom = romLoaded_ ? lowBank : nullptr;
    cpu_.setFastMemory(osram_.data(), static_cast<uint16_t>(kOsRamSize), highRom, 0x8000u, bankRom, midRam);
}

int Sq80Board::stepCycles(int cycles, bool turboMidi) noexcept {
    if (!romLoaded_ || cycles <= 0)
        return 0;
    int ran = 0;
    while (ran < cycles) {
        updateIrqLines();
        const uint16_t pc = cpu_.state().pc;
        if (pc == 0x82FFu)
            ++swi2Count_;
        if (pc == 0x8303u)
            ++swi3Count_;
        const int c = cpu_.step();
        duart_.stepCpuCycles(c, turboMidi);
        ran += c;
    }
    updateIrqLines();
    return ran;
}

bool Sq80Board::bootUntilReady(int maxMs) noexcept {
    if (!romLoaded_)
        return false;
    constexpr int kCyclesPerMs = 2000;
    for (int ms = 0; ms < maxMs; ++ms) {
        stepCycles(kCyclesPerMs, true);
        if (!kpc_.calibrated())
            continue;
        // Wait until the firmware displays the normal bank/patch page after calibration.
        const std::string l0 = kpc_.lineString(0);
        if (l0.find("INT") != std::string::npos || l0.find("BELTOM") != std::string::npos) {
            // Drain the remaining 1 byte/ms TXDB VFD line + $FA underline highlight command.
            stepCycles(kCyclesPerMs * 160, true);
            return true;
        }
    }
    return false;
}

void Sq80Board::setCartridge(const std::vector<uint8_t>& data) {
    cartRom_ = data;
    cartBank_ = 0;
    duart_.setInputPort(cartRom_.empty() ? 0u : 0x04u);
}

void Sq80Board::clearCartridge() noexcept {
    cartRom_.clear();
    cartBank_ = 0;
    duart_.setInputPort(0u);
}

void Sq80Board::readEditBuffer(uint8_t out102[102]) const noexcept {
    std::memcpy(out102, osram_.data() + kEditBufferAddr, 102u);
}

void Sq80Board::writeEditBuffer(const uint8_t in102[102]) noexcept {
    std::memcpy(osram_.data() + kEditBufferAddr, in102, 102u);
}

void Sq80Board::writeInternalBank(const uint8_t in4080[4080]) noexcept {
    std::memcpy(osram_.data() + kInternalPatchesAddr, in4080, 4080u);
    osram_[kColdBootMagicAddr + 0u] = 0x00u;
    osram_[kColdBootMagicAddr + 1u] = 0x01u;
    osram_[kColdBootMagicAddr + 2u] = 0x02u;
    osram_[kColdBootMagicAddr + 3u] = 0x03u;
}

bool Sq80Board::popMidiOut(uint8_t& out) noexcept {
    if (midiOutCount_ == 0u)
        return false;
    out = midiOut_[midiOutHead_];
    midiOutHead_ = (midiOutHead_ + 1u) % midiOut_.size();
    --midiOutCount_;
    return true;
}

void Sq80Board::pushMidiOut(uint8_t byte) noexcept {
    if (midiOutCount_ == midiOut_.size())
        return;
    midiOut_[midiOutTail_] = byte;
    midiOutTail_ = (midiOutTail_ + 1u) % midiOut_.size();
    ++midiOutCount_;
}

void Sq80Board::updateIrqLines() noexcept {
    // Never assert IRQ spuriously; DUART ISR & IMR == 0 hits SWI3 ($8563) and resets the CPU.
    cpu_.setIrq(duart_.irqAsserted());
}

uint8_t Sq80Board::readBus(uint16_t addr) noexcept {
    if (addr < 0x2000u)
        return osram_[addr];
    if (addr < 0x4000u) {
        if (cartRom_.empty())
            return 0xFFu;
        const size_t off = static_cast<size_t>(cartBank_) * kCartBankSize + static_cast<size_t>(addr - 0x2000u);
        return cartRom_[off % cartRom_.size()];
    }
    if (addr < 0x6000u) {
        const size_t local = static_cast<size_t>(addr - 0x4000u);
        if (mapperSeqRam_)
            return seqram_[static_cast<size_t>(duart_.bankSelect()) * kDosRamSize + local];
        return dosram_[local];
    }
    if (addr < 0x6400u)
        return doc_.read(static_cast<uint8_t>(addr & 0xFFu));
    if (addr < 0x6800u)
        return duart_.read(static_cast<uint8_t>(addr & 0x0Fu));
    if (addr < 0x6E00u)
        return 0xFFu;
    if (addr < 0x7000u)
        return readFdc(static_cast<uint8_t>(addr & 0x03u));
    if (addr < 0x8000u)
        return rom_.osLow[static_cast<size_t>(duart_.bankSelect()) * 4096u + static_cast<size_t>(addr - 0x7000u)];
    return rom_.osHigh[addr - 0x8000u];
}

void Sq80Board::writeBus(uint16_t addr, uint8_t val) noexcept {
    if (addr < 0x2000u) {
        osram_[addr] = val;
        return;
    }
    if (addr < 0x4000u)
        return;
    if (addr < 0x6000u) {
        const size_t local = static_cast<size_t>(addr - 0x4000u);
        if (mapperSeqRam_) {
            seqram_[static_cast<size_t>(duart_.bankSelect()) * kDosRamSize + local] = val;
            return;
        }
        dosram_[local] = val;
        return;
    }
    if (addr < 0x6400u) {
        ++docWriteCount_;
        doc_.write(static_cast<uint8_t>(addr & 0xFFu), val);
        return;
    }
    if (addr < 0x6800u) {
        duart_.write(static_cast<uint8_t>(addr & 0x0Fu), val);
        return;
    }
    if (addr < 0x6C00u) {
        writeCvMux(addr, val);
        return;
    }
    if (addr < 0x6E00u) {
        // Verified at $D800..$D840: D0 = 0 selects banked SEQRAM, D0 = 1 restores DOSRAM.
        mapperSeqRam_ = (val & 0x01u) == 0u;
        refreshFastMemory();
        return;
    }
    if (addr < 0x7000u) {
        writeFdc(static_cast<uint8_t>(addr & 0x03u), val);
        return;
    }
}

void Sq80Board::writeCvMux(uint16_t addr, uint8_t val) noexcept {
    // A7 controls the floppy motor latch ($687F on, $68FF off); ignore CV when A7=0.
    if ((addr & 0x0080u) == 0u) {
        floppyMotorOn_ = true;
        return;
    }
    const size_t v = static_cast<size_t>(addr & 0x0007u);
    const uint16_t strobe = static_cast<uint16_t>(addr & 0x0078u);
    // Active-low mux strobes verified at b1:$78C3 and $F19B..$F20E.
    if (strobe == 0x0070u) { voiceCv_[v].cutoff = val; ++cvWriteCount_; return; }
    if (strobe == 0x0068u) { voiceCv_[v].resonance = val; ++cvWriteCount_; return; }
    if (strobe == 0x0058u) { voiceCv_[v].pan = val; ++cvWriteCount_; return; }
    if (strobe == 0x0038u) { voiceCv_[v].vca = val; ++cvWriteCount_; return; }
    if (addr == 0x68FFu)
        floppyMotorOn_ = false;
}

uint8_t Sq80Board::readFdc(uint8_t reg) noexcept {
    switch (reg & 0x03u) {
        case 0u: return fdcStatus_;
        case 1u: return fdcTrack_;
        case 2u: return fdcSector_;
        case 3u: return fdcData_;
        default: return 0u;
    }
}

void Sq80Board::writeFdc(uint8_t reg, uint8_t val) noexcept {
    switch (reg & 0x03u) {
        case 0u:
            if ((val & 0xF0u) == 0x00u)
                fdcTrack_ = 0u;
            fdcStatus_ = (fdcTrack_ == 0u) ? 0x04u : 0x00u;
            return;
        case 1u: fdcTrack_ = val; return;
        case 2u: fdcSector_ = val; return;
        case 3u: fdcData_ = val; return;
        default: return;
    }
}

uint8_t Sq80Board::sampleAdc() noexcept {
    switch (duart_.bankSelect()) {
        case 0u: return adcDataSlider_;
        case 1u: return adcPedal_;
        case 2u: return adcPitchWheel_;
        case 3u: return adcModWheel_;
        case 4u: {
            // CEM3379 self-oscillation feedback so MASTER -> FILTER autotune converges quickly.
            uint32_t step = 0u;
            for (const VoiceCv& vc : voiceCv_) {
                if (vc.resonance >= 0xD0u)
                    step = std::max<uint32_t>(step, 16u + uint32_t(vc.cutoff) * 4u);
            }
            if (step == 0u)
                return 0x80u;
            autotunePhase_ += step;
            return ((autotunePhase_ & 0x200u) != 0u) ? 0xD8u : 0x28u;
        }
        case 5u:
            // Verified at $BBE7: CMPA #$19; BLS $BC07 (RTS); values <= $19 indicate healthy backup battery.
            return 0x10u;
        default:
            return 0x80u;
    }
}

uint8_t Sq80Board::cpuReadThunk(void* ctx, uint16_t addr) noexcept {
    return static_cast<Sq80Board*>(ctx)->readBus(addr);
}

void Sq80Board::cpuWriteThunk(void* ctx, uint16_t addr, uint8_t val) noexcept {
    static_cast<Sq80Board*>(ctx)->writeBus(addr, val);
}

void Sq80Board::duartTxAThunk(void* ctx, uint8_t byte) noexcept {
    static_cast<Sq80Board*>(ctx)->pushMidiOut(byte);
}

void Sq80Board::duartTxBThunk(void* ctx, uint8_t byte) noexcept {
    auto* self = static_cast<Sq80Board*>(ctx);
    if (self->traceTxB_)
        self->txBTrace_.push_back(byte);
    self->kpc_.onCpuTxByte(byte);
}

void Sq80Board::duartOpChangedThunk(void* ctx, uint8_t) noexcept {
    static_cast<Sq80Board*>(ctx)->refreshFastMemory();
}

uint8_t Sq80Board::docAdcThunk(void* ctx) noexcept {
    return static_cast<Sq80Board*>(ctx)->sampleAdc();
}

void Sq80Board::kpcSendThunk(void* ctx, uint8_t byte) noexcept {
    static_cast<Sq80Board*>(ctx)->duart_.enqueueRxB(byte);
}

} // namespace sq80
