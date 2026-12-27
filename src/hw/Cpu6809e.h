// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>

namespace sq80 {

// Standalone, clean-room Motorola MC6809E CPU emulator with zero framework dependencies.
class Cpu6809e {
public:
    static constexpr uint8_t kCcC = 0x01u;
    static constexpr uint8_t kCcV = 0x02u;
    static constexpr uint8_t kCcZ = 0x04u;
    static constexpr uint8_t kCcN = 0x08u;
    static constexpr uint8_t kCcI = 0x10u;
    static constexpr uint8_t kCcH = 0x20u;
    static constexpr uint8_t kCcF = 0x40u;
    static constexpr uint8_t kCcE = 0x80u;

    struct Bus {
        void* ctx = nullptr;
        uint8_t (*read)(void* ctx, uint16_t addr) = nullptr;
        void (*write)(void* ctx, uint16_t addr, uint8_t val) = nullptr;
    };

    struct State {
        uint8_t a = 0;
        uint8_t b = 0;
        uint8_t dp = 0;
        uint8_t cc = kCcI | kCcF;
        uint16_t x = 0;
        uint16_t y = 0;
        uint16_t u = 0;
        uint16_t s = 0;
        uint16_t pc = 0;
        bool irqLine = false;
        bool firqLine = false;
        bool nmiLine = false;
        bool nmiLatched = false;
        bool nmiArmed = false;
        bool syncWait = false;
        bool cwaiWait = false;
    };

    Cpu6809e() noexcept = default;
    explicit Cpu6809e(Bus bus) noexcept : bus_(bus) {}

    void setBus(Bus bus) noexcept { bus_ = bus; }
    void setFastMemory(uint8_t* lowRam0000, uint16_t lowRamSize,
                       const uint8_t* highRom, uint16_t highRomBase,
                       const uint8_t* bankRom7000 = nullptr,
                       uint8_t* midRam4000 = nullptr) noexcept {
        fastLowRam_ = lowRam0000;
        fastLowRamSize_ = (lowRam0000 != nullptr) ? lowRamSize : 0u;
        fastHighRom_ = highRom;
        fastHighRomBase_ = highRomBase;
        fastBank7000_ = bankRom7000;
        fastMidRam4000_ = midRam4000;
    }
    void setFastBanks(const uint8_t* bankRom7000, uint8_t* midRam4000 = nullptr) noexcept {
        fastBank7000_ = bankRom7000;
        fastMidRam4000_ = midRam4000;
    }
    void reset() noexcept;

    void setIrq(bool asserted) noexcept { st_.irqLine = asserted; }
    void setFirq(bool asserted) noexcept { st_.firqLine = asserted; }
    void setNmi(bool asserted) noexcept;

    // Executes one instruction or services one pending interrupt; returns E-clock cycles consumed.
    int step() noexcept;

    State& state() noexcept { return st_; }
    const State& state() const noexcept { return st_; }

    uint16_t d() const noexcept { return static_cast<uint16_t>((uint16_t(st_.a) << 8) | st_.b); }
    void setD(uint16_t v) noexcept {
        st_.a = static_cast<uint8_t>(v >> 8);
        st_.b = static_cast<uint8_t>(v & 0xFFu);
    }

    uint64_t totalCycles() const noexcept { return totalCycles_; }

private:
    uint8_t rd(uint16_t addr) const noexcept {
        if (fastHighRom_ != nullptr && addr >= fastHighRomBase_)
            return fastHighRom_[addr - fastHighRomBase_];
        if (addr < fastLowRamSize_)
            return fastLowRam_[addr];
        if (fastBank7000_ != nullptr && (addr & 0xF000u) == 0x7000u)
            return fastBank7000_[addr & 0x0FFFu];
        if (fastMidRam4000_ != nullptr && (addr & 0xE000u) == 0x4000u)
            return fastMidRam4000_[addr & 0x1FFFu];
        if (bus_.read != nullptr)
            return bus_.read(bus_.ctx, addr);
        return 0xFFu;
    }

