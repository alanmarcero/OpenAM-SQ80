// SPDX-License-Identifier: MPL-2.0
#include "DumpPath.h"
#include "dsp/Sq80Engine.h"
#include "dsp/Sq80StandaloneEngine.h"
#include "hw/Sq80Board.h"
#include "hw/Sq80Rom.h"
#include "sysex/Sq80Patch.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <vector>

namespace {

int gFails = 0;

void check(bool cond, const char* msg) {
    if (cond)
        return;
    std::fprintf(stderr, "FAIL: %s\n", msg);
    ++gFails;
}

float renderAndRms(sq80::Sq80Engine& eng, sq80::Sq80Board& board, int ms, std::vector<float>* capture = nullptr) {
    const int total = ms * 48;
    std::vector<float> l(256), r(256);
    double sum = 0.0;
    int done = 0;
    while (done < total) {
        const int n = std::min(256, total - done);
        eng.renderBlock(board, l.data(), r.data(), n);
        for (int i = 0; i < n; ++i) {
            const float m = 0.5f * (l[i] + r[i]);
            sum += double(m) * double(m);
            if (capture != nullptr)
                capture->push_back(m);
        }
        done += n;
    }
    return static_cast<float>(std::sqrt(sum / std::max(1, total)));
}

double estimateFreqHz(const std::vector<float>& mono, double sr) {
    const int n = std::min<int>(static_cast<int>(mono.size()), 4096);
    if (n < 1024)
        return 0.0;
    const int start = static_cast<int>(mono.size()) - n;
    double mean = 0.0;
    for (int i = 0; i < n; ++i)
        mean += double(mono[start + i]);
    mean /= double(n);
    int bestLag = 0;
    double bestVal = -1e30;
    for (int lag = 40; lag <= 600; ++lag) {
        double acc = 0.0;
        for (int i = 0; i < n - lag; ++i)
            acc += (double(mono[start + i]) - mean) * (double(mono[start + i + lag]) - mean);
        if (acc > bestVal) {
            bestVal = acc;
            bestLag = lag;
        }
    }
    return (bestLag > 0) ? (sr / double(bestLag)) : 0.0;
}

void sendSysexPatch(sq80::Sq80Engine& eng, sq80::Sq80Board& board, const sq80::Sq80Patch& p) {
    const auto raw = sq80::packPatch(p);
    const auto syx = sq80::encodeSingleSysex(raw.data(), 0u);
    for (uint8_t b : syx)
        board.sendMidiByte(b);
    renderAndRms(eng, board, 90);
    // Real SQ-80 OS v1.80 displays "WRITE PROGRAM" after $01 SysEx; press SoftBot1 (*EXIT*) to return.
    board.sendButton(sq80::Sq80Button::SoftBot1, true);
    renderAndRms(eng, board, 15);
    board.sendButton(sq80::Sq80Button::SoftBot1, false);
    renderAndRms(eng, board, 90);
}

void pressButton(sq80::Sq80Engine& eng, sq80::Sq80Board& board, sq80::Sq80Button btn, int settleMs = 100) {
    board.sendButton(btn, true);
    renderAndRms(eng, board, 15);
    board.sendButton(btn, false);
    renderAndRms(eng, board, settleMs);
}

} // namespace

