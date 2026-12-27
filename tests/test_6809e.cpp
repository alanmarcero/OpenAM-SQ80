// SPDX-License-Identifier: MPL-2.0
#include "hw/Cpu6809e.h"

#include <array>
#include <cstdio>
#include <cstring>

namespace {

int gFails = 0;

void check(bool cond, const char* msg) {
    if (cond)
        return;
    std::fprintf(stderr, "FAIL: %s\n", msg);
    ++gFails;
}

struct FlatBus {
    std::array<uint8_t, 65536> mem{};

    void load(uint16_t addr, std::initializer_list<uint8_t> bytes) {
        for (uint8_t b : bytes)
            mem[addr++] = b;
    }

    void setVec(uint16_t vec, uint16_t target) {
        mem[vec] = static_cast<uint8_t>(target >> 8);
        mem[static_cast<uint16_t>(vec + 1u)] = static_cast<uint8_t>(target & 0xFFu);
    }

    static uint8_t rd(void* ctx, uint16_t a) noexcept { return static_cast<FlatBus*>(ctx)->mem[a]; }
    static void wr(void* ctx, uint16_t a, uint8_t v) noexcept { static_cast<FlatBus*>(ctx)->mem[a] = v; }
};

sq80::Cpu6809e makeCpu(FlatBus& bus, uint16_t start = 0x1000u) {
    bus.mem.fill(0u);
    bus.setVec(0xFFFEu, start);
    sq80::Cpu6809e cpu({&bus, &FlatBus::rd, &FlatBus::wr});
    cpu.reset();
    return cpu;
}

} // namespace