    void wr(uint16_t addr, uint8_t val) const noexcept {
        if (addr < fastLowRamSize_) {
            fastLowRam_[addr] = val;
            return;
        }
        if (fastMidRam4000_ != nullptr && (addr & 0xE000u) == 0x4000u) {
            fastMidRam4000_[addr & 0x1FFFu] = val;
            return;
        }
        if (fastHighRom_ != nullptr && addr >= fastHighRomBase_)
            return;
        if (fastBank7000_ != nullptr && (addr & 0xF000u) == 0x7000u)
            return;
        if (bus_.write != nullptr)
            bus_.write(bus_.ctx, addr, val);
    }

    uint16_t rd16(uint16_t addr) const noexcept;
    void wr16(uint16_t addr, uint16_t val) const noexcept;

    uint8_t fetch8() noexcept {
        const uint8_t v = rd(st_.pc);
        st_.pc = static_cast<uint16_t>(st_.pc + 1u);
        return v;
    }

    uint16_t fetch16() noexcept {
        const uint16_t hi = fetch8();
        const uint16_t lo = fetch8();
        return static_cast<uint16_t>((hi << 8) | lo);
    }
    uint16_t eaDirect() noexcept;
    uint16_t eaIndexed(int& extraCycles) noexcept;
    uint16_t eaExtended() noexcept { return fetch16(); }
    uint16_t resolveEa(uint8_t op, int& extraCycles) noexcept;

    void push8(uint16_t& sp, uint8_t val) const noexcept;
    void push16(uint16_t& sp, uint16_t val) const noexcept;
    uint8_t pull8(uint16_t& sp) const noexcept;
    uint16_t pull16(uint16_t& sp) const noexcept;
    void pushAllS() noexcept;
    int pushRegs(uint16_t& sp, uint16_t otherSp, uint8_t mask) const noexcept;
    int pullRegs(uint16_t& sp, uint16_t& otherSp, uint8_t mask, bool isPulu) noexcept;

    void setNz8(uint8_t v) noexcept;
    void setNz16(uint16_t v) noexcept;
    bool testCond(uint8_t cond) const noexcept;

    uint8_t opAdd8(uint8_t a, uint8_t b, uint8_t cin) noexcept;
    uint8_t opSub8(uint8_t a, uint8_t b, uint8_t cin) noexcept;
    uint16_t opAdd16(uint16_t a, uint16_t b) noexcept;
    uint16_t opSub16(uint16_t a, uint16_t b) noexcept;
    uint8_t opUnary8(uint8_t lowNib, uint8_t v) noexcept;
    int execUnaryMem(uint8_t op, uint16_t ea, int baseCycles) noexcept;
    void execAlu8(uint8_t& reg, uint8_t lowNib, uint8_t m) noexcept;
    int execAlu8Page1(uint8_t op) noexcept;
    int execAlu16AndLdSt(uint8_t op) noexcept;
    int execTfrExg(bool isExg) noexcept;
    uint16_t readTfrReg(uint8_t code) const noexcept;
    void writeTfrReg(uint8_t code, uint16_t val) noexcept;
    void execDaa() noexcept;
    int execPage2() noexcept;
    int execPage3() noexcept;
    int serviceInterrupts() noexcept;
    void enterInterrupt(uint16_t vector, uint8_t maskBits, bool entire) noexcept;
    int execControlOp(uint8_t op) noexcept;

    Bus bus_{};
    uint8_t* fastLowRam_ = nullptr;
    uint16_t fastLowRamSize_ = 0u;
    const uint8_t* fastHighRom_ = nullptr;
    uint16_t fastHighRomBase_ = 0x8000u;
    const uint8_t* fastBank7000_ = nullptr;
    uint8_t* fastMidRam4000_ = nullptr;
    State st_{};
    uint64_t totalCycles_ = 0;
};

} // namespace sq80