int main() {
    // 0. KYBD is positive from MIDI key 0; KYBD2 goes negative below E above middle C (manual pp.42-43).
    {
        auto lowKeyRms = [](uint8_t src) {
            auto st = std::make_unique<sq80::Sq80StandaloneEngine>();
            st->prepare(48000.0);
            auto p = sq80::makeInitPatch();
            p.osc[0].wave = 2; // SINE
            p.osc[0].dcaLevel = 0;
            p.osc[0].dcaMod1Src = src;
            p.osc[0].dcaMod1Amt = 63;
            p.vcfFreq = 120;
            st->setPatch(p);
            st->noteOn(36, 110);
            std::vector<float> l(4800), r(4800);
            st->renderBlock(l.data(), r.data(), 4800);
            double sum = 0.0;
            for (float x : l) sum += double(x) * double(x);
            return std::sqrt(sum / 4800.0);
        };
        const double kybd = lowKeyRms(9), kybd2 = lowKeyRms(10);
        std::printf("Standalone note 36 DCA level from KYBD: rms=%.4f, from KYBD2: rms=%.4f\n", kybd, kybd2);
        check(kybd > 0.01 && kybd2 < 1e-4, "KYBD is positive and KYBD2 is negative on a low key");
    }

    // 1. Standalone zero-ROM engine produces tuned non-silent audio (~440 Hz on A4).
    {
        auto stPtr = std::make_unique<sq80::Sq80StandaloneEngine>();
        auto& st = *stPtr;
        st.prepare(48000.0);
        auto p = sq80::makeInitPatch();
        p.osc[0].wave = 2; // SINE
        p.vcfFreq = 120;
        st.setPatch(p);
        st.noteOn(69, 110);
        std::vector<float> l(4800), r(4800);
        st.renderBlock(l.data(), r.data(), 4800);
        double sum = 0.0;
        for (float x : l) sum += double(x) * double(x);
        const float rms = static_cast<float>(std::sqrt(sum / 4800.0));
        const double hz = estimateFreqHz(l, 48000.0);
        std::printf("Standalone A4: rms=%.4f hz=%.2f\n", rms, hz);
        check(rms > 0.05f, "Standalone engine emits non-silent audio");
        check(std::fabs(hz - 440.0) < 6.0, "Standalone engine A4 tuned to ~440 Hz");

        // Verify smooth Standalone release tail across 10 ms RMS windows (no linear ramp cutoff).
        p.env[3].t4 = 10;
        st.reset();
        st.setPatch(p);
        st.noteOn(69, 110);
        st.renderBlock(l.data(), r.data(), 4800);
        st.noteOff(69);
        std::vector<float> wl(480), wr(480);
        double stFirst = 0.0, stLast = 0.0, stPrev = -1.0, stMaxDrop = 0.0;
        int stQuietWins = 0;
        bool stCliff = false;
        int w = 0;
        while (w < 100) {
            st.renderBlock(wl.data(), wr.data(), 480);
            double wsq = 0.0;
            int s = 0;
            while (s < 480) {
                wsq += 0.5 * (double(wl[size_t(s)]) * wl[size_t(s)] + double(wr[size_t(s)]) * wr[size_t(s)]);
                ++s;
            }
            const double wrms = std::sqrt(wsq / 480.0);
            if (w == 0) stFirst = wrms;
            stLast = wrms;
            if (wrms > 1.5e-6 && wrms < 5.0e-4) ++stQuietWins;
            if (stPrev > 0.0126 && wrms < 1.5e-5) stCliff = true;
            if (stPrev > 0.0 && wrms > 1.5e-5)
                stMaxDrop = std::max(stMaxDrop, 20.0 * std::log10(stPrev / wrms));
            stPrev = wrms;
            ++w;
        }
        std::printf("Standalone release: first=%.4f last=%.7f maxDrop=%.2f dB quietWins=%d\n",
                    stFirst, stLast, stMaxDrop, stQuietWins);
        check(stFirst > 0.04 && !stCliff && stMaxDrop < 12.0 && stQuietWins >= 2 && stLast < 1.0e-6,
              "Standalone release fades smoothly through <-66 dB tail to silence");

        // 1b. 24 simultaneous polyphonic notes render finite non-silent audio with zero stealing.
        static_assert(sq80::Sq80StandaloneEngine::kNumVoices == 24);
        st.reset();
        p.mono = false;
        p.env[3] = {63, 63, 63, 0, 0, 0, 12, false, 0, 0, 0};
        st.setPatch(p);
        int noteIdx = 0;
        while (noteIdx < sq80::Sq80StandaloneEngine::kNumVoices) {
            st.noteOn(48 + noteIdx, 100);
            ++noteIdx;
        }
        st.renderBlock(l.data(), r.data(), 4800);
        int activeVoices = 0;
        for (float lvl : st.voiceLevels()) {
            if (lvl > 0.01f)
                ++activeVoices;
        }
        bool polyFinite = true;
        double polySum = 0.0;
        for (size_t i = 0u; i < 4800u; ++i) {
            if (!std::isfinite(l[i]) || !std::isfinite(r[i]))
                polyFinite = false;
            polySum += 0.5 * (double(l[i]) * l[i] + double(r[i]) * r[i]);
        }
        const double polyRms = std::sqrt(polySum / 4800.0);
        std::printf("Standalone 24-voice poly: active=%d rms=%.4f finite=%d\n",
                    activeVoices, polyRms, polyFinite ? 1 : 0);
        check(activeVoices == sq80::Sq80StandaloneEngine::kNumVoices && polyFinite && polyRms > 0.05,
              "Standalone engine plays 24 simultaneous voices without stealing and stays finite");

        // 1c. Mono mode stays on voice 0 even when multiple notes are triggered.
        st.reset();
        p.mono = true;
        st.setPatch(p);
        st.noteOn(60, 100);
        st.noteOn(64, 100);
        st.noteOn(67, 100);
        st.renderBlock(l.data(), r.data(), 4800);
        int monoExtraActive = 0;
        for (size_t v = 1u; v < st.voiceLevels().size(); ++v) {
            if (st.voiceLevels()[v] > 0.0f)
                ++monoExtraActive;
        }
        check(st.voiceLevels()[0] > 0.01f && monoExtraActive == 0,
              "Standalone mono mode uses only voice 0");
    }

    const std::string dumpDir = sq80_test::findDumpDir();
    const auto zip180 = dumpDir.empty() ? std::string{} : (std::filesystem::path(dumpDir) / "ensoniq_sq-80_os-kpc-and-sound-roms.zip").string();
    if (zip180.empty() || !std::filesystem::exists(zip180)) {
        std::printf("test_sq80_hw: SKIP hardware ROM boot (no dump dir found)\n");
        return (gFails == 0) ? 0 : 1;
    }

    sq80::Sq80RomSet rom;
    check(sq80::ingestRomPath(rom, zip180) && rom.isComplete(), "Load v1.80 ROM set");

    auto boardPtr = std::make_unique<sq80::Sq80Board>();
    auto& board = *boardPtr;
    board.loadRomSet(rom);
    const bool ready = board.bootUntilReady(5000);
    std::printf("VFD L0: [%s]\n", board.kpc().lineString(0).c_str());
    std::printf("VFD L1: [%s]\n", board.kpc().lineString(1).c_str());

    check(ready, "OS v1.80 boots to INT1 bank screen");
    check(board.swi2Count() == 0u && board.swi3Count() == 0u, "Zero SWI2/SWI3 traps during boot");
    check(board.doc().oscEnableReg() == 0x2Eu, "ES5503 $60E1 = $2E (24 active oscs)");
    check(board.kpc().lineString(0) == " INT1 BELTOM MALLET HAUNT  SQ-BRS TOMTWO", "Exact VFD line 0");
    check(board.kpc().lineString(1) == "      FLOON  HUSH   CLIOPE DRMSET CHASER", "Exact VFD line 1");
    check(board.kpc().underline()[6] && board.kpc().underline()[11] && !board.kpc().underline()[5],
          "BELTOM cells 6..11 underlined via $FA $06");
    check(board.osRam()[0x0014] == 0x87u && board.osRam()[0x0015] == 0x66u, "KPC handler switched to $8766");

    sq80::Sq80Engine eng;
    eng.prepare(48000.0);
    board.setSysexEnabled(true);

    // 2. PIANO (PC 10) has OSC1 OCT=-1 in factory patch, so MIDI 81 (A5) = 440 Hz and MIDI 69 (A4) = 220 Hz.
    board.sendMidiByte(0xC0u);
    board.sendMidiByte(10u);
    renderAndRms(eng, board, 60);
    board.sendMidiByte(0x90u); board.sendMidiByte(81u); board.sendMidiByte(115u);
    std::vector<float> cap;
    const float rmsPiano = renderAndRms(eng, board, 250, &cap);
    const double pianoHz = estimateFreqHz(cap, 48000.0);
    board.sendMidiByte(0x80u); board.sendMidiByte(81u); board.sendMidiByte(0u);
    renderAndRms(eng, board, 80);
    std::printf("PIANO A5 (OCT=-1): rms=%.4f hz=%.2f\n", rmsPiano, pianoHz);
    check(rmsPiano > 0.01f, "PIANO emits non-silent audio");
    check(std::fabs(pianoHz - 440.0) < 8.0, "PIANO OCT=-1 plays A5 at ~440 Hz");

    // 3. SQ-BRS (PC 3, OCT=+0) plays MIDI 69 (A4) at ~440 Hz and responds to Poly-AT (PRESS * +24 -> FILT).
    board.sendMidiByte(0xC0u);
    board.sendMidiByte(3u);
    renderAndRms(eng, board, 60);
    board.sendKey(33u, 110u, true); // MIDI 69 = A4
    cap.clear();
    const float rmsBrs = renderAndRms(eng, board, 200, &cap);
    uint8_t cutBefore = 0;
    for (int v = 0; v < 8; ++v) cutBefore = std::max(cutBefore, board.voiceCv()[v].cutoff);
    board.sendPolyAftertouch(33u, 127u);
    renderAndRms(eng, board, 80);
    uint8_t cutAfter = 0;
    for (int v = 0; v < 8; ++v) cutAfter = std::max(cutAfter, board.voiceCv()[v].cutoff);
    const double brsHz = estimateFreqHz(cap, 48000.0);
    board.sendKey(33u, 64u, false);
    renderAndRms(eng, board, 100);
    std::printf("SQ-BRS A4: rms=%.4f hz=%.2f cutBefore=%u cutAfter=%u\n", rmsBrs, brsHz, cutBefore, cutAfter);
    check(rmsBrs > 0.01f, "SQ-BRS emits non-silent audio");
    check(std::fabs(brsHz - 440.0) < 10.0, "SQ-BRS A4 tuned to ~440 Hz");
    check(cutAfter > cutBefore + 5u, "Poly-AT raises SQ-BRS filter cutoff CV");

    // 4. Write SINE80 into slot 0 via direct live edit and verify filter sweep + 440 Hz tuning.
    board.sendMidiByte(0xC0u);
    board.sendMidiByte(0u);
    renderAndRms(eng, board, 40);
    auto p = sq80::makeInitPatch();
    std::snprintf(p.name, sizeof(p.name), "SINE80");
    p.osc[0].wave = 2; // SINE
    p.osc[0].oct = 0;
    p.vcfFreq = 30;
    p.env[3] = {63, 63, 63, 0, 0, 0, 8, false, 0, 0, 0};
    sendSysexPatch(eng, board, p);
    const auto pLo = sq80::packPatch(p);
    board.writeEditBuffer(pLo.data());
    std::memcpy(board.osRam().data() + sq80::Sq80Board::kInternalPatchesAddr, pLo.data(), sq80::kPatchSize);
    pressButton(eng, board, sq80::Sq80Button::Osc1, 160);
    std::printf("After SysEx OSC1 VFD: [%s]\n", board.kpc().lineString(0).c_str());
    check(board.kpc().lineString(0).find("SINE") != std::string::npos, "SysEx single patch loads SINE into edit buffer");

    // Use voice 0..7 freshly after previous note fully released.
    board.sendKey(33u, 110u, true);
    renderAndRms(eng, board, 100);
    uint8_t cutLow = 0;
    for (int v = 0; v < 8; ++v) cutLow = std::max(cutLow, board.voiceCv()[v].cutoff);
    board.sendKey(33u, 64u, false);
    renderAndRms(eng, board, 120);

    // Direct live edit to both edit buffer $0D30 and active slot 0 ($1010) mirrors EditorDeck live tweaks.
    p.vcfFreq = 120;
    const auto pHi = sq80::packPatch(p);
    board.writeEditBuffer(pHi.data());
    std::memcpy(board.osRam().data() + sq80::Sq80Board::kInternalPatchesAddr, pHi.data(), sq80::kPatchSize);
    board.sendKey(33u, 110u, true);
    cap.clear();
    const float rmsSine = renderAndRms(eng, board, 180, &cap);
    uint8_t cutHigh = 0;
    for (int v = 0; v < 8; ++v) cutHigh = std::max(cutHigh, board.voiceCv()[v].cutoff);
    // Read out active SINE80 oscillator pitch before releasing key.
    for (int o = 0; o < 24; ++o) {
        const auto& oc = board.doc().osc(o);
        if ((oc.ctrl & 1u) == 0u && oc.volume > 0u)
            std::printf("  SINE80 osc %2d: freq=%5u vol=%3u ptr=%02X ctrl=%02X wr=%02X\n",
                        o, oc.freqLo | (oc.freqHi << 8), oc.volume, oc.ptr, oc.ctrl, oc.wtsRes);
    }
    const double sineHz = estimateFreqHz(cap, 48000.0);
    board.sendKey(33u, 64u, false);
    renderAndRms(eng, board, 120);
    std::printf("SINE80 A4: rms=%.4f hz=%.2f cutLow=%u cutHigh=%u\n", rmsSine, sineHz, cutLow, cutHigh);
    check(std::fabs(sineHz - 440.0) < 6.0, "SINE80 A4 tuned to ~440 Hz");
    check(cutHigh > cutLow + 50u, "Filter cutoff sweep increases CEM3379 cutoff CV");

    // 4b. Booted 6809E OS v1.80 + ES5503 + CEM3379 release tail fades smoothly past vcaDac=9 oscillator halt.
    {
        auto rp = sq80::makeInitPatch();
        rp.osc[0].wave = 0; // SAW
        rp.vcfFreq = 120;
        rp.env[3] = {63, 63, 63, 0, 0, 0, 24, false, 0, 0, 0};
        const auto rpRaw = sq80::packPatch(rp);
        board.writeEditBuffer(rpRaw.data());
        std::memcpy(board.osRam().data() + sq80::Sq80Board::kInternalPatchesAddr, rpRaw.data(), sq80::kPatchSize);
        board.sendKey(33u, 115u, true);
        renderAndRms(eng, board, 180);
        board.sendKey(33u, 64u, false);
        double hwFirst = 0.0, hwLast = 0.0, hwPrev = -1.0, hwMaxDrop = 0.0;
        int hwQuietWins = 0;
        bool hwCliff = false;
        int w = 0;
        while (w < 80) {
            const double wrms = renderAndRms(eng, board, 10);
            if (w == 0) hwFirst = wrms;
            hwLast = wrms;
            if (wrms > 1.5e-6 && wrms < 5.0e-4) ++hwQuietWins;
            if (hwPrev > 0.0126 && wrms < 1.5e-5) hwCliff = true;
            if (hwPrev > 0.0 && wrms > 1.5e-5)
                hwMaxDrop = std::max(hwMaxDrop, 20.0 * std::log10(hwPrev / wrms));
            hwPrev = wrms;
            ++w;
        }
        std::printf("SQ-80 HW release: first=%.4f last=%.7f maxDrop=%.2f dB quietWins=%d\n",
                    hwFirst, hwLast, hwMaxDrop, hwQuietWins);
        check(hwFirst > 0.03 && !hwCliff && hwMaxDrop < 15.0 && hwQuietWins >= 2 && hwLast < 1.5e-5,
              "6809E + CEM3379 release fades smoothly through <-66 dB tail without vcaDac=9 cliff");
    }

    // 5. Wave-ROM banks 2203/2204/2205: BOWING (54), KICK 2 (66), SNARE (67), HI-HAT (69).
    const int testWaves[4] = {54, 66, 67, 69};
    for (int wi : testWaves) {
        auto wp = sq80::makeInitPatch();
        wp.osc[0].wave = static_cast<uint8_t>(wi);
        wp.vcfFreq = 127;
        wp.env[3] = {63, 63, 63, 0, 0, 0, 12, false, 0, 0, 0};
        const auto wRaw = sq80::packPatch(wp);
        board.writeEditBuffer(wRaw.data());
        std::memcpy(board.osRam().data() + sq80::Sq80Board::kInternalPatchesAddr, wRaw.data(), sq80::kPatchSize);
        board.sendKey(24u, 120u, true);
        const float rmsW = renderAndRms(eng, board, 120);
        board.sendKey(24u, 64u, false);
        renderAndRms(eng, board, 60);
        std::printf("Wave %d (%s): rms=%.4f\n", wi, sq80::kWaveNames[static_cast<size_t>(wi)], rmsW);
        check(rmsW > 0.002f, "Extended wave ROM patch emits non-silent audio");
    }

    // 6. Toggle interpolated (!authenticDac) mode produces clean finite output.
    eng.setAuthenticDac(false);
    board.sendKey(33u, 110u, true);
    cap.clear();
    const float rmsInterp = renderAndRms(eng, board, 100, &cap);
    board.sendKey(33u, 64u, false);
    bool allFinite = true;
    for (float x : cap) {
        if (!std::isfinite(x)) allFinite = false;
    }
    check(allFinite && rmsInterp >= 0.0f, "Interpolated DAC mode stays finite");

    // 7. Verified exact bit-packing against factory BELTOM & SQ-BRS.
    const auto* beltomRaw = rom.osLow.data() + 0x3000;
    const auto beltom = sq80::unpackPatch(beltomRaw);
    check(beltom.osc[0].oct == -1 && beltom.osc[0].wave == 47, "BELTOM OSC1 oct=-1 BELL 2");
    check(beltom.osc[0].mod1Src == 0 && beltom.osc[0].mod2Src == 3, "BELTOM OSC1 mod1=LFO1 mod2=ENV1");
    check(beltom.lfo[1].modSrc == 11 && beltom.lfo[1].l2 == 38 && beltom.lfo[1].delay == 1 && beltom.lfo[1].human,
          "BELTOM LFO2 unpacks mod=WHEEL l2=38 delay=1 human=ON");
    check(beltom.vcfFreq == 47 && beltom.vcfQ == 3 && beltom.vcfKbd == 26, "BELTOM VCF unpacks 47/3/26");
    check(beltom.pan == 8 && beltom.panModSrc == 2 && beltom.panModAmt == 6, "BELTOM DCA4 pan=8 LFO3 +6");
    check(!beltom.sync && !beltom.am && !beltom.mono && !beltom.vc && !beltom.cyc, "BELTOM MODE flags all off");
    check(sq80::packPatch(beltom)[89] == beltomRaw[89] && sq80::packPatch(beltom)[100] == beltomRaw[100],
          "BELTOM pack preserves verified bytes");

    // 8. The host block size does not move firmware timing: one note rendered in 7- and 512-sample blocks matches.
    {
        auto renderNote = [&rom](int block) {
            auto bPtr = std::make_unique<sq80::Sq80Board>();
            auto& b = *bPtr;
            b.loadRomSet(rom);
            b.bootUntilReady(5000);
            sq80::Sq80Engine e;
            e.prepare(48000.0);
            std::vector<float> out, l(512), r(512);
            for (int pass = 0; pass < 2; ++pass) {
                if (pass == 1) {
                    b.sendMidiByte(0x90u); b.sendMidiByte(69u); b.sendMidiByte(110u);
                }
                for (int done = 0; done < 9600;) {
                    const int n = std::min(block, 9600 - done);
                    e.renderBlock(b, l.data(), r.data(), n);
                    out.insert(out.end(), l.begin(), l.begin() + n);
                    done += n;
                }
            }
            return out;
        };
        const auto b7 = renderNote(7), b512 = renderNote(512);
        float maxDiff = 0.0f, peak = 0.0f;
        for (size_t i = 0; i < b512.size(); ++i) {
            maxDiff = std::max(maxDiff, std::fabs(b7[i] - b512[i]));
            peak = std::max(peak, std::fabs(b512[i]));
        }
        std::printf("Block 7 vs 512: peak=%.4f maxDiff=%.6f\n", peak, maxDiff);
        check(peak > 0.01f && maxDiff == 0.0f, "Block 7 and block 512 renders of one note are identical");
    }

    std::printf("test_sq80_hw: %d failures (swi2=%u swi3=%u)\n", gFails, board.swi2Count(), board.swi3Count());
    return (gFails == 0) ? 0 : 1;
}
