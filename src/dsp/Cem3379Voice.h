// SPDX-License-Identifier: MIT
//
// MIT License
//
// Copyright (c) 2026 Alan Marcero
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.
//
// Adapted from OpenAM-ProphetVS/dsp/Cem3379Voice.h for OpenAM-SQ80.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace sq80 {

// Circuit-modeled Curtis Electromusic CEM3379 Voltage-Controlled Signal Processor:
// 4-pole (24 dB/oct) resonant OTA low-pass filter (2x oversampled ZDF/TPT ladder
// with differential-pair tanh saturation and clean self-oscillation), VCA (DCA4),
// and dual-OTA stereo panner. Driven by SQ-80 AD7524 8-bit CV_MUX S&H registers
// ($68F0+v cutoff, $68E8+v resonance, $68D8+v pan, $68B8+v DCA4).
class Cem3379Voice {
public:
    void prepare(double sampleRate) noexcept {
        sampleRate_ = std::max(sampleRate, 8000.0);
        osRate_ = sampleRate_ * 2.0;
        // 1.8 ms RC de-zipper matches the 1 kHz / 4 ms AD7524 S&H refresh without stepping.
        cvAlpha_ = static_cast<float>(1.0 - std::exp(-1.0 / (0.0018 * sampleRate_)));
        vcaRelAlpha_ = static_cast<float>(1.0 - std::exp(-1.0 / (0.010 * sampleRate_)));
        invOsPi_ = 3.14159265358979323846 / osRate_;
        maxFc_ = std::min(19500.0, osRate_ * 0.43);
        reset();
    }

    void reset() noexcept {
        for (double& st : s_)
            st = 0.0;
        prevIn_ = 0.0;
        cutoffSmooth_ = 0.5f;
        resSmooth_ = 0.0f;
        vcaSmooth_ = 0.0f;
        panSmooth_ = 0.5f;
        cachedCut_ = -1.0f;
        cachedRes_ = -1.0f;
        cachedPan_ = -1.0f;
        G_ = 0.0;
        G2_ = 0.0;
        G3_ = 0.0;
        G4_ = 0.0;
        oneMinusG_ = 1.0;
        k_ = 0.0;
        inComp_ = 1.0;
        invDenom_ = 1.0;
        panL_ = 0.70710678f;
        panR_ = 0.70710678f;
    }

    void process8Bit(float inSample,
                     uint8_t cutoffDac,
                     uint8_t resDac,
                     uint8_t vcaDac,
                     uint8_t panDac,
                     float& outL,
                     float& outR) noexcept {
        // OS v1.80 parks idle voices at vcaDac=9 (+0.176 V CEM3379 cutoff threshold) and halts ES5503
        // oscillators there; curve the sub-threshold OTA toe smoothly into silence above 9.
        float vcaNorm = 0.0f;
        if (vcaDac > 9u) {
            const float u = static_cast<float>(vcaDac - 9u) * (1.0f / 246.0f);
            constexpr float kToe = 0.09f;
            vcaNorm = u;
            if (u < kToe) {
                const float t = u * (1.0f / kToe);
                vcaNorm = kToe * (t * t * t) * (3.0f - 2.0f * t);
            }
        }
        process(inSample,
                static_cast<uint16_t>(cutoffDac) * 257u,
                static_cast<uint16_t>(resDac) * 257u,
                static_cast<uint16_t>(vcaNorm * 65535.0f + 0.5f),
                static_cast<uint16_t>(panDac) * 257u,
                outL,
                outR);
    }

    void process(float inSample,
                 uint16_t cutoffDac,
                 uint16_t resDac,
                 uint16_t vcaDac,
                 uint16_t panDac,
                 float& outL,
                 float& outR) noexcept {
        const float targetCut = static_cast<float>(cutoffDac) * (1.0f / 65535.0f);
        const float targetRes = static_cast<float>(resDac) * (1.0f / 65535.0f);
        const float targetVca = static_cast<float>(vcaDac) * (1.0f / 65535.0f);
        const float targetPan = static_cast<float>(panDac) * (1.0f / 65535.0f);

        const float vcaAlpha = (targetVca >= vcaSmooth_) ? cvAlpha_ : vcaRelAlpha_;
        cutoffSmooth_ = flushDenorm(cutoffSmooth_ + cvAlpha_ * (targetCut - cutoffSmooth_));
        resSmooth_ = flushDenorm(resSmooth_ + cvAlpha_ * (targetRes - resSmooth_));
        vcaSmooth_ = flushDenorm(vcaSmooth_ + vcaAlpha * (targetVca - vcaSmooth_));
        if (targetVca == 0.0f && vcaSmooth_ < 1.0e-7f)
            vcaSmooth_ = 0.0f;
        panSmooth_ = flushDenorm(panSmooth_ + cvAlpha_ * (targetPan - panSmooth_));

        updateCoefficients();

        if (isIdle(inSample, targetVca)) {
            outL = 0.0f;
            outR = 0.0f;
            return;
        }

        const double in1 = static_cast<double>(inSample);
        const double in0 = 0.5 * (prevIn_ + in1);
        prevIn_ = in1;

        const double y = 0.5 * (tickLadder(in0) + tickLadder(in1));
        const float vcaOut = static_cast<float>(y) * vcaSmooth_;

        outL = vcaOut * panL_;
        outR = vcaOut * panR_;
    }

