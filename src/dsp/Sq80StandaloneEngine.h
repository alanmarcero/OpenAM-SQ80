// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "dsp/Cem3379Voice.h"
#include "sysex/Sq80Patch.h"

#include <array>
#include <cstdint>

namespace sq80 {

// Clean-room zero-ROM 8-voice fallback engine with 75 mathematically synthesized
// additive/FM/noise waveforms (zero proprietary ROM samples) sharing Cem3379Voice.
class Sq80StandaloneEngine {
public:
    static constexpr int kNumVoices = 8;
    static constexpr int kTableSize = 256;
    static constexpr int kScopeSize = 256;

    Sq80StandaloneEngine() noexcept;

    void prepare(double sampleRate) noexcept;
    void reset() noexcept;
    void setPatch(const Sq80Patch& patch) noexcept { patch_ = patch; }
    void setMasterGain(float linearGain) noexcept { masterGain_ = linearGain; }
    void setPitchBend(float normNeg1To1) noexcept { pitchBend_ = normNeg1To1; }
    void setModWheel(float norm0To1) noexcept { modWheel_ = norm0To1; }
    void setChannelAftertouch(float norm0To1) noexcept { channelAt_ = norm0To1; }
    void setSustain(bool down) noexcept;

    void noteOn(int midiNote, int velocity) noexcept;
    void noteOff(int midiNote) noexcept;
    void polyAftertouch(int midiNote, int pressure) noexcept;
    void allNotesOff() noexcept;
    void allSoundOff() noexcept;

    void renderBlock(float* outL, float* outR, int numSamples) noexcept;

    const std::array<float, kNumVoices>& voiceLevels() const noexcept { return voiceLevels_; }
    float peakL() const noexcept { return peakL_; }
    float peakR() const noexcept { return peakR_; }
    void copyScope(float dst[kScopeSize]) const noexcept;

    // Copies one normalized 128-point waveform preview for the UI oscillator card.
    void copyWavePreview(int waveIndex, float dst128[128]) const noexcept;

private:
    struct EnvState {
        int stage = 0; // 0=idle, 1=T1, 2=T2, 3=T3(hold), 4=T4(rel)
        float value = 0.0f;
        float velScale = 1.0f;
    };

    struct LfoState {
        float phase = 0.0f;
        float delayEnv = 0.0f;
        float held = 0.0f;
    };

    struct Voice {
        bool active = false;
        bool gate = false;
        bool sustained = false;
        int note = 60;
        float vel = 0.0f;
        float pressure = 0.0f;
        uint32_t age = 0u;
        std::array<double, 3> oscPhase{};
        std::array<EnvState, 4> env{};
        std::array<LfoState, 3> lfo{};
        Cem3379Voice filter{};
    };

    void buildSynthWaves() noexcept;
    static float timeToSec(uint8_t t0To63) noexcept;
    static float stepEnv(EnvState& e, const Sq80Env& spec, float dt, bool gate, bool unipolar) noexcept;
    static float stepLfo(LfoState& l, const Sq80Lfo& spec, float dt, uint32_t& rng, float modVal) noexcept;
    float evalMod(const Voice& v, uint8_t src, const float envVal[4], const float lfoVal[3]) const noexcept;
    float sampleTable(uint8_t wave, double phase) const noexcept;
    int allocateVoice(int note) noexcept;

    std::array<std::array<float, kTableSize>, kNumWaves> tables_{};
    std::array<Voice, kNumVoices> voices_{};
    std::array<float, kNumVoices> voiceLevels_{};
    std::array<float, kScopeSize> scopeRing_{};
    int scopePos_ = 0;

    Sq80Patch patch_ = makeInitPatch();
    double sampleRate_ = 48000.0;
    float masterGain_ = 1.0f;
    float masterGainCur_ = -1.0f;
    float masterGainTarget_ = 1.0f;
    float masterGainStep_ = 0.0f;
    int masterGainLen_ = 240;
    int masterGainLeft_ = 0;
    float pitchBend_ = 0.0f;
    float modWheel_ = 0.0f;
    float channelAt_ = 0.0f;
    bool sustain_ = false;
    uint32_t noteCounter_ = 0u;
    int roundRobin_ = 0;
    uint32_t rng_ = 0x13579BDFu;
    float peakL_ = 0.0f;
    float peakR_ = 0.0f;
};

} // namespace sq80
