// SPDX-License-Identifier: MPL-2.0
#include "hw/Es5503Doc.h"

#include <array>
#include <cmath>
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
    sq80::Es5503Doc doc;
    std::vector<uint8_t> rom(sq80::Es5503Doc::kWaveRomSize, 0x80u);
    doc.setWaveRom(rom.data());
    doc.reset();

    // 1. 24 active oscillators ($2E) -> scan rate 8,000,000 / (8 * 26) = 38,461.53846 Hz.
    doc.write(0xE1u, 0x2Eu);
    check(doc.activeOscCount() == 24, "$2E selects 24 active oscillators");
    check(std::fabs(doc.scanRateHz() - 38461.53846153846) < 0.001, "Scan rate matches 38,461.53846 Hz");

    // 2. 1-slot CA3 pipeline shift: osc 0's CA3 lives in osc 23's ctrl bit 7.
    rom[0x00000] = 0x90u; // bank 0 (2202): CA3=0, BS=0
    rom[0x10000] = 0xA0u; // bank 1 (2204): CA3=0, BS=1
    rom[0x20000] = 0xB0u; // bank 2 (2203): CA3=1, BS=0
    rom[0x30000] = 0xC0u; // bank 3 (2205): CA3=1, BS=1

    doc.write(0x80u, 0x00u); // osc 0 ptr = 0
    doc.write(0x40u, 0xFFu); // osc 0 vol = 255
    doc.write(0x00u, 0x00u); // freq = 0 (stay on sample 0)
    doc.write(0x20u, 0x00u);

    std::array<float, 8> out{};
    const uint8_t expected[4] = {0x90u, 0xA0u, 0xB0u, 0xC0u};
    for (int bank = 0; bank < 4; ++bank) {
        const uint8_t ca3 = static_cast<uint8_t>((bank >> 1) & 1);
        const uint8_t bs = static_cast<uint8_t>(bank & 1);
        doc.write(0xA0u + 23u, static_cast<uint8_t>(0x01u | (ca3 << 7))); // osc 23 halted, CA3 bit 7
        doc.write(0xC0u + 0u, static_cast<uint8_t>(bs << 6));              // osc 0 BS bit 6, WTS=0, RES=0
        doc.write(0xA0u + 0u, 0x00u);                                      // osc 0 running, free-run, CA=0
        doc.stepScan(out, true);
        check(doc.osc(0).data == expected[bank], "CA3 1-slot shift + BS selects expected 256 KB bank");
    }

    // 3. 0x00 halts oscillator in ALL modes (including free-run) and fires IRQ when IE=1.
    rom[0x00100] = 0xFFu;
    rom[0x00101] = 0x00u; // zero sentinel
    rom[0x00102] = 0x20u; // adjacent packed transient
    doc.reset();
    doc.write(0xE1u, 0x2Eu);
    doc.write(0x80u, 0x01u); // ptr = 0x0100
    doc.write(0x40u, 0xFFu);
    doc.write(0x00u, 0x80u); // freq = 0x0180 (0.75 sample/tick when shift=9)
    doc.write(0x20u, 0x01u);
    doc.write(0xC0u, 0x00u); // WTS=0, RES=0 -> shift=9
    doc.write(0xA0u, 0x08u); // free-run, IE=1, running

    // Tick 0: offset 0 (0xFF), frac=0; Tick 1: acc=0x180 -> offset 0, nextRaw=0x00 (must NOT interpolate past 0x00!).
    doc.stepScan(out, false);
    const float s0 = out[0];
    doc.stepScan(out, false);
    check(std::fabs(out[0] - s0) < 1e-5f, "Interpolated mode does not interpolate past 0x00 sentinel");
    // Advance until offset hits 1 (0x00) -> must halt and assert OSCIRQ.
    doc.stepScan(out, false);
    check((doc.osc(0).ctrl & 0x01u) != 0u, "0x00 halts oscillator in free-run mode");
    const uint8_t irq = doc.read(0xE0u);
    check((irq & 0x80u) == 0u && ((irq >> 1) & 0x1Fu) == 0u, "OSCIRQ reports halted osc 0");
    check((doc.read(0xE0u) & 0x80u) != 0u, "OSCIRQ clears after read");

    // 4. Pitch math: freq = 23991 with RES=4 (2^21 period) -> 439.9923 Hz on 256-sample sine.
    for (int i = 0; i < 256; ++i) {
        const double s = std::sin(2.0 * 3.14159265358979323846 * i / 256.0);
        rom[0x00200 + i] = static_cast<uint8_t>(std::clamp<int>(static_cast<int>(std::lround(128.0 + 120.0 * s)), 1, 255));
    }
    doc.reset();
    doc.write(0xE1u, 0x2Eu);
    doc.write(0x80u, 0x02u);
    doc.write(0x40u, 0xFFu);
    doc.write(0x00u, 23991 & 0xFFu);
    doc.write(0x20u, (23991 >> 8) & 0xFFu);
    doc.write(0xC0u, 0x04u); // WTS=0 (256), RES=4
    doc.write(0xA0u, 0x00u);
    int crossings = 0;
    float prev = 0.0f;
    const int nTicks = 38462;
    for (int i = 0; i < nTicks; ++i) {
        doc.stepScan(out, true);
        if (prev < 0.0f && out[0] >= 0.0f)
            ++crossings;
        prev = out[0];
    }
    check(crossings >= 439 && crossings <= 441, "FC=23991 RES=4 yields ~440 Hz at 38,461.5 Hz scan rate");

    // 5. ADC returns previous conversion and starts next.
    uint8_t adcSeq[3] = {0x11u, 0x22u, 0x33u};
    int adcIdx = 0;
    struct Ctx { uint8_t* seq; int* idx; } ctx{adcSeq, &adcIdx};
    doc.setCallbacks({&ctx, [](void* c) noexcept -> uint8_t {
        auto* k = static_cast<Ctx*>(c);
        return k->seq[(*k->idx)++ % 3];
    }});
    (void)doc.read(0xE2u); // latches 0x11
    check(doc.read(0xE2u) == 0x11u, "ADC read returns prior conversion 0x11");
    check(doc.read(0xE2u) == 0x22u, "ADC read returns prior conversion 0x22");

    std::printf("test_es5503: %d failures\n", gFails);
    return (gFails == 0) ? 0 : 1;
}