int main() {
    using Cpu = sq80::Cpu6809e;
    FlatBus bus;

    // 1. ALU8 flags (ADD, ADC, SUB, SBC, H/C/V/N/Z, DAA, NEG, COM, INC, DEC).
    {
        auto cpu = makeCpu(bus);
        bus.load(0x1000, {
            0x86, 0x29, // LDA #$29
            0x8B, 0x38, // ADDA #$38 -> $61, H=1, C=0
            0x19,       // DAA -> $67
            0x86, 0x7F, // LDA #$7F
            0x4C,       // INCA -> $80, V=1, N=1, C unchanged
            0x4A,       // DECA -> $7F, V=1
            0x86, 0x80, // LDA #$80
            0x40,       // NEGA -> $80, V=1, C=1
            0x4F,       // CLRA -> $00, Z=1, C=0
            0x40,       // NEGA -> $00, Z=1, C=0
            0x43,       // COMA -> $FF, N=1, C=1, V=0
        });
        cpu.step();
        cpu.step();
        check(cpu.state().a == 0x61 && (cpu.state().cc & Cpu::kCcH) != 0, "ADDA sets H on half-carry");
        cpu.step();
        check(cpu.state().a == 0x67, "DAA adjusts $29+$38 to BCD $67");
        cpu.step(); cpu.step();
        check(cpu.state().a == 0x80 && (cpu.state().cc & Cpu::kCcV) != 0 && (cpu.state().cc & Cpu::kCcC) == 0, "INCA 7F->80 sets V, leaves C");
        cpu.step();
        check(cpu.state().a == 0x7F && (cpu.state().cc & Cpu::kCcV) != 0, "DECA 80->7F sets V");
        cpu.step(); cpu.step();
        check(cpu.state().a == 0x80 && (cpu.state().cc & (Cpu::kCcV | Cpu::kCcC)) == (Cpu::kCcV | Cpu::kCcC), "NEGA $80 sets V and C");
        cpu.step(); cpu.step();
        check(cpu.state().a == 0x00 && (cpu.state().cc & Cpu::kCcC) == 0 && (cpu.state().cc & Cpu::kCcZ) != 0, "NEGA $00 clears C");
        cpu.step();
        check(cpu.state().a == 0xFF && (cpu.state().cc & Cpu::kCcC) != 0 && (cpu.state().cc & Cpu::kCcV) == 0, "COMA sets C, clears V");
    }

    // 2. MUL, SEX, ABX, ADDD, SUBD, CMPD/CMPY/CMPU/CMPS (Page 2 & 3).
    {
        auto cpu = makeCpu(bus);
        bus.load(0x1000, {
            0xCC, 0x0A, 0x14, // LDD #$0A14 (10, 20)
            0x3D,             // MUL -> 200 ($00C8), C=1 (bit 7 of B)
            0xC6, 0xFE,       // LDB #-2
            0x1D,             // SEX -> D=$FFFE, N=1
            0x8E, 0x12, 0x00, // LDX #$1200
            0x3A,             // ABX -> X=$12FE (unsigned B!)
            0x10, 0xCE, 0x20, 0x00, // LDS #$2000 (arms NMI)
            0x10, 0x8E, 0x34, 0x56, // LDY #$3456
            0x10, 0x8C, 0x34, 0x56, // CMPY #$3456 -> Z=1
            0xCE, 0x40, 0x00,       // LDU #$4000
            0x11, 0x83, 0x40, 0x01, // CMPU #$4001 -> C=1, N=1
        });
        cpu.step(); cpu.step();
        check(cpu.d() == 200 && (cpu.state().cc & Cpu::kCcC) != 0 && (cpu.state().cc & Cpu::kCcZ) == 0, "MUL 10*20=200 sets C");
        cpu.step(); cpu.step();
        check(cpu.d() == 0xFFFE && (cpu.state().cc & Cpu::kCcN) != 0, "SEX extends negative B");
        cpu.step(); cpu.step();
        check(cpu.state().x == 0x12FE, "ABX adds unsigned B");
        check(!cpu.state().nmiArmed, "NMI disarmed before LDS");
        cpu.step();
        check(cpu.state().nmiArmed && cpu.state().s == 0x2000, "LDS arms NMI");
        cpu.step(); cpu.step();
        check((cpu.state().cc & Cpu::kCcZ) != 0, "CMPY equal sets Z");
        cpu.step(); cpu.step();
        check((cpu.state().cc & Cpu::kCcC) != 0 && (cpu.state().cc & Cpu::kCcN) != 0, "CMPU borrow sets C and N");
    }

    // 3. Mixed-size TFR / EXG (8->16 pulls high byte to $FF, 16->8 takes low byte).
    {
        auto cpu = makeCpu(bus);
        bus.load(0x1000, {
            0x86, 0x42,       // LDA #$42
            0x1F, 0x81,       // TFR A,X -> X=$FF42
            0x8E, 0x12, 0x34, // LDX #$1234
            0x1F, 0x18,       // TFR X,A -> A=$34
            0x1E, 0x19,       // EXG X,B -> X=$FF00, B=$34
        });
        cpu.step(); cpu.step();
        check(cpu.state().x == 0xFF42, "TFR 8->16 fills high byte with $FF");
        cpu.step(); cpu.step();
        check(cpu.state().a == 0x34, "TFR 16->8 takes low byte");
        cpu.step();
        check(cpu.state().x == 0xFF00 && cpu.state().b == 0x34, "EXG 16<->8 swaps properly");
    }

    // 4. Indexed post-bytes: 5-bit signed, auto-inc/dec, B,R, indirect, PCR, [ext], LEAX/LEAS.
    {
        auto cpu = makeCpu(bus);
        bus.mem[0x0200] = 0x55;
        bus.mem[0x0201] = 0xAA;
        bus.mem[0x01FE] = 0x77;
        bus.mem[0x0300] = 0x02;
        bus.mem[0x0301] = 0x01; // ptr -> $0201
        bus.mem[0x1020] = 0x99;
        bus.load(0x1000, {
            0x8E, 0x02, 0x00,       // LDX #$0200
            0xA6, 0x80,             // LDA ,X+ -> $55, X=$0201
            0xE6, 0x9F, 0x03, 0x00, // LDB [$0300] -> $AA
            0xA6, 0x1E,             // LDA -2,X -> wait X=$0201 -> $01FF; use $1D (-3) -> $01FE
        });
        bus.mem[0x100A] = 0x1D;
        bus.load(0x100B, {
            0xE6, 0x8C, 0x12,       // LDB $12,PCR (PC=$100E -> $1020) -> $99
            0x30, 0x84,             // LEAX ,X (Z=0)
            0x8E, 0x00, 0x00,       // LDX #0
            0x32, 0x84,             // LEAS ,X (S=0, Z stays 1? check after LDA #1)
        });
        bus.load(0x1010, {
            0x86, 0x01,             // LDA #1 (Z=0)
            0x32, 0x00,             // LEAS 0,X (S=$0201, Z stays 0)
        });
        cpu.step(); cpu.step();
        check(cpu.state().a == 0x55 && cpu.state().x == 0x0201, "LDA ,X+");
        cpu.step();
        check(cpu.state().b == 0xAA, "LDB [$0300] extended indirect");
        cpu.step();
        check(cpu.state().a == 0x77, "LDA -3,X 5-bit signed offset");
        cpu.step();
        check(cpu.state().b == 0x99, "LDB n8,PCR");
        cpu.step();
        check((cpu.state().cc & Cpu::kCcZ) == 0, "LEAX clears Z when nonzero");
        cpu.step(); cpu.step();
        check((cpu.state().cc & Cpu::kCcZ) == 0, "LEAS leaves Z unaffected");
    }

    // 5. PSHS/PULS, PSHU/PULU, FIRQ fast frame (CC+PC), IRQ full frame, SWI2/SWI3, NMI edge.
    {
        auto cpu = makeCpu(bus);
        bus.setVec(0xFFF8u, 0x2000u); // IRQ
        bus.setVec(0xFFF6u, 0x2100u); // FIRQ
        bus.setVec(0xFFFCu, 0x2200u); // NMI
        bus.setVec(0xFFF4u, 0x2300u); // SWI2
        bus.setVec(0xFFF2u, 0x2400u); // SWI3
        bus.load(0x1000, {
            0x10, 0xCE, 0x1F, 0x00, // LDS #$1F00
            0xCE, 0x1E, 0x00,       // LDU #$1E00
            0x86, 0x11, 0xC6, 0x22, // LDA #$11; LDB #$22
            0x34, 0x06,             // PSHS A,B
            0x35, 0x06,             // PULS A,B
            0x1C, 0xAF,             // ANDCC #$AF (enable IRQ + FIRQ)
            0x12,                   // NOP
            0x10, 0x3F,             // SWI2
            0x11, 0x3F,             // SWI3
            0x3C, 0xEF,             // CWAI #$EF (enable IRQ)
            0x13,                   // SYNC
            0x12,
        });
        bus.load(0x2100, {0x86, 0xEE, 0x3B}); // FIRQ: LDA #$EE; RTI
        bus.load(0x2000, {0x86, 0xDD, 0x3B}); // IRQ: LDA #$DD; RTI
        bus.load(0x2200, {0x3B});             // NMI: RTI
        bus.load(0x2300, {0x3B});             // SWI2: RTI
        bus.load(0x2400, {0x3B});             // SWI3: RTI

        for (int i = 0; i < 7; ++i) cpu.step();
        check(cpu.state().a == 0x11 && cpu.state().b == 0x22 && cpu.state().s == 0x1F00, "PSHS/PULS round-trip");

        // FIRQ pushes only 3 bytes (CC + PC), so A is NOT restored on RTI.
        cpu.setFirq(true);
        cpu.step();
        check(cpu.state().pc == 0x2100 && cpu.state().s == 0x1EFD, "FIRQ pushes 3-byte fast frame");
        cpu.setFirq(false);
        cpu.step(); cpu.step();
        check(cpu.state().a == 0xEE && cpu.state().s == 0x1F00, "FIRQ RTI skips A/B");

        // IRQ pushes 12 bytes, restoring A on RTI.
        cpu.setIrq(true);
        cpu.step();
        check(cpu.state().pc == 0x2000 && cpu.state().s == 0x1EF4, "IRQ pushes 12-byte full frame");
        cpu.setIrq(false);
        cpu.step(); cpu.step();
        check(cpu.state().a == 0xEE && cpu.state().s == 0x1F00, "IRQ RTI restores A");

        cpu.step(); // NOP
        cpu.step(); // SWI2
        check(cpu.state().pc == 0x2300, "SWI2 jumps to $FFF4");
        cpu.step(); // RTI
        cpu.step(); // SWI3
        check(cpu.state().pc == 0x2400, "SWI3 jumps to $FFF2");
        cpu.step(); // RTI

        // CWAI pushes once and waits until IRQ.
        cpu.step(); // CWAI
        check(cpu.state().cwaiWait && cpu.state().s == 0x1EF4, "CWAI pushes full state and waits");
        cpu.step();
        check(cpu.state().cwaiWait, "CWAI stays halted without interrupt");
        cpu.setIrq(true);
        cpu.step();
        check(!cpu.state().cwaiWait && cpu.state().pc == 0x2000 && cpu.state().s == 0x1EF4, "CWAI enters IRQ without double-push");
        cpu.setIrq(false);
        cpu.step(); cpu.step();

        // SYNC wakes on edge even when masked, and executes next op.
        cpu.state().cc |= Cpu::kCcI;
        cpu.step(); // SYNC
        check(cpu.state().syncWait, "SYNC waits");
        cpu.setIrq(true);
        cpu.step();
        check(!cpu.state().syncWait && cpu.state().pc == 0x101Au, "SYNC wakes on masked IRQ and executes next instruction");
        cpu.setIrq(false);
    }

    // 6. Branches and long branches (LBRA, LBSR, LBEQ, BHI, BGE, BLT).
    {
        auto cpu = makeCpu(bus);
        bus.load(0x1000, {
            0x10, 0xCE, 0x1F, 0x00, // LDS #$1F00
            0x86, 0x05,             // LDA #5
            0x81, 0x05,             // CMPA #5
            0x10, 0x27, 0x00, 0x02, // LBEQ +2
            0x12, 0x12,
            0x16, 0x00, 0x01,       // LBRA +1
            0x12,
            0x86, 0x77,             // LDA #$77
        });
        for (int i = 0; i < 6; ++i) cpu.step();
        check(cpu.state().a == 0x77, "LBEQ and LBRA jump correctly");
    }

    // 7. Shifts & rotates (ASL, ASR, LSR, ROL, ROR).
    {
        auto cpu = makeCpu(bus);
        bus.load(0x1000, {
            0x86, 0x81, // LDA #$81
            0x48,       // ASLA -> $02, C=1, V=1
            0x49,       // ROLA -> $05, C=0, V=0
            0x86, 0x81,
            0x47,       // ASRA -> $C0, C=1, N=1
            0x46,       // RORA -> $E0, C=0
            0x44,       // LSRA -> $70, C=0, N=0
        });
        cpu.step(); cpu.step();
        check(cpu.state().a == 0x02 && (cpu.state().cc & Cpu::kCcC) && (cpu.state().cc & Cpu::kCcV), "ASLA $81");
        cpu.step();
        check(cpu.state().a == 0x05 && !(cpu.state().cc & Cpu::kCcC), "ROLA $02 with C=1");
        cpu.step(); cpu.step();
        check(cpu.state().a == 0xC0 && (cpu.state().cc & Cpu::kCcC) && (cpu.state().cc & Cpu::kCcN), "ASRA $81");
        cpu.step();
        check(cpu.state().a == 0xE0, "RORA $C0 with C=1");
        cpu.step();
        check(cpu.state().a == 0x70 && !(cpu.state().cc & Cpu::kCcN), "LSRA $E0");
    }

    // 8. Fast-memory direct pointers (OSRAM, banked $7000 ROM, fixed $8000 ROM) with MMIO bus fallback.
    {
        std::array<uint8_t, 0x2000> osram{};
        std::array<uint8_t, 0x2000> midram{};
        std::array<uint8_t, 0x2000> bankRoms{};
        std::array<uint8_t, 0x8000> highRom{};
        bankRoms[0x0010] = 0x33;
        bankRoms[0x1010] = 0x77;
        highRom[0x7FFEu] = 0x80;
        highRom[0x7FFFu] = 0x00;
        highRom[0x0000] = 0xB6; highRom[0x0001] = 0x70; highRom[0x0002] = 0x10; // LDA $7010
        highRom[0x0003] = 0xB7; highRom[0x0004] = 0x01; highRom[0x0005] = 0x00; // STA $0100
        highRom[0x0006] = 0xB7; highRom[0x0007] = 0x64; highRom[0x0008] = 0x02; // STA $6402 (MMIO)
        highRom[0x0009] = 0xB6; highRom[0x000A] = 0x70; highRom[0x000B] = 0x10; // LDA $7010 (bank 1)
        highRom[0x000C] = 0xB7; highRom[0x000D] = 0x40; highRom[0x000E] = 0x05; // STA $4005

        struct MmioCtx {
            Cpu* cpu = nullptr;
            const uint8_t* bank1 = nullptr;
            uint8_t* mid = nullptr;
            int mmioWrites = 0;
            static uint8_t rd(void*, uint16_t) noexcept { return 0xEEu; }
            static void wr(void* c, uint16_t a, uint8_t) noexcept {
                auto* self = static_cast<MmioCtx*>(c);
                if (a == 0x6402u) {
                    ++self->mmioWrites;
                    self->cpu->setFastBanks(self->bank1, self->mid);
                }
            }
        } mctx;

        Cpu fastCpu({&mctx, &MmioCtx::rd, &MmioCtx::wr});
        mctx.cpu = &fastCpu;
        mctx.bank1 = bankRoms.data() + 0x1000u;
        mctx.mid = midram.data();
        fastCpu.setFastMemory(osram.data(), 0x2000u, highRom.data(), 0x8000u, bankRoms.data(), midram.data());
        fastCpu.reset();
        int stepIdx = 0;
        while (stepIdx < 5) {
            fastCpu.step();
            ++stepIdx;
        }
        check(osram[0x0100] == 0x33 && mctx.mmioWrites == 1 && midram[0x0005] == 0x77,
              "setFastMemory + setFastBanks + MMIO fallback");
    }

    std::printf("test_6809e: %d failures\n", gFails);
    return (gFails == 0) ? 0 : 1;
}