    // Approximate CEM3379 cutoff frequency in Hz for the smoothed 0..1 cutoff CV.
    double currentCutoffHz() const noexcept {
        constexpr double kOctaves = 9.588714635962403;
        return std::clamp(24.0 * std::exp2(static_cast<double>(cutoffSmooth_) * kOctaves), 18.0, maxFc_);
    }

    float currentVca() const noexcept { return vcaSmooth_; }
    float currentCutoffNorm() const noexcept { return cutoffSmooth_; }
    float currentResNorm() const noexcept { return resSmooth_; }
    float currentPanNorm() const noexcept { return panSmooth_; }

private:
    static float flushDenorm(float v) noexcept {
        return (std::abs(v) < 1e-20f) ? 0.0f : v;
    }

    static double fastTanh(double x) noexcept {
        if (x >= 3.0)
            return 1.0;
        if (x <= -3.0)
            return -1.0;
        const double x2 = x * x;
        return x * (27.0 + x2) / (27.0 + 9.0 * x2);
    }

    bool isIdle(float inSample, float targetVca) const noexcept {
        return vcaSmooth_ == 0.0f && targetVca == 0.0f && inSample == 0.0f && prevIn_ == 0.0
            && s_[0] == 0.0 && s_[1] == 0.0 && s_[2] == 0.0 && s_[3] == 0.0
            && k_ < 3.95;
    }

    void updateCoefficients() noexcept {
        bool coeffDirty = false;
        if (std::abs(cutoffSmooth_ - cachedCut_) > 1e-6f) {
            cachedCut_ = cutoffSmooth_;
            const double fc = currentCutoffHz();
            const double x = fc * invOsPi_;
            const double g = (x < 0.35) ? (x * (15.0 - x * x) / (15.0 - 6.0 * x * x)) : std::tan(x);
            G_ = g / (1.0 + g);
            oneMinusG_ = 1.0 - G_;
            G2_ = G_ * G_;
            G3_ = G2_ * G_;
            G4_ = G2_ * G2_;
            coeffDirty = true;
        }

        if (std::abs(resSmooth_ - cachedRes_) > 1e-6f) {
            cachedRes_ = resSmooth_;
            // SQ-80 limits musical resonance (0..31) just shy of self-oscillation and drives
            // DAC 0xFF (~1.0) into clean self-oscillation during MASTER -> FILTER autotune.
            const double rNorm = std::clamp(static_cast<double>(resSmooth_), 0.0, 1.0);
            k_ = (rNorm > 0.0) ? (4.18 * std::pow(rNorm, 0.90)) : 0.0;
            inComp_ = 1.0 + k_;
            coeffDirty = true;
        }

        if (coeffDirty)
            invDenom_ = 1.0 / (1.0 + k_ * G4_);

        if (std::abs(panSmooth_ - cachedPan_) > 1e-6f) {
            cachedPan_ = panSmooth_;
            // CEM3379 datasheet law: complementary linear gains; sqrt(2) keeps the center level.
            const float p = std::clamp(panSmooth_, 0.0f, 1.0f);
            panL_ = (1.0f - p) * 1.41421356f;
            panR_ = p * 1.41421356f;
        }
    }

    double otaStage(double in, double& state) const noexcept {
        const double diff = in - state;
        const double satDiff = fastTanh(diff * 0.55) * (1.0 / 0.55);
        const double v = satDiff * G_;
        const double out = v + state;
        const double next = out + v;
        state = (std::abs(next) < 1e-24) ? 0.0 : next;
        return out;
    }

    double tickLadder(double x) noexcept {
        const double sum = (G3_ * s_[0] + G2_ * s_[1] + G_ * s_[2] + s_[3]) * oneMinusG_;
        const double uRaw = (x * inComp_ - k_ * sum) * invDenom_;
        const double u = fastTanh(uRaw * 0.90) * (1.0 / 0.90);
        const double y0 = otaStage(u, s_[0]);
        const double y1 = otaStage(y0, s_[1]);
        const double y2 = otaStage(y1, s_[2]);
        return otaStage(y2, s_[3]);
    }

    double sampleRate_ = 48000.0;
    double osRate_ = 96000.0;
    double invOsPi_ = 3.14159265358979323846 / 96000.0;
    double maxFc_ = 19500.0;
    float cvAlpha_ = 0.01f;
    float vcaRelAlpha_ = 0.002f;

    double s_[4]{};
    double prevIn_ = 0.0;
    float cutoffSmooth_ = 0.5f;
    float resSmooth_ = 0.0f;
    float vcaSmooth_ = 0.0f;
    float panSmooth_ = 0.5f;

    float cachedCut_ = -1.0f;
    float cachedRes_ = -1.0f;
    float cachedPan_ = -1.0f;
    double G_ = 0.0;
    double G2_ = 0.0;
    double G3_ = 0.0;
    double G4_ = 0.0;
    double oneMinusG_ = 1.0;
    double k_ = 0.0;
    double inComp_ = 1.0;
    double invDenom_ = 1.0;
    float panL_ = 0.70710678f;
    float panR_ = 0.70710678f;
};

} // namespace sq80
