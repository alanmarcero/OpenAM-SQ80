// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "suite/AnalogUnisonStrip.h"
#include "sysex/Sq80Patch.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace sq80_params {

enum class Kind : uint8_t {
    Int = 0,
    SignedInt,
    Bool,
    Wave,
    ModSrc,
    LfoWave,
    FloatDb
};

struct Spec {
    const char* id;
    const char* label;
    Kind kind;
    int minVal;
    int maxVal;
    int defVal;
    int (*get)(const sq80::Sq80Patch&) noexcept;
    void (*set)(sq80::Sq80Patch&, int) noexcept;
};

#define SQ80_ENV_SPECS(N, I) \
    {"env" #N "_l1", "L1", Kind::SignedInt, -63, 63, 63, [](const sq80::Sq80Patch& p) noexcept { return int(p.env[I].l1); }, [](sq80::Sq80Patch& p, int v) noexcept { p.env[I].l1 = int8_t(v); }}, \
    {"env" #N "_l2", "L2", Kind::SignedInt, -63, 63, (I == 3 ? 54 : 63), [](const sq80::Sq80Patch& p) noexcept { return int(p.env[I].l2); }, [](sq80::Sq80Patch& p, int v) noexcept { p.env[I].l2 = int8_t(v); }}, \
    {"env" #N "_l3", "L3", Kind::SignedInt, -63, 63, (I == 3 ? 48 : 63), [](const sq80::Sq80Patch& p) noexcept { return int(p.env[I].l3); }, [](sq80::Sq80Patch& p, int v) noexcept { p.env[I].l3 = int8_t(v); }}, \
    {"env" #N "_t1", "T1", Kind::Int, 0, 63, 0, [](const sq80::Sq80Patch& p) noexcept { return int(p.env[I].t1); }, [](sq80::Sq80Patch& p, int v) noexcept { p.env[I].t1 = uint8_t(v); }}, \
    {"env" #N "_t2", "T2", Kind::Int, 0, 63, (I == 3 ? 18 : 20), [](const sq80::Sq80Patch& p) noexcept { return int(p.env[I].t2); }, [](sq80::Sq80Patch& p, int v) noexcept { p.env[I].t2 = uint8_t(v); }}, \
    {"env" #N "_t3", "T3", Kind::Int, 0, 63, (I == 3 ? 24 : 30), [](const sq80::Sq80Patch& p) noexcept { return int(p.env[I].t3); }, [](sq80::Sq80Patch& p, int v) noexcept { p.env[I].t3 = uint8_t(v); }}, \
    {"env" #N "_t4", "T4", Kind::Int, 0, 63, (I == 3 ? 18 : 20), [](const sq80::Sq80Patch& p) noexcept { return int(p.env[I].t4); }, [](sq80::Sq80Patch& p, int v) noexcept { p.env[I].t4 = uint8_t(v); }}, \
    {"env" #N "_r2", "2R", Kind::Bool, 0, 1, 0, [](const sq80::Sq80Patch& p) noexcept { return p.env[I].secondRel ? 1 : 0; }, [](sq80::Sq80Patch& p, int v) noexcept { p.env[I].secondRel = (v != 0); }}, \
    {"env" #N "_lv", "LV", Kind::Int, 0, 63, (I == 3 ? 16 : 0), [](const sq80::Sq80Patch& p) noexcept { return int(p.env[I].lv); }, [](sq80::Sq80Patch& p, int v) noexcept { p.env[I].lv = uint8_t(v); }}, \
    {"env" #N "_t1v", "T1V", Kind::Int, 0, 63, 0, [](const sq80::Sq80Patch& p) noexcept { return int(p.env[I].t1v); }, [](sq80::Sq80Patch& p, int v) noexcept { p.env[I].t1v = uint8_t(v); }}, \
    {"env" #N "_tk", "E" #N " TK", Kind::Int, 0, 63, 0, [](const sq80::Sq80Patch& p) noexcept { return int(p.env[I].tk); }, [](sq80::Sq80Patch& p, int v) noexcept { p.env[I].tk = uint8_t(v); }}

#define SQ80_LFO_SPECS(N, I) \
    {"lfo" #N "_freq", "FREQ", Kind::Int, 0, 63, 20, [](const sq80::Sq80Patch& p) noexcept { return int(p.lfo[I].freq); }, [](sq80::Sq80Patch& p, int v) noexcept { p.lfo[I].freq = uint8_t(v); }}, \
    {"lfo" #N "_wave", "WAV", Kind::LfoWave, 0, 3, 0, [](const sq80::Sq80Patch& p) noexcept { return int(p.lfo[I].wave); }, [](sq80::Sq80Patch& p, int v) noexcept { p.lfo[I].wave = uint8_t(v); }}, \
    {"lfo" #N "_l1", "L1", Kind::Int, 0, 63, 0, [](const sq80::Sq80Patch& p) noexcept { return int(p.lfo[I].l1); }, [](sq80::Sq80Patch& p, int v) noexcept { p.lfo[I].l1 = uint8_t(v); }}, \
    {"lfo" #N "_l2", "L2", Kind::Int, 0, 63, 63, [](const sq80::Sq80Patch& p) noexcept { return int(p.lfo[I].l2); }, [](sq80::Sq80Patch& p, int v) noexcept { p.lfo[I].l2 = uint8_t(v); }}, \
    {"lfo" #N "_delay", "DLY", Kind::Int, 0, 63, 0, [](const sq80::Sq80Patch& p) noexcept { return int(p.lfo[I].delay); }, [](sq80::Sq80Patch& p, int v) noexcept { p.lfo[I].delay = uint8_t(v); }}, \
    {"lfo" #N "_mod", "MOD", Kind::ModSrc, 0, 15, 15, [](const sq80::Sq80Patch& p) noexcept { return int(p.lfo[I].modSrc); }, [](sq80::Sq80Patch& p, int v) noexcept { p.lfo[I].modSrc = uint8_t(v); }}, \
    {"lfo" #N "_reset", "RST", Kind::Bool, 0, 1, 0, [](const sq80::Sq80Patch& p) noexcept { return p.lfo[I].reset ? 1 : 0; }, [](sq80::Sq80Patch& p, int v) noexcept { p.lfo[I].reset = (v != 0); }}, \
    {"lfo" #N "_human", "HUM", Kind::Bool, 0, 1, 0, [](const sq80::Sq80Patch& p) noexcept { return p.lfo[I].human ? 1 : 0; }, [](sq80::Sq80Patch& p, int v) noexcept { p.lfo[I].human = (v != 0); }}

#define SQ80_OSC_SPECS(N, I) \
    {"osc" #N "_wave", "WAVE", Kind::Wave, 0, 74, 0, [](const sq80::Sq80Patch& p) noexcept { return int(p.osc[I].wave); }, [](sq80::Sq80Patch& p, int v) noexcept { p.osc[I].wave = uint8_t(v); }}, \
    {"osc" #N "_oct", "OCT", Kind::SignedInt, -3, 5, 0, [](const sq80::Sq80Patch& p) noexcept { return int(p.osc[I].oct); }, [](sq80::Sq80Patch& p, int v) noexcept { p.osc[I].oct = int8_t(v); }}, \
    {"osc" #N "_semi", "SEMI", Kind::Int, 0, 11, 0, [](const sq80::Sq80Patch& p) noexcept { return int(p.osc[I].semi); }, [](sq80::Sq80Patch& p, int v) noexcept { p.osc[I].semi = uint8_t(v); }}, \
    {"osc" #N "_fine", "FINE", Kind::Int, 0, 31, 0, [](const sq80::Sq80Patch& p) noexcept { return int(p.osc[I].fine); }, [](sq80::Sq80Patch& p, int v) noexcept { p.osc[I].fine = uint8_t(v); }}, \
    {"osc" #N "_m1src", "M1", Kind::ModSrc, 0, 15, 15, [](const sq80::Sq80Patch& p) noexcept { return int(p.osc[I].mod1Src); }, [](sq80::Sq80Patch& p, int v) noexcept { p.osc[I].mod1Src = uint8_t(v); }}, \
    {"osc" #N "_m1amt", "A1", Kind::SignedInt, -63, 63, 0, [](const sq80::Sq80Patch& p) noexcept { return int(p.osc[I].mod1Amt); }, [](sq80::Sq80Patch& p, int v) noexcept { p.osc[I].mod1Amt = int8_t(v); }}, \
    {"osc" #N "_m2src", "M2", Kind::ModSrc, 0, 15, 15, [](const sq80::Sq80Patch& p) noexcept { return int(p.osc[I].mod2Src); }, [](sq80::Sq80Patch& p, int v) noexcept { p.osc[I].mod2Src = uint8_t(v); }}, \
    {"osc" #N "_m2amt", "A2", Kind::SignedInt, -63, 63, 0, [](const sq80::Sq80Patch& p) noexcept { return int(p.osc[I].mod2Amt); }, [](sq80::Sq80Patch& p, int v) noexcept { p.osc[I].mod2Amt = int8_t(v); }}, \
    {"dca" #N "_on", "ON", Kind::Bool, 0, 1, (I == 0 ? 1 : 0), [](const sq80::Sq80Patch& p) noexcept { return p.osc[I].dcaOn ? 1 : 0; }, [](sq80::Sq80Patch& p, int v) noexcept { p.osc[I].dcaOn = (v != 0); }}, \
    {"dca" #N "_lvl", "LVL", Kind::Int, 0, 63, (I == 0 ? 63 : 0), [](const sq80::Sq80Patch& p) noexcept { return int(p.osc[I].dcaLevel); }, [](sq80::Sq80Patch& p, int v) noexcept { p.osc[I].dcaLevel = uint8_t(v); }}, \
    {"dca" #N "_m1src", "DM1", Kind::ModSrc, 0, 15, 15, [](const sq80::Sq80Patch& p) noexcept { return int(p.osc[I].dcaMod1Src); }, [](sq80::Sq80Patch& p, int v) noexcept { p.osc[I].dcaMod1Src = uint8_t(v); }}, \
    {"dca" #N "_m1amt", "DA1", Kind::SignedInt, -63, 63, 0, [](const sq80::Sq80Patch& p) noexcept { return int(p.osc[I].dcaMod1Amt); }, [](sq80::Sq80Patch& p, int v) noexcept { p.osc[I].dcaMod1Amt = int8_t(v); }}, \
    {"dca" #N "_m2src", "DM2", Kind::ModSrc, 0, 15, 15, [](const sq80::Sq80Patch& p) noexcept { return int(p.osc[I].dcaMod2Src); }, [](sq80::Sq80Patch& p, int v) noexcept { p.osc[I].dcaMod2Src = uint8_t(v); }}, \
    {"dca" #N "_m2amt", "DA2", Kind::SignedInt, -63, 63, 0, [](const sq80::Sq80Patch& p) noexcept { return int(p.osc[I].dcaMod2Amt); }, [](sq80::Sq80Patch& p, int v) noexcept { p.osc[I].dcaMod2Amt = int8_t(v); }}

inline const std::vector<Spec>& patchSpecs() {
    static const std::vector<Spec> kSpecs = {
        SQ80_OSC_SPECS(1, 0),
        SQ80_OSC_SPECS(2, 1),
        SQ80_OSC_SPECS(3, 2),
        SQ80_ENV_SPECS(1, 0),
        SQ80_ENV_SPECS(2, 1),
        SQ80_ENV_SPECS(3, 2),
        SQ80_ENV_SPECS(4, 3),
        SQ80_LFO_SPECS(1, 0),
        SQ80_LFO_SPECS(2, 1),
        SQ80_LFO_SPECS(3, 2),
        {"vcf_freq", "FREQ", Kind::Int, 0, 127, 100, [](const sq80::Sq80Patch& p) noexcept { return int(p.vcfFreq); }, [](sq80::Sq80Patch& p, int v) noexcept { p.vcfFreq = uint8_t(v); }},
        {"vcf_q", "RES", Kind::Int, 0, 31, 4, [](const sq80::Sq80Patch& p) noexcept { return int(p.vcfQ); }, [](sq80::Sq80Patch& p, int v) noexcept { p.vcfQ = uint8_t(v); }},
        {"vcf_kbd", "KBD", Kind::Int, 0, 63, 32, [](const sq80::Sq80Patch& p) noexcept { return int(p.vcfKbd); }, [](sq80::Sq80Patch& p, int v) noexcept { p.vcfKbd = uint8_t(v); }},
        {"vcf_m1src", "M1", Kind::ModSrc, 0, 15, 15, [](const sq80::Sq80Patch& p) noexcept { return int(p.vcfMod1Src); }, [](sq80::Sq80Patch& p, int v) noexcept { p.vcfMod1Src = uint8_t(v); }},
        {"vcf_m1amt", "A1", Kind::SignedInt, -63, 63, 0, [](const sq80::Sq80Patch& p) noexcept { return int(p.vcfMod1Amt); }, [](sq80::Sq80Patch& p, int v) noexcept { p.vcfMod1Amt = int8_t(v); }},
        {"vcf_m2src", "M2", Kind::ModSrc, 0, 15, 15, [](const sq80::Sq80Patch& p) noexcept { return int(p.vcfMod2Src); }, [](sq80::Sq80Patch& p, int v) noexcept { p.vcfMod2Src = uint8_t(v); }},
        {"vcf_m2amt", "A2", Kind::SignedInt, -63, 63, 0, [](const sq80::Sq80Patch& p) noexcept { return int(p.vcfMod2Amt); }, [](sq80::Sq80Patch& p, int v) noexcept { p.vcfMod2Amt = int8_t(v); }},
        {"dca4_amt", "ENV4", Kind::Int, 0, 63, 63, [](const sq80::Sq80Patch& p) noexcept { return int(p.dca4ModAmt); }, [](sq80::Sq80Patch& p, int v) noexcept { p.dca4ModAmt = uint8_t(v); }},
        {"dca4_pan", "PAN", Kind::Int, 0, 15, 8, [](const sq80::Sq80Patch& p) noexcept { return int(p.pan); }, [](sq80::Sq80Patch& p, int v) noexcept { p.pan = uint8_t(v); }},
        {"pan_msrc", "PMOD", Kind::ModSrc, 0, 15, 15, [](const sq80::Sq80Patch& p) noexcept { return int(p.panModSrc); }, [](sq80::Sq80Patch& p, int v) noexcept { p.panModSrc = uint8_t(v); }},
        {"pan_mamt", "PAMT", Kind::SignedInt, -63, 63, 0, [](const sq80::Sq80Patch& p) noexcept { return int(p.panModAmt); }, [](sq80::Sq80Patch& p, int v) noexcept { p.panModAmt = int8_t(v); }},
        {"mode_sync", "SYNC", Kind::Bool, 0, 1, 0, [](const sq80::Sq80Patch& p) noexcept { return p.sync ? 1 : 0; }, [](sq80::Sq80Patch& p, int v) noexcept { p.sync = (v != 0); if (p.sync) p.am = false; }},
        {"mode_am", "AM", Kind::Bool, 0, 1, 0, [](const sq80::Sq80Patch& p) noexcept { return p.am ? 1 : 0; }, [](sq80::Sq80Patch& p, int v) noexcept { p.am = (v != 0); if (p.am) p.sync = false; }},
        {"mode_mono", "MONO", Kind::Bool, 0, 1, 0, [](const sq80::Sq80Patch& p) noexcept { return p.mono ? 1 : 0; }, [](sq80::Sq80Patch& p, int v) noexcept { p.mono = (v != 0); }},
        {"mode_glide", "GLIDE", Kind::Int, 0, 63, 0, [](const sq80::Sq80Patch& p) noexcept { return int(p.glide); }, [](sq80::Sq80Patch& p, int v) noexcept { p.glide = uint8_t(v); }},
        {"mode_vc", "VC", Kind::Bool, 0, 1, 1, [](const sq80::Sq80Patch& p) noexcept { return p.vc ? 1 : 0; }, [](sq80::Sq80Patch& p, int v) noexcept { p.vc = (v != 0); }},
        {"mode_env", "ENV", Kind::Bool, 0, 1, 0, [](const sq80::Sq80Patch& p) noexcept { return p.envRestart ? 1 : 0; }, [](sq80::Sq80Patch& p, int v) noexcept { p.envRestart = (v != 0); }},
        {"mode_osc", "OSC", Kind::Bool, 0, 1, 0, [](const sq80::Sq80Patch& p) noexcept { return p.oscRestart ? 1 : 0; }, [](sq80::Sq80Patch& p, int v) noexcept { p.oscRestart = (v != 0); }},
        {"mode_cyc", "CYC", Kind::Bool, 0, 1, 0, [](const sq80::Sq80Patch& p) noexcept { return p.cyc ? 1 : 0; }, [](sq80::Sq80Patch& p, int v) noexcept { p.cyc = (v != 0); }},
        {"split_on", "SPLT", Kind::Bool, 0, 1, 0, [](const sq80::Sq80Patch& p) noexcept { return p.splitOn ? 1 : 0; }, [](sq80::Sq80Patch& p, int v) noexcept { p.splitOn = (v != 0); }},
        {"split_pt", "KEY", Kind::Int, 0, 127, 60, [](const sq80::Sq80Patch& p) noexcept { return int(p.splitPoint); }, [](sq80::Sq80Patch& p, int v) noexcept { p.splitPoint = uint8_t(v); }},
        {"split_prog", "SPRG", Kind::Int, 0, 119, 0, [](const sq80::Sq80Patch& p) noexcept { return int(std::min<int>(p.splitProg, 119)); }, [](sq80::Sq80Patch& p, int v) noexcept { p.splitProg = uint8_t(v); }},
        {"layer_on", "LAYR", Kind::Bool, 0, 1, 0, [](const sq80::Sq80Patch& p) noexcept { return p.layerOn ? 1 : 0; }, [](sq80::Sq80Patch& p, int v) noexcept { p.layerOn = (v != 0); }},
        {"layer_prog", "LPRG", Kind::Int, 0, 119, 0, [](const sq80::Sq80Patch& p) noexcept { return int(std::min<int>(p.layerProg, 119)); }, [](sq80::Sq80Patch& p, int v) noexcept { p.layerProg = uint8_t(v); }},
    };
    return kSpecs;
}

#undef SQ80_ENV_SPECS
#undef SQ80_LFO_SPECS
#undef SQ80_OSC_SPECS

inline const Spec* findSpec(const char* id) noexcept {
    for (const auto& s : patchSpecs()) {
        if (std::strcmp(s.id, id) == 0)
            return &s;
    }
    return nullptr;
}

inline juce::String formatValue(const Spec& s, int v) {
    if (s.kind == Kind::Bool) return (v != 0) ? "ON" : "OFF";
    if (s.kind == Kind::Wave) return juce::String(sq80::kWaveNames[static_cast<size_t>(std::clamp(v, 0, sq80::kNumWaves - 1))]);
    if (s.kind == Kind::ModSrc) return juce::String(sq80::kModSourceNames[static_cast<size_t>(std::clamp(v, 0, sq80::kNumModSources - 1))]);
    if (s.kind == Kind::LfoWave) return juce::String(sq80::kLfoWaveNames[static_cast<size_t>(std::clamp(v, 0, 3))]);
    if (s.kind == Kind::SignedInt && v > 0) return "+" + juce::String(v);
    return juce::String(v);
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (const auto& s : patchSpecs()) {
        const bool isMeta = (std::strcmp(s.id, "mode_sync") == 0 || std::strcmp(s.id, "mode_am") == 0);
        const Spec* specPtr = &s;
        layout.add(std::make_unique<juce::AudioParameterInt>(
            juce::ParameterID{s.id, 1}, juce::String(s.id), s.minVal, s.maxVal, s.defVal,
            juce::AudioParameterIntAttributes()
                .withMeta(isMeta)
                .withStringFromValueFunction([specPtr](int v, int) { return formatValue(*specPtr, v); })));
    }
    layout.add(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"master_vol", 1}, "Master Volume",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.80f,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([](float v, int) { return juce::String(juce::roundToInt(v * 100.0f)) + "%"; })
            .withValueFromStringFunction([](const juce::String& s) {
                const auto clean = s.trim();
                if (clean.endsWithChar('%'))
                    return clean.dropLastCharacters(1).trim().getFloatValue() * 0.01f;
                const float raw = clean.getFloatValue();
                return (raw > 1.0f) ? (raw * 0.01f) : raw;
            })));
    layout.add(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{"data_slider", 1}, "Data Entry", 0, 127, 64));
    layout.add(suite::createAnalogUnisonParamGroup());
    return layout;
}

} // namespace sq80_params
