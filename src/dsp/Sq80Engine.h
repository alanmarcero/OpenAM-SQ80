// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <cstddef>

#include "dsp/Cem3379Voice.h"
#include "hw/Sq80Board.h"

#include <array>
#include <cstdint>

namespace sq80 {

// Hardware audio synthesis engine: steps the 2 MHz Sq80Board, resamples the 38,461.53846 Hz
// ES5503 DOC via exact boxcar ZOH integration (or Catmull-Rom interpolation), and drives
// 8 circuit-modeled CEM3379 analog VCF/VCA/Pan stages.
class Sq80Engine {
public:
    static constexpr int kNumVoices = 8;
    static constexpr int kScopeSize = 256;

    Sq80Engine() noexcept;

    void prepare(double sampleRate) noexcept;
    void resetAudio() noexcept;

    void setAuthenticDac(bool authentic) noexcept { authenticDac_ = authentic; }
    bool authenticDac() const noexcept { return authenticDac_; }
    void setTurboMidi(bool turbo) noexcept { turboMidi_ = turbo; }
    bool turboMidi() const noexcept { return turboMidi_; }
    void setMasterGain(float linearGain) noexcept { masterGain_ = linearGain; }

    void renderBlock(Sq80Board& board, float* outL, float* outR, int numSamples) noexcept;
    bool isSilent() const noexcept;
    void decayMeters() noexcept;

    const std::array<float, kNumVoices>& voiceLevels() const noexcept { return voiceLevels_; }
    float peakL() const noexcept { return peakL_; }
    float peakR() const noexcept { return peakR_; }
    void copyScope(float dst[kScopeSize]) const noexcept;

private:
    static float flushDenorm(float v) noexcept { return (std::abs(v) < 1e-20f) ? 0.0f : v; }
    static float fastTanhf(float x) noexcept;
    void stepDocTick(Sq80Board& board) noexcept;
    float filterVoice(size_t v, float x) noexcept;

    double sampleRate_ = 48000.0;
    double cpuCyclesPerSample_ = 0.0;
    double cpuCycleAccum_ = 0.0;
    int cpuGridPos_ = 0; // Samples into the current CPU sub-block
    double docTickAccum_ = 0.0;
    bool authenticDac_ = true;
    bool turboMidi_ = true;
    float masterGain_ = 1.0f;
    float masterGainCur_ = -1.0f;
    float masterGainTarget_ = 1.0f;
    float masterGainStep_ = 0.0f;
    int masterGainLen_ = 240;
    int masterGainLeft_ = 0;

    float reconB0_ = 1.0f, reconB1_ = 0.0f, reconB2_ = 0.0f, reconA1_ = 0.0f, reconA2_ = 0.0f;
    float bqB0_ = 1.0f, bqB1_ = 0.0f, bqB2_ = 0.0f, bqA1_ = 0.0f, bqA2_ = 0.0f;
    float dcCoeff_ = 0.999f;

    std::array<std::array<float, 4>, kNumVoices> voiceHist_{};
    std::array<float, kNumVoices> voiceBoxcar_{};
    std::array<float, kNumVoices> reconLp1_{};
    std::array<float, kNumVoices> reconLp2_{};
    std::array<float, kNumVoices> smoothBqZ1_{};
    std::array<float, kNumVoices> smoothBqZ2_{};
    std::array<Cem3379Voice, kNumVoices> cem3379_{};
    std::array<float, kNumVoices> voiceLevels_{};

    float dcX1L_ = 0.0f, dcY1L_ = 0.0f, dcX1R_ = 0.0f, dcY1R_ = 0.0f;
    float peakL_ = 0.0f, peakR_ = 0.0f;
    std::array<float, kScopeSize> scopeRing_{};
    int scopePos_ = 0;
};

} // namespace sq80
