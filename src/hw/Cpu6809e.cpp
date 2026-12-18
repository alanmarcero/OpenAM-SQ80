// SPDX-License-Identifier: MPL-2.0
#include "hw/Cpu6809e.h"

namespace sq80 {

namespace {

constexpr uint16_t kVecSwi3 = 0xFFF2u;
constexpr uint16_t kVecSwi2 = 0xFFF4u;
constexpr uint16_t kVecFirq = 0xFFF6u;
constexpr uint16_t kVecIrq = 0xFFF8u;
constexpr uint16_t kVecSwi = 0xFFFAu;
constexpr uint16_t kVecNmi = 0xFFFCu;
constexpr uint16_t kVecReset = 0xFFFEu;

inline bool is16BitTfrCode(uint8_t code) noexcept {
    return (code & 0x08u) == 0u;
}

inline int8_t signExtend5(uint8_t v) noexcept {
    return static_cast<int8_t>((v & 0x10u) ? (v | 0xE0u) : (v & 0x0Fu));
}

} // namespace

void Cpu6809e::reset() noexcept {
    st_ = State{};
    st_.cc = static_cast<uint8_t>(kCcI | kCcF);
    st_.dp = 0u;
    st_.pc = (bus_.read != nullptr) ? rd16(kVecReset) : 0u;
    totalCycles_ = 0u;
}

void Cpu6809e::setNmi(bool asserted) noexcept {
    if (asserted && !st_.nmiLine && st_.nmiArmed)
        st_.nmiLatched = true;
    st_.nmiLine = asserted;
}

uint16_t Cpu6809e::rd16(uint16_t addr) const noexcept {
    const uint16_t hi = rd(addr);
    const uint16_t lo = rd(static_cast<uint16_t>(addr + 1u));
    return static_cast<uint16_t>((hi << 8) | lo);
}

void Cpu6809e::wr16(uint16_t addr, uint16_t val) const noexcept {
    wr(addr, static_cast<uint8_t>(val >> 8));
    wr(static_cast<uint16_t>(addr + 1u), static_cast<uint8_t>(val & 0xFFu));
}

uint8_t Cpu6809e::fetch8() noexcept {
    const uint8_t v = rd(st_.pc);
    st_.pc = static_cast<uint16_t>(st_.pc + 1u);
    return v;
}

uint16_t Cpu6809e::fetch16() noexcept {
    const uint16_t hi = fetch8();
    const uint16_t lo = fetch8();
    return static_cast<uint16_t>((hi << 8) | lo);
}

uint16_t Cpu6809e::eaDirect() noexcept {
    return static_cast<uint16_t>((uint16_t(st_.dp) << 8) | fetch8());
}

uint16_t Cpu6809e::eaIndexed(int& extraCycles) noexcept {
    const uint8_t pb = fetch8();
    uint16_t* regs[4] = {&st_.x, &st_.y, &st_.u, &st_.s};
    uint16_t& r = *regs[(pb >> 5) & 3u];

    if ((pb & 0x80u) == 0u) {
        extraCycles += 1;
        return static_cast<uint16_t>(r + signExtend5(pb));
    }

    const bool indirect = (pb & 0x10u) != 0u;
    uint16_t ea = 0u;
    switch (pb & 0x0Fu) {
        case 0x0u: ea = r; r = static_cast<uint16_t>(r + 1u); extraCycles += 2; break;
        case 0x1u: ea = r; r = static_cast<uint16_t>(r + 2u); extraCycles += 3; break;
        case 0x2u: r = static_cast<uint16_t>(r - 1u); ea = r; extraCycles += 2; break;
        case 0x3u: r = static_cast<uint16_t>(r - 2u); ea = r; extraCycles += 3; break;
        case 0x4u: ea = r; break;
        case 0x5u: ea = static_cast<uint16_t>(r + static_cast<int8_t>(st_.b)); extraCycles += 1; break;
        case 0x6u: ea = static_cast<uint16_t>(r + static_cast<int8_t>(st_.a)); extraCycles += 1; break;
        case 0x8u: ea = static_cast<uint16_t>(r + static_cast<int8_t>(fetch8())); extraCycles += 1; break;
        case 0x9u: ea = static_cast<uint16_t>(r + static_cast<int16_t>(fetch16())); extraCycles += 4; break;
        case 0xBu: ea = static_cast<uint16_t>(r + static_cast<int16_t>(d())); extraCycles += 4; break;
        case 0xCu: {
            const int8_t off = static_cast<int8_t>(fetch8());
            ea = static_cast<uint16_t>(st_.pc + off);
            extraCycles += 1;
            break;
        }
        case 0xDu: {
            const int16_t off = static_cast<int16_t>(fetch16());
            ea = static_cast<uint16_t>(st_.pc + off);
            extraCycles += 5;
            break;
        }
        case 0xFu:
            ea = fetch16();
            extraCycles += 2;
            break;
        default:
            ea = r;
            break;
    }

    if (indirect) {
        ea = rd16(ea);
        extraCycles += 3;
    }
    return ea;
}

uint16_t Cpu6809e::resolveEa(uint8_t op, int& extraCycles) noexcept {
    switch ((op >> 4) & 0x03u) {
        case 1u: extraCycles += 2; return eaDirect();
        case 2u: extraCycles += 2; return eaIndexed(extraCycles);
        case 3u: extraCycles += 3; return eaExtended();
        default: return 0u;
    }
}

void Cpu6809e::push8(uint16_t& sp, uint8_t val) const noexcept {
    sp = static_cast<uint16_t>(sp - 1u);
    wr(sp, val);
}

void Cpu6809e::push16(uint16_t& sp, uint16_t val) const noexcept {
    push8(sp, static_cast<uint8_t>(val & 0xFFu));
    push8(sp, static_cast<uint8_t>(val >> 8));
}

uint8_t Cpu6809e::pull8(uint16_t& sp) const noexcept {
    const uint8_t v = rd(sp);
    sp = static_cast<uint16_t>(sp + 1u);
    return v;
}

uint16_t Cpu6809e::pull16(uint16_t& sp) const noexcept {
    const uint16_t hi = pull8(sp);
    const uint16_t lo = pull8(sp);
    return static_cast<uint16_t>((hi << 8) | lo);
}

void Cpu6809e::pushAllS() noexcept {
    push16(st_.s, st_.pc);
    push16(st_.s, st_.u);
    push16(st_.s, st_.y);
    push16(st_.s, st_.x);
    push8(st_.s, st_.dp);
    push8(st_.s, st_.b);
    push8(st_.s, st_.a);
    push8(st_.s, st_.cc);
}

int Cpu6809e::pushRegs(uint16_t& sp, uint16_t otherSp, uint8_t mask) const noexcept {
    int pushed = 0;
    if ((mask & 0x80u) != 0u) { push16(sp, st_.pc); pushed += 2; }
    if ((mask & 0x40u) != 0u) { push16(sp, otherSp); pushed += 2; }
    if ((mask & 0x20u) != 0u) { push16(sp, st_.y); pushed += 2; }
    if ((mask & 0x10u) != 0u) { push16(sp, st_.x); pushed += 2; }
    if ((mask & 0x08u) != 0u) { push8(sp, st_.dp); pushed += 1; }
    if ((mask & 0x04u) != 0u) { push8(sp, st_.b); pushed += 1; }
    if ((mask & 0x02u) != 0u) { push8(sp, st_.a); pushed += 1; }
    if ((mask & 0x01u) != 0u) { push8(sp, st_.cc); pushed += 1; }
    return 5 + pushed;
}

int Cpu6809e::pullRegs(uint16_t& sp, uint16_t& otherSp, uint8_t mask, bool isPulu) noexcept {
    int pulled = 0;
    if ((mask & 0x01u) != 0u) { st_.cc = pull8(sp); pulled += 1; }
    if ((mask & 0x02u) != 0u) { st_.a = pull8(sp); pulled += 1; }
    if ((mask & 0x04u) != 0u) { st_.b = pull8(sp); pulled += 1; }
    if ((mask & 0x08u) != 0u) { st_.dp = pull8(sp); pulled += 1; }
    if ((mask & 0x10u) != 0u) { st_.x = pull16(sp); pulled += 2; }
    if ((mask & 0x20u) != 0u) { st_.y = pull16(sp); pulled += 2; }
    if ((mask & 0x40u) != 0u) {
        otherSp = pull16(sp);
        if (isPulu)
            st_.nmiArmed = true;
        pulled += 2;
    }
    if ((mask & 0x80u) != 0u) { st_.pc = pull16(sp); pulled += 2; }
    return 5 + pulled;
}

void Cpu6809e::setNz8(uint8_t v) noexcept {
    st_.cc &= static_cast<uint8_t>(~(kCcN | kCcZ));
    if ((v & 0x80u) != 0u) st_.cc |= kCcN;
    if (v == 0u) st_.cc |= kCcZ;
}

void Cpu6809e::setNz16(uint16_t v) noexcept {
    st_.cc &= static_cast<uint8_t>(~(kCcN | kCcZ));
    if ((v & 0x8000u) != 0u) st_.cc |= kCcN;
    if (v == 0u) st_.cc |= kCcZ;
}

bool Cpu6809e::testCond(uint8_t cond) const noexcept {
    const bool c = (st_.cc & kCcC) != 0u;
    const bool v = (st_.cc & kCcV) != 0u;
    const bool z = (st_.cc & kCcZ) != 0u;
    const bool n = (st_.cc & kCcN) != 0u;
    switch (cond & 0x0Fu) {
        case 0x0u: return true;
        case 0x1u: return false;
        case 0x2u: return !(c || z);
        case 0x3u: return c || z;
        case 0x4u: return !c;
        case 0x5u: return c;
        case 0x6u: return !z;
        case 0x7u: return z;
        case 0x8u: return !v;
        case 0x9u: return v;
        case 0xAu: return !n;
        case 0xBu: return n;
        case 0xCu: return n == v;
        case 0xDu: return n != v;
        case 0xEu: return !(z || (n != v));
        case 0xFu: return z || (n != v);
        default: return false;
    }
}

uint8_t Cpu6809e::opAdd8(uint8_t a, uint8_t b, uint8_t cin) noexcept {
    const uint32_t res = uint32_t(a) + uint32_t(b) + uint32_t(cin);
    const uint8_t r8 = static_cast<uint8_t>(res & 0xFFu);
    st_.cc &= static_cast<uint8_t>(~(kCcH | kCcN | kCcZ | kCcV | kCcC));
    if (((a ^ b ^ res) & 0x10u) != 0u) st_.cc |= kCcH;
    if ((res & 0x100u) != 0u) st_.cc |= kCcC;
    if (((~(a ^ b) & (a ^ res)) & 0x80u) != 0u) st_.cc |= kCcV;
    setNz8(r8);
    return r8;
}

uint8_t Cpu6809e::opSub8(uint8_t a, uint8_t b, uint8_t cin) noexcept {
    const uint32_t res = uint32_t(a) - uint32_t(b) - uint32_t(cin);
    const uint8_t r8 = static_cast<uint8_t>(res & 0xFFu);
    st_.cc &= static_cast<uint8_t>(~(kCcN | kCcZ | kCcV | kCcC));
    if ((res & 0x100u) != 0u) st_.cc |= kCcC;
    if ((((a ^ b) & (a ^ res)) & 0x80u) != 0u) st_.cc |= kCcV;
    setNz8(r8);
    return r8;
}

uint16_t Cpu6809e::opAdd16(uint16_t a, uint16_t b) noexcept {
    const uint32_t res = uint32_t(a) + uint32_t(b);
    const uint16_t r16 = static_cast<uint16_t>(res & 0xFFFFu);
    st_.cc &= static_cast<uint8_t>(~(kCcN | kCcZ | kCcV | kCcC));
    if ((res & 0x10000u) != 0u) st_.cc |= kCcC;
    if (((~(a ^ b) & (a ^ res)) & 0x8000u) != 0u) st_.cc |= kCcV;
    setNz16(r16);
    return r16;
}

uint16_t Cpu6809e::opSub16(uint16_t a, uint16_t b) noexcept {
    const uint32_t res = uint32_t(a) - uint32_t(b);
    const uint16_t r16 = static_cast<uint16_t>(res & 0xFFFFu);
    st_.cc &= static_cast<uint8_t>(~(kCcN | kCcZ | kCcV | kCcC));
    if ((res & 0x10000u) != 0u) st_.cc |= kCcC;
    if ((((a ^ b) & (a ^ res)) & 0x8000u) != 0u) st_.cc |= kCcV;
    setNz16(r16);
    return r16;
}

uint8_t Cpu6809e::opUnary8(uint8_t lowNib, uint8_t v) noexcept {
    const uint8_t oldC = (st_.cc & kCcC) ? 1u : 0u;
    switch (lowNib) {
        case 0x0u: { // NEG
            const uint8_t r = static_cast<uint8_t>(0u - v);
            st_.cc &= static_cast<uint8_t>(~(kCcV | kCcC));
            if (v == 0x80u) st_.cc |= kCcV;
            if (v != 0x00u) st_.cc |= kCcC;
            setNz8(r);
            return r;
        }
        case 0x3u: { // COM
            const uint8_t r = static_cast<uint8_t>(~v);
            st_.cc = static_cast<uint8_t>((st_.cc & ~kCcV) | kCcC);
            setNz8(r);
            return r;
        }
        case 0x4u: { // LSR
            const uint8_t r = static_cast<uint8_t>(v >> 1);
            st_.cc &= static_cast<uint8_t>(~kCcC);
            if ((v & 1u) != 0u) st_.cc |= kCcC;
            setNz8(r);
            return r;
        }
        case 0x6u: { // ROR
            const uint8_t r = static_cast<uint8_t>((v >> 1) | (oldC << 7));
            st_.cc &= static_cast<uint8_t>(~kCcC);
            if ((v & 1u) != 0u) st_.cc |= kCcC;
            setNz8(r);
            return r;
        }
        case 0x7u: { // ASR
            const uint8_t r = static_cast<uint8_t>((v >> 1) | (v & 0x80u));
            st_.cc &= static_cast<uint8_t>(~kCcC);
            if ((v & 1u) != 0u) st_.cc |= kCcC;
            setNz8(r);
            return r;
        }
        case 0x8u: { // ASL / LSL
            const uint8_t r = static_cast<uint8_t>(v << 1);
            st_.cc &= static_cast<uint8_t>(~(kCcV | kCcC));
            if ((v & 0x80u) != 0u) st_.cc |= kCcC;
            if ((((v >> 7) ^ (v >> 6)) & 1u) != 0u) st_.cc |= kCcV;
            setNz8(r);
            return r;
        }
        case 0x9u: { // ROL
            const uint8_t r = static_cast<uint8_t>((v << 1) | oldC);
            st_.cc &= static_cast<uint8_t>(~(kCcV | kCcC));
            if ((v & 0x80u) != 0u) st_.cc |= kCcC;
            if ((((v >> 7) ^ (v >> 6)) & 1u) != 0u) st_.cc |= kCcV;
            setNz8(r);
            return r;
        }
        case 0xAu: { // DEC
            const uint8_t r = static_cast<uint8_t>(v - 1u);
            st_.cc &= static_cast<uint8_t>(~kCcV);
            if (v == 0x80u) st_.cc |= kCcV;
            setNz8(r);
            return r;
        }
        case 0xCu: { // INC
            const uint8_t r = static_cast<uint8_t>(v + 1u);
            st_.cc &= static_cast<uint8_t>(~kCcV);
            if (v == 0x7Fu) st_.cc |= kCcV;
            setNz8(r);
            return r;
        }
        case 0xDu: // TST
            st_.cc &= static_cast<uint8_t>(~kCcV);
            setNz8(v);
            return v;
        case 0xFu: // CLR
            st_.cc = static_cast<uint8_t>((st_.cc & ~(kCcN | kCcV | kCcC)) | kCcZ);
            return 0u;
        default:
            return v;
    }
}

int Cpu6809e::execUnaryMem(uint8_t op, uint16_t ea, int baseCycles) noexcept {
    const uint8_t low = static_cast<uint8_t>(op & 0x0Fu);
    if (low == 0xEu) {
        st_.pc = ea;
        return baseCycles - 3;
    }
    if (low == 0xDu) {
        opUnary8(low, rd(ea));
        return baseCycles;
    }
    if (low == 0xFu) {
        (void)rd(ea);
        wr(ea, opUnary8(low, 0u));
        return baseCycles;
    }
    const uint8_t res = opUnary8(low, rd(ea));
    wr(ea, res);
    return baseCycles;
}

void Cpu6809e::execAlu8(uint8_t& reg, uint8_t lowNib, uint8_t m) noexcept {
    const uint8_t cin = (st_.cc & kCcC) ? 1u : 0u;
    switch (lowNib) {
        case 0x0u: reg = opSub8(reg, m, 0u); return;
        case 0x1u: (void)opSub8(reg, m, 0u); return;
        case 0x2u: reg = opSub8(reg, m, cin); return;
        case 0x4u: reg = static_cast<uint8_t>(reg & m); st_.cc &= static_cast<uint8_t>(~kCcV); setNz8(reg); return;
        case 0x5u: st_.cc &= static_cast<uint8_t>(~kCcV); setNz8(static_cast<uint8_t>(reg & m)); return;
        case 0x6u: reg = m; st_.cc &= static_cast<uint8_t>(~kCcV); setNz8(reg); return;
        case 0x8u: reg = static_cast<uint8_t>(reg ^ m); st_.cc &= static_cast<uint8_t>(~kCcV); setNz8(reg); return;
        case 0x9u: reg = opAdd8(reg, m, cin); return;
        case 0xAu: reg = static_cast<uint8_t>(reg | m); st_.cc &= static_cast<uint8_t>(~kCcV); setNz8(reg); return;
        case 0xBu: reg = opAdd8(reg, m, 0u); return;
        default: return;
    }
}

int Cpu6809e::execAlu8Page1(uint8_t op) noexcept {
    const uint8_t mode = static_cast<uint8_t>((op >> 4) & 0x03u);
    const uint8_t low = static_cast<uint8_t>(op & 0x0Fu);
    uint8_t& reg = (op < 0xC0u) ? st_.a : st_.b;

    if (low == 0x7u) { // STA / STB
        if (mode == 0u)
            return 2;
        int extra = 0;
        const uint16_t ea = resolveEa(op, extra);
        wr(ea, reg);
        st_.cc &= static_cast<uint8_t>(~kCcV);
        setNz8(reg);
        return 2 + extra;
    }

    if (mode == 0u) {
        execAlu8(reg, low, fetch8());
        return 2;
    }
    int extra = 0;
    const uint16_t ea = resolveEa(op, extra);
    execAlu8(reg, low, rd(ea));
    return 2 + extra;
}

int Cpu6809e::execAlu16AndLdSt(uint8_t op) noexcept {
    const uint8_t mode = static_cast<uint8_t>((op >> 4) & 0x03u);
    const uint8_t low = static_cast<uint8_t>(op & 0x0Fu);
    const bool upper = (op >= 0xC0u);

    if (op == 0x8Du) { // BSR
        const int8_t off = static_cast<int8_t>(fetch8());
        push16(st_.s, st_.pc);
        st_.pc = static_cast<uint16_t>(st_.pc + off);
        return 7;
    }
    if (low == 0xDu && !upper) { // JSR
        int extra = 0;
        const uint16_t ea = resolveEa(op, extra);
        push16(st_.s, st_.pc);
        st_.pc = ea;
        return 5 + extra;
    }
    if (low == 0xDu && upper && mode != 0u) { // STD
        int extra = 0;
        const uint16_t ea = resolveEa(op, extra);
        const uint16_t v = d();
        wr16(ea, v);
        st_.cc &= static_cast<uint8_t>(~kCcV);
        setNz16(v);
        return 3 + extra;
    }
    if (low == 0xFu && mode != 0u) { // STX / STU
        int extra = 0;
        const uint16_t ea = resolveEa(op, extra);
        const uint16_t v = upper ? st_.u : st_.x;
        wr16(ea, v);
        st_.cc &= static_cast<uint8_t>(~kCcV);
        setNz16(v);
        return 3 + extra;
    }

    int extra = 0;
    const uint16_t val = (mode == 0u) ? fetch16() : rd16(resolveEa(op, extra));
    const int cyc = (mode == 0u) ? 4 : (4 + extra);

    if (low == 0x3u && !upper) { setD(opSub16(d(), val)); return cyc; }
    if (low == 0x3u && upper) { setD(opAdd16(d(), val)); return cyc; }
    if (low == 0xCu && !upper) { (void)opSub16(st_.x, val); return cyc; }
    if (low == 0xCu && upper) { setD(val); st_.cc &= static_cast<uint8_t>(~kCcV); setNz16(val); return cyc - 1; }
    if (low == 0xEu && !upper) { st_.x = val; st_.cc &= static_cast<uint8_t>(~kCcV); setNz16(val); return cyc - 1; }
    if (low == 0xEu && upper) { st_.u = val; st_.cc &= static_cast<uint8_t>(~kCcV); setNz16(val); return cyc - 1; }
    return 2;
}

uint16_t Cpu6809e::readTfrReg(uint8_t code) const noexcept {
    switch (code & 0x0Fu) {
        case 0x0u: return d();
        case 0x1u: return st_.x;
        case 0x2u: return st_.y;
        case 0x3u: return st_.u;
        case 0x4u: return st_.s;
        case 0x5u: return st_.pc;
        case 0x8u: return static_cast<uint16_t>(0xFF00u | st_.a);
        case 0x9u: return static_cast<uint16_t>(0xFF00u | st_.b);
        case 0xAu: return static_cast<uint16_t>(0xFF00u | st_.cc);
        case 0xBu: return static_cast<uint16_t>(0xFF00u | st_.dp);
        default: return 0xFFFFu;
    }
}

void Cpu6809e::writeTfrReg(uint8_t code, uint16_t val) noexcept {
    const uint8_t lo = static_cast<uint8_t>(val & 0xFFu);
    switch (code & 0x0Fu) {
        case 0x0u: setD(val); return;
        case 0x1u: st_.x = val; return;
        case 0x2u: st_.y = val; return;
        case 0x3u: st_.u = val; return;
        case 0x4u: st_.s = val; st_.nmiArmed = true; return;
        case 0x5u: st_.pc = val; return;
        case 0x8u: st_.a = lo; return;
        case 0x9u: st_.b = lo; return;
        case 0xAu: st_.cc = lo; return;
        case 0xBu: st_.dp = lo; return;
        default: return;
    }
}

int Cpu6809e::execTfrExg(bool isExg) noexcept {
    const uint8_t pb = fetch8();
    const uint8_t src = static_cast<uint8_t>((pb >> 4) & 0x0Fu);
    const uint8_t dst = static_cast<uint8_t>(pb & 0x0Fu);
    uint16_t sv = readTfrReg(src);
    uint16_t dv = readTfrReg(dst);
    // On real MC6809E, 8-to-16 transfers pull the upper byte to 0xFF (handled by readTfrReg).
    if (!is16BitTfrCode(src) && is16BitTfrCode(dst))
        sv |= 0xFF00u;
    if (!is16BitTfrCode(dst) && is16BitTfrCode(src))
        dv |= 0xFF00u;
    writeTfrReg(dst, sv);
    if (isExg) {
        writeTfrReg(src, dv);
        return 8;
    }
    return 6;
}

void Cpu6809e::execDaa() noexcept {
    const uint8_t hi = static_cast<uint8_t>(st_.a >> 4);
    const uint8_t lo = static_cast<uint8_t>(st_.a & 0x0Fu);
    uint8_t cf = 0u;
    if ((st_.cc & kCcH) != 0u || lo > 9u)
        cf |= 0x06u;
    if ((st_.cc & kCcC) != 0u || hi > 9u || (hi > 8u && lo > 9u))
        cf |= 0x60u;
    const uint16_t res = static_cast<uint16_t>(uint16_t(st_.a) + cf);
    st_.a = static_cast<uint8_t>(res & 0xFFu);
    if ((res & 0x100u) != 0u)
        st_.cc |= kCcC;
    st_.cc &= static_cast<uint8_t>(~kCcV);
    setNz8(st_.a);
}

void Cpu6809e::enterInterrupt(uint16_t vector, uint8_t maskBits, bool entire) noexcept {
    if (!st_.cwaiWait) {
        if (entire) {
            st_.cc |= kCcE;
            pushAllS();
        }
        if (!entire) {
            st_.cc &= static_cast<uint8_t>(~kCcE);
            push16(st_.s, st_.pc);
            push8(st_.s, st_.cc);
        }
    }
    st_.cwaiWait = false;
    st_.syncWait = false;
    st_.cc |= maskBits;
    st_.pc = rd16(vector);
}

int Cpu6809e::serviceInterrupts() noexcept {
    const bool anyLine = st_.nmiLatched || st_.firqLine || st_.irqLine;
    if (st_.syncWait && anyLine)
        st_.syncWait = false;

    if (st_.nmiLatched) {
        st_.nmiLatched = false;
        const bool wasCwai = st_.cwaiWait;
        enterInterrupt(kVecNmi, static_cast<uint8_t>(kCcI | kCcF), true);
        return wasCwai ? 7 : 19;
    }
    if (st_.firqLine && (st_.cc & kCcF) == 0u) {
        const bool wasCwai = st_.cwaiWait;
        enterInterrupt(kVecFirq, static_cast<uint8_t>(kCcI | kCcF), false);
        return wasCwai ? 7 : 10;
    }
    if (st_.irqLine && (st_.cc & kCcI) == 0u) {
        const bool wasCwai = st_.cwaiWait;
        enterInterrupt(kVecIrq, kCcI, true);
        return wasCwai ? 7 : 19;
    }
    if (st_.syncWait || st_.cwaiWait)
        return 1;
    return 0;
}

int Cpu6809e::execPage2() noexcept {
    const uint8_t op = fetch8();
    if (op >= 0x21u && op <= 0x2Fu) {
        const int16_t off = static_cast<int16_t>(fetch16());
        if (testCond(op)) {
            st_.pc = static_cast<uint16_t>(st_.pc + off);
            return 6;
        }
        return 5;
    }
    if (op == 0x3Fu) { // SWI2
        enterInterrupt(kVecSwi2, 0u, true);
        return 20;
    }

    const uint8_t mode = static_cast<uint8_t>((op >> 4) & 0x03u);
    int extra = 0;
    if (op == 0x9Fu || op == 0xAFu || op == 0xBFu) { // STY
        const uint16_t ea = resolveEa(op, extra);
        wr16(ea, st_.y);
        st_.cc &= static_cast<uint8_t>(~kCcV);
        setNz16(st_.y);
        return 4 + extra;
    }
    if (op == 0xDFu || op == 0xEFu || op == 0xFFu) { // STS
        const uint16_t ea = resolveEa(op, extra);
        wr16(ea, st_.s);
        st_.cc &= static_cast<uint8_t>(~kCcV);
        setNz16(st_.s);
        return 4 + extra;
    }
    if (op == 0x83u || op == 0x93u || op == 0xA3u || op == 0xB3u) { // CMPD
        const uint16_t val = (mode == 0u) ? fetch16() : rd16(resolveEa(op, extra));
        (void)opSub16(d(), val);
        return 5 + extra;
    }
    if (op == 0x8Cu || op == 0x9Cu || op == 0xACu || op == 0xBCu) { // CMPY
        const uint16_t val = (mode == 0u) ? fetch16() : rd16(resolveEa(op, extra));
        (void)opSub16(st_.y, val);
        return 5 + extra;
    }
    if (op == 0x8Eu || op == 0x9Eu || op == 0xAEu || op == 0xBEu) { // LDY
        st_.y = (mode == 0u) ? fetch16() : rd16(resolveEa(op, extra));
        st_.cc &= static_cast<uint8_t>(~kCcV);
        setNz16(st_.y);
        return 4 + extra;
    }
    if (op == 0xCEu || op == 0xDEu || op == 0xEEu || op == 0xFEu) { // LDS
        st_.s = (mode == 0u) ? fetch16() : rd16(resolveEa(op, extra));
        st_.nmiArmed = true;
        st_.cc &= static_cast<uint8_t>(~kCcV);
        setNz16(st_.s);
        return 4 + extra;
    }
    return 2;
}

int Cpu6809e::execPage3() noexcept {
    const uint8_t op = fetch8();
    if (op == 0x3Fu) { // SWI3
        enterInterrupt(kVecSwi3, 0u, true);
        return 20;
    }
    const uint8_t mode = static_cast<uint8_t>((op >> 4) & 0x03u);
    int extra = 0;
    if (op == 0x83u || op == 0x93u || op == 0xA3u || op == 0xB3u) { // CMPU
        const uint16_t val = (mode == 0u) ? fetch16() : rd16(resolveEa(op, extra));
        (void)opSub16(st_.u, val);
        return 5 + extra;
    }
    if (op == 0x8Cu || op == 0x9Cu || op == 0xACu || op == 0xBCu) { // CMPS
        const uint16_t val = (mode == 0u) ? fetch16() : rd16(resolveEa(op, extra));
        (void)opSub16(st_.s, val);
        return 5 + extra;
    }
    return 2;
}

int Cpu6809e::execControlOp(uint8_t op) noexcept {
    int extra = 0;
    switch (op) {
        case 0x10u: return execPage2();
        case 0x11u: return execPage3();
        case 0x12u: return 2;
        case 0x13u: st_.syncWait = true; return 4;
        case 0x16u: {
            const int16_t off = static_cast<int16_t>(fetch16());
            st_.pc = static_cast<uint16_t>(st_.pc + off);
            return 5;
        }
        case 0x17u: {
            const int16_t off = static_cast<int16_t>(fetch16());
            push16(st_.s, st_.pc);
            st_.pc = static_cast<uint16_t>(st_.pc + off);
            return 9;
        }
        case 0x19u: execDaa(); return 2;
        case 0x1Au: st_.cc |= fetch8(); return 3;
        case 0x1Cu: st_.cc &= fetch8(); return 3;
        case 0x1Du:
            st_.a = (st_.b & 0x80u) ? 0xFFu : 0x00u;
            setNz16(d());
            return 2;
        case 0x1Eu: return execTfrExg(true);
        case 0x1Fu: return execTfrExg(false);
        case 0x30u:
            st_.x = eaIndexed(extra);
            st_.cc = (st_.x == 0u) ? static_cast<uint8_t>(st_.cc | kCcZ) : static_cast<uint8_t>(st_.cc & ~kCcZ);
            return 4 + extra;
        case 0x31u:
            st_.y = eaIndexed(extra);
            st_.cc = (st_.y == 0u) ? static_cast<uint8_t>(st_.cc | kCcZ) : static_cast<uint8_t>(st_.cc & ~kCcZ);
            return 4 + extra;
        case 0x32u:
            st_.s = eaIndexed(extra);
            st_.nmiArmed = true;
            return 4 + extra;
        case 0x33u:
            st_.u = eaIndexed(extra);
            return 4 + extra;
        case 0x34u: return pushRegs(st_.s, st_.u, fetch8());
        case 0x35u: return pullRegs(st_.s, st_.u, fetch8(), false);
        case 0x36u: return pushRegs(st_.u, st_.s, fetch8());
        case 0x37u: return pullRegs(st_.u, st_.s, fetch8(), true);
        case 0x39u: st_.pc = pull16(st_.s); return 5;
        case 0x3Au: st_.x = static_cast<uint16_t>(st_.x + st_.b); return 3;
        case 0x3Bu: {
            st_.cc = pull8(st_.s);
            if ((st_.cc & kCcE) != 0u) {
                (void)pullRegs(st_.s, st_.u, 0xFEu, false);
                return 15;
            }
            st_.pc = pull16(st_.s);
            return 6;
        }
        case 0x3Cu:
            st_.cc = static_cast<uint8_t>((st_.cc & fetch8()) | kCcE);
            pushAllS();
            st_.cwaiWait = true;
            return 20;
        case 0x3Du: {
            const uint16_t prod = static_cast<uint16_t>(uint16_t(st_.a) * uint16_t(st_.b));
            setD(prod);
            st_.cc &= static_cast<uint8_t>(~(kCcZ | kCcC));
            if (prod == 0u) st_.cc |= kCcZ;
            if ((st_.b & 0x80u) != 0u) st_.cc |= kCcC;
            return 11;
        }
        case 0x3Fu:
            enterInterrupt(kVecSwi, static_cast<uint8_t>(kCcI | kCcF), true);
            return 19;
        default:
            return 2;
    }
}

int Cpu6809e::step() noexcept {
    if (bus_.read == nullptr || bus_.write == nullptr)
        return 1;

    const int irqCyc = serviceInterrupts();
    if (irqCyc > 0) {
        totalCycles_ += static_cast<uint64_t>(irqCyc);
        return irqCyc;
    }

    const uint8_t op = fetch8();
    int cyc = 2;
    const uint8_t hi = static_cast<uint8_t>(op & 0xF0u);
    const uint8_t lo = static_cast<uint8_t>(op & 0x0Fu);

    if (hi == 0x00u) {
        cyc = execUnaryMem(op, eaDirect(), 6);
    }
    if (hi == 0x10u || hi == 0x30u) {
        cyc = execControlOp(op);
    }
    if (hi == 0x20u) {
        const int8_t off = static_cast<int8_t>(fetch8());
        if (testCond(lo))
            st_.pc = static_cast<uint16_t>(st_.pc + off);
        cyc = 3;
    }
    if (hi == 0x40u) {
        st_.a = opUnary8(lo, st_.a);
        cyc = 2;
    }
    if (hi == 0x50u) {
        st_.b = opUnary8(lo, st_.b);
        cyc = 2;
    }
    if (hi == 0x60u) {
        int extra = 0;
        const uint16_t ea = eaIndexed(extra);
        cyc = execUnaryMem(op, ea, 6 + extra);
    }
    if (hi == 0x70u) {
        cyc = execUnaryMem(op, eaExtended(), 7);
    }
    if (op >= 0x80u) {
        const bool is16 = (lo == 0x3u || lo == 0xCu || lo == 0xDu || lo == 0xEu || lo == 0xFu);
        cyc = is16 ? execAlu16AndLdSt(op) : execAlu8Page1(op);
    }

    totalCycles_ += static_cast<uint64_t>(cyc);
    return cyc;
}

} // namespace sq80
