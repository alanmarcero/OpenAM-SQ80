// SPDX-License-Identifier: MPL-2.0
#include "dsp/Cem3379Voice.h"

#include <cmath>
#include <cstdio>

namespace {

int gFails = 0;

void check(bool cond, const char* msg) {
    if (cond)
        return;
    std::fprintf(stderr, "FAIL: %s\n", msg);
    ++gFails;
}

float measureRms(sq80::Cem3379Voice& v, double freqHz, uint8_t cut, uint8_t res, uint8_t vca, uint8_t pan, bool left) {
    double sum = 0.0;
    const int n = 4800;
    for (int i = 0; i < n; ++i) {
        const float in = static_cast<float>(0.5 * std::sin(2.0 * 3.14159265358979323846 * freqHz * i / 48000.0));
        float l = 0.0f, r = 0.0f;
        v.process8Bit(in, cut, res, vca, pan, l, r);
        if (i >= 1200) {
            const float s = left ? l : r;
            sum += double(s) * double(s);
        }
    }
    return static_cast<float>(std::sqrt(sum / double(n - 1200)));
}

} // namespace

int main() {
    sq80::Cem3379Voice v;
    v.prepare(48000.0);

    // 1. Low-pass attenuation: 4 kHz is much quieter at low cutoff (0x30) than open cutoff (0xF0).
    const float rmsLow = measureRms(v, 4000.0, 0x30u, 0x00u, 0xFFu, 0x80u, true);
    v.reset();
    const float rmsHi = measureRms(v, 4000.0, 0xF0u, 0x00u, 0xFFu, 0x80u, true);
    check(rmsHi > rmsLow * 10.0f, "CEM3379 low-pass attenuates 4 kHz at low cutoff");

    // 2. VCA = 0 and OS v1.80 idle pedestal VCA = 9 yield silence.
    v.reset();
    const float rmsMute = measureRms(v, 440.0, 0xFFu, 0x00u, 0x00u, 0x80u, true);
    v.reset();
    const float rmsPedestal = measureRms(v, 440.0, 0xFFu, 0x00u, 0x09u, 0x80u, true);
    check(rmsMute < 1e-6f && rmsPedestal < 1e-6f, "VCA<=9 produces silence at OS v1.80 idle pedestal");

    // 3. Stereo panning: pan=0 -> left, pan=255 -> right.
    v.reset();
    const float panLL = measureRms(v, 440.0, 0xF0u, 0x00u, 0xFFu, 0x00u, true);
    v.reset();
    const float panLR = measureRms(v, 440.0, 0xF0u, 0x00u, 0xFFu, 0x00u, false);
    v.reset();
    const float panRL = measureRms(v, 440.0, 0xF0u, 0x00u, 0xFFu, 0xFFu, true);
    v.reset();
    const float panRR = measureRms(v, 440.0, 0xF0u, 0x00u, 0xFFu, 0xFFu, false);
    check(panLL > 0.2f && panLR < 0.01f, "Pan=0 routes to left channel");
    check(panRR > 0.2f && panRL < 0.01f, "Pan=255 routes to right channel");
    v.reset();
    const float panCL = measureRms(v, 440.0, 0xF0u, 0x00u, 0xFFu, 0x80u, true);
    check(std::fabs(20.0f * std::log10(panCL / panLL) + 6.02f) < 0.1f, "Pan=128 puts each side at half of hard pan");

    // 4. Self-oscillation at max resonance (0xFF) with zero audio input.
    v.reset();
    double selfSum = 0.0;
    for (int i = 0; i < 8000; ++i) {
        // Inject seed impulse after the 1.8 ms CV smoother reaches self-oscillation threshold.
        const float impulse = (i == 400) ? 1e-2f : 0.0f;
        float l = 0.0f, r = 0.0f;
        v.process8Bit(impulse, 0x88u, 0xFFu, 0xFFu, 0x80u, l, r);
        if (i >= 4000)
            selfSum += double(l) * double(l);
    }
    check(std::sqrt(selfSum / 4000.0) > 0.05, "Res=0xFF sustains self-oscillation");

    // 5. Constant passband gain across resonance settings (within +/-0.5 dB of resDac=0).
    auto measurePassbandRms = [&v](uint8_t res) {
        v.reset();
        double sum = 0.0;
        constexpr int kSettle = 2400;
        constexpr int kTotal = 7200; // 5 full cycles of 50 Hz after settle
        for (int i = 0; i < kTotal; ++i) {
            const float in = static_cast<float>(0.1 * std::sin(2.0 * 3.14159265358979323846 * 50.0 * i / 48000.0));
            float l = 0.0f, r = 0.0f;
            v.process8Bit(in, 0xB0u, res, 0xFFu, 0x80u, l, r);
            if (i >= kSettle)
                sum += double(l) * double(l);
        }
        return std::sqrt(sum / double(kTotal - kSettle));
    };
    const double refRms = measurePassbandRms(0u);
    const uint8_t resValues[] = {64u, 128u, 192u, 235u};
    for (uint8_t res : resValues) {
        const double rms = measurePassbandRms(res);
        const double diffDb = 20.0 * std::log10(std::max(rms, 1e-12) / std::max(refRms, 1e-12));
        check(std::fabs(diffDb) <= 0.5, "CEM3379 passband gain stays within +/-0.5 dB across resonance");
    }

    // 6. Full-scale step transient at max resonance remains finite and bounded.
    v.reset();
    bool stepFiniteBounded = true;
    for (int i = 0; i < 4800; ++i) {
        const float in = (i >= 400) ? 1.0f : 0.0f;
        float l = 0.0f, r = 0.0f;
        v.process8Bit(in, 0xB0u, 0xFFu, 0xFFu, 0x80u, l, r);
        if (!std::isfinite(l) || !std::isfinite(r) || std::fabs(l) > 2.0f || std::fabs(r) > 2.0f)
            stepFiniteBounded = false;
    }
    check(stepFiniteBounded, "Full-scale step at res=0xFF stays finite and bounded");

    std::printf("test_cem3379: %d failures\n", gFails);
    return (gFails == 0) ? 0 : 1;
}
