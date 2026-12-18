// SPDX-License-Identifier: MPL-2.0
#include "hw/Mc68681Duart.h"

#include <cstdio>
#include <vector>

namespace {

int gFails = 0;

void check(bool cond, const char* msg) {
    if (cond)
        return;
    std::fprintf(stderr, "FAIL: %s\n", msg);
    ++gFails;
}

} // namespace

int main() {
    using Duart = sq80::Mc68681Duart;
    Duart d;
    std::vector<uint8_t> txB;
    d.setCallbacks({&txB, nullptr, [](void* ctx, uint8_t b) noexcept {
        static_cast<std::vector<uint8_t>*>(ctx)->push_back(b);
    }, nullptr});
    d.reset();

    // 1. Active-low SOPBC/ROPBC polarity (SQ-80 $8375: LDD #$0E04; STD $640E -> bank 2).
    d.write(0x0Eu, 0x0Eu); // SOPBC
    d.write(0x0Fu, 0x04u); // ROPBC
    check(d.bankSelect() == 2u, "SOPBC $0E + ROPBC $04 selects bank 2");

    d.write(0x0Eu, 0x0Eu);
    d.write(0x0Fu, 0x00u);
    check(d.bankSelect() == 0u, "SOPBC $0E + ROPBC $00 selects bank 0");

    // 2. Timer at 1,000.000 Hz (X1/CLK=4 MHz, ACR=$60, CTUR:CTLR=$07D0 = 2000 -> 1 ms).
    d.write(0x06u, 0x07u);
    d.write(0x07u, 0xD0u);
    d.write(0x04u, 0x60u); // timer mode, X1/CLK
    d.write(0x05u, 0x08u); // IMR = counter ready
    int ticks = 0;
    for (int i = 0; i < 20000; ++i) { // 10 ms at 2 MHz E-clock
        d.stepCpuCycles(1, true);
        if (d.irqAsserted()) {
            ++ticks;
            (void)d.read(0x0Fu); // Stop Counter Command clears ISR[3], keeps timer running
        }
    }
    check(ticks == 10, "Timer fires exactly 10 times in 10 ms (1,000.000 Hz)");

    // 3. No spurious IRQ when IMR masks out all active ISR bits (IMR=$AB masks TxRDYB bit 4).
    d.reset();
    d.write(0x05u, 0xABu);
    d.write(0x0Au, 0x05u); // enable RXB + TXB (sets TxRDYB bit 4)
    check((d.isr() & Duart::kIsrTxRdyB) != 0u, "TxRDYB set when TXB enabled");
    check(!d.irqAsserted(), "TxRDYB masked by IMR=$AB does not assert IRQ");

    // 4. Clean KPC RX keeps SRB & $F0 == 0 and never overflows 3-byte hardware FIFO.
    for (uint8_t i = 0; i < 8; ++i)
        check(d.enqueueRxB(i), "enqueueRxB succeeds");
    d.stepCpuCycles(5000, false);
    check((d.srb() & 0xF0u) == 0u, "SRB upper nibble stays 0 on clean KPC RX");
    check(d.read(0x0Bu) == 0u, "First received byte is 0");
    d.stepCpuCycles(5000, false);
    check((d.srb() & 0xF0u) == 0u, "No overrun after burst");

    // 5. TXB callback and TXRDYB restoration after shift time.
    d.write(0x0Bu, 0xE7u);
    check(txB.size() == 1 && txB[0] == 0xE7u, "TXB delivers byte 0xE7");
    check((d.srb() & Duart::kSrTxRdy) == 0u, "TxRDYB clears while shifting");
    d.stepCpuCycles(Duart::kKpcByteCycles + 1, false);
    check((d.srb() & Duart::kSrTxRdy) != 0u, "TxRDYB returns after shift period");

    // 6. Counter mode 3 (ACR=$31, X1/CLK / 16 = 250 kHz): 16,000 E-cycles (8 ms) = 2,000 ticks.
    d.reset();
    d.write(0x06u, 0xFFu);
    d.write(0x07u, 0xFFu);
    d.write(0x04u, 0x31u);
    (void)d.read(0x0Eu); // Start C/T
    d.stepCpuCycles(16000, false);
    const uint16_t ctMode3 = static_cast<uint16_t>((uint16_t(d.read(0x06u)) << 8) | d.read(0x07u));
    check(ctMode3 == 0xF82Fu, "Counter mode 3 (ACR=$31) ticks at X1/CLK / 16 (0xFFFF - 2000 = 0xF82F)");

    // 7. Counter mode 2 (ACR=$21, external TxCB) must not clock from X1/CLK.
    d.reset();
    d.write(0x06u, 0xFFu);
    d.write(0x07u, 0xFFu);
    d.write(0x04u, 0x21u);
    (void)d.read(0x0Eu); // Start C/T
    d.stepCpuCycles(16000, false);
    const uint16_t ctMode2 = static_cast<uint16_t>((uint16_t(d.read(0x06u)) << 8) | d.read(0x07u));
    check(ctMode2 == 0xFFFFu, "Counter mode 2 (ACR=$21) does not clock from X1/CLK");

    std::printf("test_duart: %d failures\n", gFails);
    return (gFails == 0) ? 0 : 1;
}
