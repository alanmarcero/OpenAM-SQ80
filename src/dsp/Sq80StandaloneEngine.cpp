// SPDX-License-Identifier: MPL-2.0
#include "dsp/Sq80StandaloneEngine.h"

#include <algorithm>
#include <cmath>

namespace sq80 {

namespace {

constexpr double kTwoPi = 6.28318530717958647692;

float nextRand(uint32_t& state) noexcept {
    state = state * 1664525u + 1013904223u;
    return static_cast<float>(static_cast<int32_t>(state >> 8) - 8388608) * (1.0f / 8388608.0f);
}

void normalizeTable(std::array<float, Sq80StandaloneEngine::kTableSize>& t) noexcept {
    float peak = 0.001f;
    for (float v : t)
        peak = std::max(peak, std::abs(v));
    const float inv = 1.0f / peak;
    for (float& v : t)
        v *= inv;
}

} // namespace

Sq80StandaloneEngine::Sq80StandaloneEngine() noexcept {
    buildSynthWaves();
    prepare(48000.0);
}

void Sq80StandaloneEngine::buildSynthWaves() noexcept {
    uint32_t seed = 0x5180CAFEu;
    for (int w = 0; w < kNumWaves; ++w) {
        auto& tbl = tables_[static_cast<size_t>(w)];
        for (int i = 0; i < kTableSize; ++i) {
            const double ph = static_cast<double>(i) / static_cast<double>(kTableSize);
            const double ang = ph * kTwoPi;
            double s = std::sin(ang);

            if (w == 0 || w == 32) { // SAW / SAW 2
                s = 0.0;
                const int maxH = (w == 0) ? 20 : 12;
                for (int h = 1; h <= maxH; ++h)
                    s += std::sin(ang * h) / static_cast<double>(h);
            }
            if (w == 1 || w == 47 || w == 52 || w == 53) { // BELL / METAL / CHIME
                const double r = 1.0 + 0.37 * static_cast<double>(w % 5);
                s = std::sin(ang) + 0.65 * std::sin(ang * r * 2.0) + 0.35 * std::sin(ang * 5.0 + 0.8);
            }
            if (w == 3 || w == 25) { // SQUARE / SQR 2
                s = 0.0;
                for (int h = 1; h <= 19; h += 2)
                    s += std::sin(ang * h) / static_cast<double>(h);
            }
            if (w == 4 || w == 24) { // PULSE / PULSE 2
                const double pw = (w == 4) ? 0.25 : 0.14;
                s = (ph < pw) ? 1.0 : -1.0;
            }
            if (w == 5 || w == 6 || w == 7 || w == 51 || w == 69 || w >= 70) { // NOISE / STEAM / HI-HAT / DRUMS
                s = static_cast<double>(nextRand(seed));
                if (w == 6) s = 0.6 * s + 0.4 * std::sin(ang * 3.0);
                if (w == 7 || w >= 70) s = 0.5 * s + 0.5 * std::sin(ang * static_cast<double>(1 + (w % 4)));
            }
            if (w == 33) { // TRIANG
                s = 1.0 - 4.0 * std::abs(ph - 0.5);
            }
            if (w == 26 || w == 30 || w == 31) { // OCTAVES / OCT+5
                s = std::sin(ang) + 0.7 * std::sin(ang * 2.0) + ((w == 31) ? 0.6 * std::sin(ang * 3.0) : 0.5 * std::sin(ang * 4.0));
                if (w == 26) s += 0.35 * std::sin(ang * 8.0);
            }
            if (w >= 8 && w <= 74 && w != 24 && w != 25 && w != 26 && w != 30 && w != 31
                && w != 32 && w != 33 && w != 47 && w != 51 && w != 52 && w != 53 && w != 69 && w < 70) {
                // Distinct deterministic additive/formant spectra per named SQ-80 wave slot.
                const double center = 2.0 + static_cast<double>((w * 5) % 14);
                const double spread = 1.2 + static_cast<double>(w % 5) * 0.7;
                const bool oddOnly = (w == 14 || w == 34 || w == 35 || w == 42);
                const double decay = (w >= 54) ? std::exp(-ph * 4.5) : 1.0;
                s = 0.0;
                for (int h = 1; h <= 16; h += oddOnly ? 2 : 1) {
                    const double d = (static_cast<double>(h) - center) / spread;
                    const double amp = (1.0 / std::sqrt(static_cast<double>(h))) * (0.35 + std::exp(-0.5 * d * d));
                    s += amp * std::sin(ang * h + static_cast<double>((w * h) % 7) * 0.25);
                }
                s *= decay;
            }
            tbl[static_cast<size_t>(i)] = static_cast<float>(s);
        }
        normalizeTable(tbl);
    }
}

void Sq80StandaloneEngine::prepare(double sampleRate) noexcept {
    sampleRate_ = std::max(sampleRate, 8000.0);
    masterGainLen_ = std::max(1, static_cast<int>(std::lround(sampleRate_ * 0.005)));
    for (Voice& v : voices_)
        v.filter.prepare(sampleRate_);
    reset();
}

void Sq80StandaloneEngine::reset() noexcept {
    for (Voice& v : voices_) {
        v.active = false;
        v.gate = false;
        v.sustained = false;
        v.oscPhase.fill(0.0);
        for (EnvState& e : v.env) e = EnvState{};
        for (LfoState& l : v.lfo) l = LfoState{};
        v.filter.reset();
    }
    voiceLevels_.fill(0.0f);
    scopeRing_.fill(0.0f);
    scopePos_ = 0;
    sustain_ = false;
    peakL_ = 0.0f;
    peakR_ = 0.0f;
    masterGainCur_ = -1.0f;
    masterGainLeft_ = 0;
}

namespace {

float fastTanhF(float x) noexcept {
    const float a = std::abs(x);
    if (a <= 2.5f) {
        const float x2 = x * x;
        return x * (135135.0f + x2 * (17325.0f + x2 * (378.0f + x2)))
                 / (135135.0f + x2 * (62370.0f + x2 * (3150.0f + 28.0f * x2)));
    }
    if (a >= 9.0f)
        return x > 0.0f ? 1.0f : -1.0f;
    return std::tanh(x);
}

inline double exactExp2D(double x) noexcept {
    return std::exp2(std::clamp(x, -20.0, 20.0));
}

const std::array<float, 64>& envTimeLut() noexcept {
    static const std::array<float, 64> lut = [] {
        std::array<float, 64> t{};
        for (int i = 0; i < 64; ++i)
            t[static_cast<size_t>(i)] = 0.008f * std::pow(1800.0f, static_cast<float>(i) / 63.0f);
        return t;
    }();
    return lut;
}

const std::array<float, 64>& dcaGainLut() noexcept {
    static const std::array<float, 64> lut = [] {
        static constexpr int kKnots[9] = { 0, 8, 16, 24, 32, 40, 48, 56, 63 };
        static constexpr float kDb[9] = { -80.0f, -24.21f, -22.16f, -20.50f, -17.37f, -13.43f, -8.51f, -3.06f, 0.0f };
        std::array<float, 64> g{};
        g[0] = 0.0f;
        for (int i = 1; i < 64; ++i) {
            float db = 0.0f;
            for (int k = 0; k < 8; ++k) {
                if (i >= kKnots[k] && i <= kKnots[k + 1]) {
                    const float f = static_cast<float>(i - kKnots[k]) / static_cast<float>(kKnots[k + 1] - kKnots[k]);
                    db = kDb[k] + f * (kDb[k + 1] - kDb[k]);
                    break;
                }
            }
            g[static_cast<size_t>(i)] = std::pow(10.0f, db * 0.05f);
        }
        return g;
    }();
    return lut;
}

const std::array<float, 64>& lfoFreqLut() noexcept {
    static const std::array<float, 64> lut = [] {
        std::array<float, 64> t{};
        for (int i = 0; i < 64; ++i)
            t[static_cast<size_t>(i)] = 0.10f + (18.68f * static_cast<float>(i) / 63.0f);
        return t;
    }();
    return lut;
}

} // namespace

float Sq80StandaloneEngine::timeToSec(uint8_t t0To63) noexcept {
    return envTimeLut()[static_cast<size_t>(std::min<int>(t0To63, 63))];
}

float Sq80StandaloneEngine::stepEnv(EnvState& e, const Sq80Env& spec, float dt, bool gate, bool unipolar) noexcept {
    if (e.stage == 0)
        return 0.0f;
    if (!gate && e.stage < 4)
        e.stage = 4;

    const float scale = (1.0f / 63.0f) * e.velScale;
    const float l1 = (unipolar ? std::max(0.0f, float(spec.l1)) : float(spec.l1)) * scale;
    const float l2 = (unipolar ? std::max(0.0f, float(spec.l2)) : float(spec.l2)) * scale;
    const float l3 = (unipolar ? std::max(0.0f, float(spec.l3)) : float(spec.l3)) * scale;

    float target = 0.0f;
    float dur = 0.01f;
    if (e.stage == 1) { target = l1; dur = timeToSec(spec.t1); }
    if (e.stage == 2) { target = l2; dur = timeToSec(spec.t2); }
    if (e.stage == 3) { target = l3; dur = timeToSec(spec.t3); }
    if (e.stage == 4) {
        // Exponential RC release avoids the abrupt cutoff of a finite-duration linear ramp.
        const float tau = std::max(timeToSec(spec.t4), 0.004f) * 0.24f;
        e.value *= std::exp(-dt / tau);
        if (std::abs(e.value) < 1.5e-3f) {
            e.value = 0.0f;
            e.stage = 0;
        }
        return e.value;
    }

    const float step = dt / std::max(dur, 0.001f);
    const float diff = target - e.value;
    if (std::abs(diff) <= step) {
        e.value = target;
        if (e.stage == 1 || e.stage == 2)
            ++e.stage;
        if (e.stage == 4)
            e.stage = 0;
        return e.value;
    }
    e.value += (diff > 0.0f ? step : -step);
    return e.value;
}

float Sq80StandaloneEngine::stepLfo(LfoState& l, const Sq80Lfo& spec, float dt, uint32_t& rng, float modVal) noexcept {
    const float hz = lfoFreqLut()[static_cast<size_t>(spec.freq & 0x3Fu)];
    l.phase += hz * dt;
    if (l.phase >= 1.0f) {
        l.phase -= std::floor(l.phase);
        l.held = nextRand(rng);
    }
    const float delaySec = 0.005f + 4.0f * (static_cast<float>(spec.delay & 0x3Fu) / 63.0f);
    l.delayEnv = std::min(1.0f, l.delayEnv + dt / delaySec);
    const float l1 = static_cast<float>(spec.l1 & 0x3Fu);
    const float l2 = static_cast<float>(spec.l2 & 0x3Fu);
    const float blend = ((spec.modSrc & 0x0Fu) < 15u) ? std::clamp(modVal, 0.0f, 1.0f) : l.delayEnv;
    const float depth = (l1 + blend * (l2 - l1)) / 63.0f;
    float w = 0.0f;
    if (spec.wave == 0u) w = 1.0f - 4.0f * std::abs(l.phase - 0.5f);
    if (spec.wave == 1u) w = 2.0f * l.phase - 1.0f;
    if (spec.wave == 2u) w = (l.phase < 0.5f) ? 1.0f : -1.0f;
    if (spec.wave == 3u) w = l.held;
    return w * depth;
}

float Sq80StandaloneEngine::evalMod(const Voice& v, uint8_t src, const float envVal[4], const float lfoVal[3]) const noexcept {
    switch (src & 0x0Fu) {
        case 0u: return lfoVal[0];
        case 1u: return lfoVal[1];
        case 2u: return lfoVal[2];
        case 3u: return envVal[0];
        case 4u: return envVal[1];
        case 5u: return envVal[2];
        case 6u: return envVal[3];
        case 7u: return v.vel;
        case 8u: return v.vel * v.vel;
        case 9u: return (static_cast<float>(v.note) - 60.0f) / 60.0f;
        case 10u: return static_cast<float>(v.note) / 127.0f;
        case 11u: return modWheel_;
        case 14u: return std::max(v.pressure, channelAt_);
        default: return 0.0f;
    }
}

float Sq80StandaloneEngine::sampleTable(uint8_t wave, double phase) const noexcept {
    const auto& tbl = tables_[static_cast<size_t>(std::min<int>(wave, kNumWaves - 1))];
    const double wrapped = phase - std::floor(phase);
    const double pos = wrapped * static_cast<double>(kTableSize);
    const int i0 = static_cast<int>(pos) & (kTableSize - 1);
    const int i1 = (i0 + 1) & (kTableSize - 1);
    const float frac = static_cast<float>(pos - std::floor(pos));
    return tbl[static_cast<size_t>(i0)] + frac * (tbl[static_cast<size_t>(i1)] - tbl[static_cast<size_t>(i0)]);
}

int Sq80StandaloneEngine::allocateVoice(int note) noexcept {
    if (patch_.mono)
        return 0;
    for (int i = 0; i < kNumVoices; ++i) {
        const int idx = (roundRobin_ + i) % kNumVoices;
        if (!voices_[static_cast<size_t>(idx)].active) {
            roundRobin_ = (idx + 1) % kNumVoices;
            return idx;
        }
    }
    int oldest = 0;
    for (int i = 1; i < kNumVoices; ++i) {
        if (voices_[static_cast<size_t>(i)].age < voices_[static_cast<size_t>(oldest)].age)
            oldest = i;
        if (voices_[static_cast<size_t>(i)].note == note)
            return i;
    }
    return oldest;
}

void Sq80StandaloneEngine::noteOn(int midiNote, int velocity) noexcept {
    if (velocity <= 0) {
        noteOff(midiNote);
        return;
    }
    const int vi = allocateVoice(midiNote);
    Voice& v = voices_[static_cast<size_t>(vi)];
    v.active = true;
    v.gate = true;
    v.sustained = false;
    v.note = std::clamp(midiNote, 0, 127);
    v.vel = static_cast<float>(std::clamp(velocity, 1, 127)) / 127.0f;
    v.pressure = 0.0f;
    v.age = ++noteCounter_;
    if (patch_.oscRestart)
        v.oscPhase.fill(0.0);
    for (size_t e = 0u; e < 4u; ++e) {
        v.env[e].stage = 1;
        if (patch_.envRestart || e == 3u)
            v.env[e].value = 0.0f;
        const float lv = static_cast<float>(patch_.env[e].lv & 0x3Fu) / 63.0f;
        v.env[e].velScale = (1.0f - lv) + lv * v.vel;
    }
    for (size_t l = 0u; l < 3u; ++l) {
        if (patch_.lfo[l].reset)
            v.lfo[l].phase = 0.0f;
        v.lfo[l].delayEnv = 0.0f;
    }
}

void Sq80StandaloneEngine::noteOff(int midiNote) noexcept {
    for (Voice& v : voices_) {
        if (!v.active || !v.gate || v.note != midiNote)
            continue;
        if (sustain_) {
            v.sustained = true;
            continue;
        }
        v.gate = false;
    }
}

void Sq80StandaloneEngine::setSustain(bool down) noexcept {
    sustain_ = down;
    if (down)
        return;
    for (Voice& v : voices_) {
        if (v.sustained) {
            v.sustained = false;
            v.gate = false;
        }
    }
}

void Sq80StandaloneEngine::polyAftertouch(int midiNote, int pressure) noexcept {
    const float p = static_cast<float>(std::clamp(pressure, 0, 127)) / 127.0f;
    for (Voice& v : voices_) {
        if (v.active && v.note == midiNote)
            v.pressure = p;
    }
}

void Sq80StandaloneEngine::allNotesOff() noexcept {
    sustain_ = false;
    for (Voice& v : voices_) {
        v.gate = false;
        v.sustained = false;
    }
}

void Sq80StandaloneEngine::allSoundOff() noexcept {
    reset();
}

void Sq80StandaloneEngine::renderBlock(float* outL, float* outR, int numSamples) noexcept {
    if (numSamples <= 0 || outL == nullptr || outR == nullptr)
        return;
    const double invSr = 1.0 / sampleRate_;
    const float dt = static_cast<float>(invSr);
    float blkPeakL = 0.0f;
    float blkPeakR = 0.0f;
    std::array<float, kNumVoices> blkVoicePeak{};

    for (int i = 0; i < numSamples; ++i) {
        float sumL = 0.0f;
        float sumR = 0.0f;

        for (size_t vi = 0u; vi < kNumVoices; ++vi) {
            Voice& v = voices_[vi];
            if (!v.active)
                continue;

            float envVal[4]{};
            for (size_t e = 0u; e < 4u; ++e)
                envVal[e] = stepEnv(v.env[e], patch_.env[e], dt, v.gate, e == 3u);
            if (v.env[3].stage == 0 && v.filter.currentVca() < 1.5e-5f) {
                v.active = false;
                continue;
            }

            float lfoVal[3]{};
            for (size_t l = 0u; l < 3u; ++l) {
                const float lMod = evalMod(v, patch_.lfo[l].modSrc, envVal, lfoVal);
                lfoVal[l] = stepLfo(v.lfo[l], patch_.lfo[l], dt, rng_, lMod);
            }

            float oscOut[3]{};
            for (size_t oi = 0u; oi < 3u; ++oi) {
                const Sq80Osc& os = patch_.osc[oi];
                const float m1Scale = ((os.mod1Src & 0x0Fu) <= 2u) ? 15.3f : 30.7f;
                const float m2Scale = ((os.mod2Src & 0x0Fu) <= 2u) ? 15.3f : 30.7f;
                const float m1 = evalMod(v, os.mod1Src, envVal, lfoVal) * (float(os.mod1Amt) / 63.0f) * m1Scale;
                const float m2 = evalMod(v, os.mod2Src, envVal, lfoVal) * (float(os.mod2Amt) / 63.0f) * m2Scale;
                const double semi = double(v.note) + double(os.oct) * 12.0 + double(os.semi)
                                  + (double(os.fine) / 32.0) + double(pitchBend_) * 2.0 + double(m1 + m2);
                const double hz = 440.0 * exactExp2D((semi - 69.0) * (1.0 / 12.0));
                const double prevPh = v.oscPhase[oi];
                v.oscPhase[oi] += hz * invSr;
                if (patch_.sync && oi == 0u && std::floor(v.oscPhase[0]) > std::floor(prevPh))
                    v.oscPhase[1] = 0.0;
                if (v.oscPhase[oi] >= 1.0)
                    v.oscPhase[oi] -= std::floor(v.oscPhase[oi]);

                if (!os.dcaOn)
                    continue;
                const float dm1 = evalMod(v, os.dcaMod1Src, envVal, lfoVal) * (float(os.dcaMod1Amt) / 63.0f);
                const float dm2 = evalMod(v, os.dcaMod2Src, envVal, lfoVal) * (float(os.dcaMod2Amt) / 63.0f);
                const float baseLvl = dcaGainLut()[static_cast<size_t>(std::clamp<int>(os.dcaLevel, 0, 63))];
                const float lvl = std::clamp(baseLvl + dm1 + dm2, 0.0f, 1.0f);
                oscOut[oi] = sampleTable(os.wave, v.oscPhase[oi]) * lvl;
            }
            if (patch_.am)
                oscOut[1] *= 0.5f * (oscOut[0] + 1.0f);

            const float mix = (oscOut[0] + oscOut[1] + oscOut[2]) * 0.55f;
            const float fm1 = evalMod(v, patch_.vcfMod1Src, envVal, lfoVal) * (float(patch_.vcfMod1Amt) / 63.0f) * 0.486f;
            const float fm2 = evalMod(v, patch_.vcfMod2Src, envVal, lfoVal) * (float(patch_.vcfMod2Amt) / 63.0f) * 0.486f;
            // Match authentic OS v1.80 MIDI-0 keytrack anchor: delta_dac8 = note * vcfKbd / 32.
            const float kbd = (float(v.note) * float(patch_.vcfKbd)) / (32.0f * 255.0f);
            const float cutNorm = std::clamp(float(patch_.vcfFreq) / 127.0f + fm1 + fm2 + kbd, 0.0f, 1.0f);
            const float resNorm = std::clamp((float(patch_.vcfQ) / 31.0f) * 0.55f, 0.0f, 0.96f);
            const float env4Norm = std::clamp(envVal[3] * (float(patch_.dca4ModAmt) / 63.0f), 0.0f, 1.0f);
            const float vcaNorm = env4Norm * env4Norm;
            const float panMod = evalMod(v, patch_.panModSrc, envVal, lfoVal) * (float(patch_.panModAmt) / 63.0f) * 0.5f;
            const float panNorm = std::clamp(float(patch_.pan) / 15.0f + panMod, 0.0f, 1.0f);

            float vL = 0.0f, vR = 0.0f;
            v.filter.process(mix,
                             static_cast<uint16_t>(cutNorm * 65535.0f),
                             static_cast<uint16_t>(resNorm * 65535.0f),
                             static_cast<uint16_t>(vcaNorm * 65535.0f),
                             static_cast<uint16_t>(panNorm * 65535.0f),
                             vL, vR);
            sumL += vL;
            sumR += vR;
            blkVoicePeak[vi] = std::max(blkVoicePeak[vi], std::max(std::abs(vL), std::abs(vR)));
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

        const float yL = fastTanhF(sumL * 0.65f * masterGainCur_) * 0.95f;
        const float yR = fastTanhF(sumR * 0.65f * masterGainCur_) * 0.95f;
        outL[i] = yL;
        outR[i] = yR;
        blkPeakL = std::max(blkPeakL, std::abs(yL));
        blkPeakR = std::max(blkPeakR, std::abs(yR));
        if ((i & 1) == 0) {
            scopeRing_[static_cast<size_t>(scopePos_)] = 0.5f * (yL + yR);
            scopePos_ = (scopePos_ + 1) & (kScopeSize - 1);
        }
    }

    peakL_ = std::max(blkPeakL, peakL_ * 0.88f);
    peakR_ = std::max(blkPeakR, peakR_ * 0.88f);
    for (size_t v = 0u; v < kNumVoices; ++v)
        voiceLevels_[v] = std::max(blkVoicePeak[v], voiceLevels_[v] * 0.86f);
}

void Sq80StandaloneEngine::copyScope(float dst[kScopeSize]) const noexcept {
    if (dst == nullptr)
        return;
    for (int i = 0; i < kScopeSize; ++i)
        dst[i] = scopeRing_[static_cast<size_t>((scopePos_ + i) & (kScopeSize - 1))];
}

void Sq80StandaloneEngine::copyWavePreview(int waveIndex, float dst128[128]) const noexcept {
    if (dst128 == nullptr)
        return;
    const auto& tbl = tables_[static_cast<size_t>(std::clamp(waveIndex, 0, kNumWaves - 1))];
    for (int i = 0; i < 128; ++i)
        dst128[i] = tbl[static_cast<size_t>(i * 2)];
}

} // namespace sq80
