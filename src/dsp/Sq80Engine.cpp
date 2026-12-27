// SPDX-License-Identifier: MPL-2.0
#include "dsp/Sq80Engine.h"

#include <algorithm>
#include <cmath>

namespace sq80 {

Sq80Engine::Sq80Engine() noexcept {
    prepare(48000.0);
}

float Sq80Engine::fastTanhf(float x) noexcept {
    if (x >= 3.0f) return 1.0f;
    if (x <= -3.0f) return -1.0f;
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

void Sq80Engine::prepare(double sampleRate) noexcept {
    sampleRate_ = std::max(sampleRate, 8000.0);
    cpuCyclesPerSample_ = Sq80Board::kCpuClockHz / sampleRate_;

    constexpr double kPi = 3.14159265358979323846;
    const double reconFc = std::min(20000.0, sampleRate_ * 0.42);
    const double rw0 = 2.0 * kPi * reconFc / sampleRate_;
    const double rcw = std::cos(rw0);
    const double rAlpha = std::sin(rw0) * 0.7071067811865475;
    const double rInvA0 = 1.0 / (1.0 + rAlpha);
    reconB0_ = static_cast<float>(((1.0 - rcw) * 0.5) * rInvA0);
    reconB1_ = static_cast<float>((1.0 - rcw) * rInvA0);
    reconB2_ = reconB0_;
    reconA1_ = static_cast<float>((-2.0 * rcw) * rInvA0);
    reconA2_ = static_cast<float>((1.0 - rAlpha) * rInvA0);
    masterGainLen_ = std::max(1, static_cast<int>(std::lround(sampleRate_ * 0.005)));

    const double bqFc = std::min(16500.0, sampleRate_ * 0.42);
    const double w0 = 2.0 * kPi * bqFc / sampleRate_;
    const double cw = std::cos(w0);
    const double alpha = std::sin(w0) * 0.7071067811865475;
    const double invA0 = 1.0 / (1.0 + alpha);
    bqB0_ = static_cast<float>(((1.0 - cw) * 0.5) * invA0);
    bqB1_ = static_cast<float>((1.0 - cw) * invA0);
    bqB2_ = bqB0_;
    bqA1_ = static_cast<float>((-2.0 * cw) * invA0);
    bqA2_ = static_cast<float>((1.0 - alpha) * invA0);

    dcCoeff_ = static_cast<float>(std::exp(-2.0 * kPi * 8.0 / sampleRate_));
    for (Cem3379Voice& vc : cem3379_)
        vc.prepare(sampleRate_);
    resetAudio();
}

void Sq80Engine::resetAudio() noexcept {
    cpuCycleAccum_ = 0.0;
    cpuGridPos_ = 0;
    docTickAccum_ = 0.0;
    for (size_t v = 0u; v < kNumVoices; ++v) {
        voiceHist_[v].fill(0.0f);
        voiceBoxcar_[v] = 0.0f;
        reconLp1_[v] = 0.0f;
        reconLp2_[v] = 0.0f;
        smoothBqZ1_[v] = 0.0f;
        smoothBqZ2_[v] = 0.0f;
        cem3379_[v].reset();
        voiceLevels_[v] = 0.0f;
    }
    dcX1L_ = 0.0f;
    dcY1L_ = 0.0f;
    dcX1R_ = 0.0f;
    dcY1R_ = 0.0f;
    peakL_ = 0.0f;
    peakR_ = 0.0f;
    masterGainCur_ = -1.0f;
    masterGainLeft_ = 0;
    scopeRing_.fill(0.0f);
    scopePos_ = 0;
}

void Sq80Engine::stepDocTick(Sq80Board& board) noexcept {
    std::array<float, kNumVoices> frame{};
    board.doc().stepScan(frame, authenticDac_);
    for (size_t v = 0u; v < kNumVoices; ++v) {
        auto& h = voiceHist_[v];
        h[0] = h[1];
        h[1] = h[2];
        h[2] = h[3];
        h[3] = frame[v];
    }
}

float Sq80Engine::filterVoice(size_t v, float x) noexcept {
    if (authenticDac_) {
        const float y = reconB0_ * x + reconLp1_[v];
        reconLp1_[v] = flushDenorm(reconB1_ * x - reconA1_ * y + reconLp2_[v]);
        reconLp2_[v] = flushDenorm(reconB2_ * x - reconA2_ * y);
        return y;
    }
    const float y = bqB0_ * x + smoothBqZ1_[v];
    smoothBqZ1_[v] = flushDenorm(bqB1_ * x - bqA1_ * y + smoothBqZ2_[v]);
    smoothBqZ2_[v] = flushDenorm(bqB2_ * x - bqA2_ * y);
    return y;
}

void Sq80Engine::renderBlock(Sq80Board& board, float* outL, float* outR, int numSamples) noexcept {
    if (numSamples <= 0 || outL == nullptr || outR == nullptr)
        return;
    if (!board.romLoaded()) {
        std::fill_n(outL, numSamples, 0.0f);
        std::fill_n(outR, numSamples, 0.0f);
        peakL_ = 0.0f;
        peakR_ = 0.0f;
        return;
    }

    constexpr int kCpuSubBlock = 16;
    float blkPeakL = 0.0f;
    float blkPeakR = 0.0f;
    std::array<float, kNumVoices> blkVoicePeak{};

    for (int i = 0; i < numSamples; ++i) {
        // The CPU sub-block grid carries over between calls, so the host block size does not move firmware timing.
        if (cpuGridPos_ == 0) {
            cpuCycleAccum_ += cpuCyclesPerSample_ * static_cast<double>(kCpuSubBlock);
            const int toRun = static_cast<int>(cpuCycleAccum_);
            if (toRun > 0)
                cpuCycleAccum_ -= static_cast<double>(board.stepCycles(toRun, turboMidi_));
        }
        cpuGridPos_ = (cpuGridPos_ + 1) & (kCpuSubBlock - 1);

        const double docRate = board.doc().scanRateHz();
        const double ticksPerSample = docRate / sampleRate_;
        const double invTicks = 1.0 / ticksPerSample;
        const double t0 = docTickAccum_;
        const double t1 = t0 + ticksPerSample;
        int steps = 0;

        if (authenticDac_ && t1 >= 2.0) {
            voiceBoxcar_.fill(0.0f);
            double cursor = t0;
            double acc = t1;
            while (acc >= 1.0) {
                const float w = static_cast<float>((1.0 - cursor) * invTicks);
                for (size_t v = 0u; v < kNumVoices; ++v)
                    voiceBoxcar_[v] += w * voiceHist_[v][3];
                stepDocTick(board);
                acc -= 1.0;
                cursor = 0.0;
                ++steps;
            }
            const float wTail = static_cast<float>(acc * invTicks);
            for (size_t v = 0u; v < kNumVoices; ++v)
                voiceBoxcar_[v] += wTail * voiceHist_[v][3];
            docTickAccum_ = acc;
        }
        if (!(authenticDac_ && t1 >= 2.0)) {
            docTickAccum_ = t1;
            while (docTickAccum_ >= 1.0) {
                stepDocTick(board);
                docTickAccum_ -= 1.0;
                ++steps;
            }
        }

        const float frac = static_cast<float>(docTickAccum_);
        const float wOld = (steps == 1) ? static_cast<float>((1.0 - t0) * invTicks) : 0.0f;
        const float wNew = 1.0f - wOld;
        const auto& cvs = board.voiceCv();

        float sumL = 0.0f;
        float sumR = 0.0f;
        for (size_t v = 0u; v < kNumVoices; ++v) {
            const auto& h = voiceHist_[v];
            float raw = h[3];
            if (authenticDac_ && steps == 1)
                raw = wOld * h[2] + wNew * h[3];
            if (authenticDac_ && steps >= 2)
                raw = voiceBoxcar_[v];
            if (!authenticDac_) {
                const float c0 = h[1];
                const float c1 = 0.5f * (h[2] - h[0]);
                const float c2 = h[0] - 2.5f * h[1] + 2.0f * h[2] - 0.5f * h[3];
                const float c3 = 0.5f * (h[3] - h[0]) + 1.5f * (h[1] - h[2]);
                raw = ((c3 * frac + c2) * frac + c1) * frac + c0;
            }

            // Nominal scaling for up to 3 summed ES5503 oscillators into CEM3379.
            const float filtered = filterVoice(v, raw * 0.62f);
            float vL = 0.0f;
            float vR = 0.0f;
            cem3379_[v].process8Bit(filtered, cvs[v].cutoff, cvs[v].resonance, cvs[v].vca, cvs[v].pan, vL, vR);
            sumL += vL;
            sumR += vR;
            blkVoicePeak[v] = std::max(blkVoicePeak[v], std::max(std::abs(vL), std::abs(vR)));
        }

        if (masterGainCur_ < 0.0f) {
            masterGainCur_ = masterGainTarget_ = masterGain_;
            masterGainLeft_ = 0;
        } else if (std::fabs(masterGain_ - masterGainTarget_) > 0.0f) {
            masterGainTarget_ = masterGain_;
            masterGainStep_ = (masterGainTarget_ - masterGainCur_) / static_cast<float>(masterGainLen_);
            masterGainLeft_ = masterGainLen_;
        }
        if (masterGainLeft_ > 0)
            masterGainCur_ = (--masterGainLeft_ > 0) ? (masterGainCur_ + masterGainStep_) : masterGainTarget_;

        const float yL = sumL * 0.68f * masterGainCur_;
        const float yR = sumR * 0.68f * masterGainCur_;

        const float hpL = flushDenorm(yL - dcX1L_ + dcCoeff_ * dcY1L_);
        dcX1L_ = yL;
        dcY1L_ = hpL;
        const float hpR = flushDenorm(yR - dcX1R_ + dcCoeff_ * dcY1R_);
        dcX1R_ = yR;
        dcY1R_ = hpR;

        const float finalL = (hpL == 0.0f) ? 0.0f : (fastTanhf(hpL * 0.95f) * 0.96f);
        const float finalR = (hpR == 0.0f) ? 0.0f : (fastTanhf(hpR * 0.95f) * 0.96f);
        outL[i] = finalL;
        outR[i] = finalR;

        blkPeakL = std::max(blkPeakL, std::abs(finalL));
        blkPeakR = std::max(blkPeakR, std::abs(finalR));
        if ((i & 1) == 0) {
            scopeRing_[static_cast<size_t>(scopePos_)] = 0.5f * (finalL + finalR);
            scopePos_ = (scopePos_ + 1) & (kScopeSize - 1);
        }
    }

    peakL_ = std::max(blkPeakL, peakL_ * 0.88f);
    peakR_ = std::max(blkPeakR, peakR_ * 0.88f);
    for (size_t v = 0u; v < kNumVoices; ++v)
        voiceLevels_[v] = std::max(blkVoicePeak[v], voiceLevels_[v] * 0.86f);
}

void Sq80Engine::copyScope(float dst[kScopeSize]) const noexcept {
    if (dst == nullptr)
        return;
    for (int i = 0; i < kScopeSize; ++i)
        dst[i] = scopeRing_[static_cast<size_t>((scopePos_ + i) & (kScopeSize - 1))];
}

bool Sq80Engine::isSilent() const noexcept {
    if (std::abs(dcY1L_) > 1e-6f || std::abs(dcY1R_) > 1e-6f)
        return false;
    for (const Cem3379Voice& vc : cem3379_) {
        if (vc.currentVca() > 1e-6f)
            return false;
    }
    return true;
}

void Sq80Engine::decayMeters() noexcept {
    masterGainCur_ = masterGainTarget_ = masterGain_;
    masterGainLeft_ = 0;
    peakL_ = (peakL_ * 0.88f < 1e-6f) ? 0.0f : (peakL_ * 0.88f);
    peakR_ = (peakR_ * 0.88f < 1e-6f) ? 0.0f : (peakR_ * 0.88f);
    for (float& lvl : voiceLevels_)
        lvl = (lvl * 0.86f < 1e-6f) ? 0.0f : (lvl * 0.86f);
}

} // namespace sq80
