// SPDX-License-Identifier: MPL-2.0
#include "sysex/Sq80Patch.h"

#include <algorithm>
#include <cstring>

namespace sq80 {

const std::array<const char*, kNumWaves> kWaveNames = {{
    "SAW", "BELL", "SINE", "SQUARE", "PULSE",
    "NOISE1", "NOISE2", "NOISE3", "BASS", "PIANO",
    "EL PNO", "VOICE1", "VOICE2", "KICK", "REED",
    "ORGAN", "SYNTH1", "SYNTH2", "SYNTH3", "FORMT1",
    "FORMT2", "FORMT3", "FORMT4", "FORMT5", "PULSE2",
    "SQR 2", "4 OCTS", "PRIME", "BASS 2", "E PNO2",
    "OCTAVE", "OCT+5", "SAW 2", "TRIANG", "REED 2",
    "REED 3", "GRIT 1", "GRIT 2", "GRIT 3", "GLINT1",
    "GLINT2", "GLINT3", "CLAV", "BRASS", "STRING",
    "DIGIT1", "DIGIT2", "BELL 2", "ALIEN", "BREATH",
    "VOICE3", "STEAM", "METAL", "CHIME", "BOWING",
    "PICK 1", "PICK 2", "MALLET", "SLAP", "PLINK",
    "PLUCK", "PLUNK", "CLICK", "CHIFF", "THUMP",
    "LOGDRM", "KICK 2", "SNARE", "TOMTOM", "HI-HAT",
    "DRUMS1", "DRUMS2", "DRUMS3", "DRUMS4", "DRUMS5"
}};

const std::array<const char*, kNumModSources> kModSourceNames = {{
    "LFO1", "LFO2", "LFO3", "ENV1",
    "ENV2", "ENV3", "ENV4", "VEL",
    "VEL-X", "KBD", "KBD2", "WHEEL",
    "PEDAL", "XCTRL", "PRESS", "*OFF*"
}};

const std::array<const char*, 4> kLfoWaveNames = {{"TRI", "SAW", "SQR", "NOI"}};

namespace {

int8_t decodeSignedShifted(uint8_t b) noexcept {
    // SQ-80 stores -63..+63 in bits 7..1 as two's complement shifted left by 1.
    const int v = static_cast<int>(static_cast<int8_t>(b)) >> 1;
    return static_cast<int8_t>(std::clamp(v, -63, 63));
}

uint8_t encodeSignedShifted(int v) noexcept {
    const int clamped = std::clamp(v, -63, 63);
    return static_cast<uint8_t>((clamped << 1) & 0xFE);
}

uint8_t clampU(int v, int lo, int hi) noexcept {
    return static_cast<uint8_t>(std::clamp(v, lo, hi));
}

void unpackEnv(const uint8_t* r, Sq80Env& e) noexcept {
    e.l1 = decodeSignedShifted(r[0]);
    e.l2 = decodeSignedShifted(r[1]);
    e.l3 = decodeSignedShifted(r[2]);
    e.t1 = static_cast<uint8_t>(r[3] & 0x3Fu);
    e.t2 = static_cast<uint8_t>(r[4] & 0x3Fu);
    e.t3 = static_cast<uint8_t>(r[5] & 0x3Fu);
    e.secondRel = (r[6] & 0x80u) != 0u;
    e.t4 = static_cast<uint8_t>(r[6] & 0x3Fu);
    e.lv = static_cast<uint8_t>((r[7] >> 2) & 0x3Fu);
    e.lvLowBits = static_cast<uint8_t>(r[7] & 0x03u);
    e.t1v = static_cast<uint8_t>(r[8] & 0x3Fu);
    e.tk = static_cast<uint8_t>(r[9] & 0x3Fu);
}

void packEnv(const Sq80Env& e, uint8_t* r) noexcept {
    r[0] = encodeSignedShifted(e.l1);
    r[1] = encodeSignedShifted(e.l2);
    r[2] = encodeSignedShifted(e.l3);
    r[3] = clampU(e.t1, 0, 63);
    r[4] = clampU(e.t2, 0, 63);
    r[5] = clampU(e.t3, 0, 63);
    r[6] = static_cast<uint8_t>(clampU(e.t4, 0, 63) | (e.secondRel ? 0x80u : 0x00u));
    r[7] = static_cast<uint8_t>(((clampU(e.lv, 0, 63) << 2) & 0xFCu) | (e.lvLowBits & 0x03u));
    r[8] = clampU(e.t1v, 0, 63);
    r[9] = clampU(e.tk, 0, 63);
}

int8_t decodeSigned7(uint8_t b) noexcept {
    // Low 7 bits store two's complement -64..+63 (bit 7 carries mode flags).
    const int v = static_cast<int>(static_cast<int8_t>(b << 1)) >> 1;
    return static_cast<int8_t>(std::clamp(v, -63, 63));
}

uint8_t encodeSigned7(int v) noexcept {
    return static_cast<uint8_t>(std::clamp(v, -63, 63) & 0x7F);
}

void unpackLfo(const uint8_t* r, Sq80Lfo& l) noexcept {
    l.freq = static_cast<uint8_t>(r[0] & 0x3Fu);
    l.wave = static_cast<uint8_t>((r[0] >> 6) & 0x03u);
    l.l1 = static_cast<uint8_t>(r[1] & 0x3Fu);
    l.l2 = static_cast<uint8_t>(r[2] & 0x3Fu);
    l.delay = static_cast<uint8_t>(r[3] & 0x3Fu);
    l.modSrc = static_cast<uint8_t>(((r[1] >> 4) & 0x0Cu) | ((r[2] >> 6) & 0x03u));
    l.human = (r[3] & 0x40u) != 0u;
    l.reset = (r[3] & 0x80u) != 0u;
}

void packLfo(const Sq80Lfo& l, uint8_t* r) noexcept {
    const uint8_t m = static_cast<uint8_t>(l.modSrc & 0x0Fu);
    r[0] = static_cast<uint8_t>(clampU(l.freq, 0, 63) | ((l.wave & 0x03u) << 6));
    r[1] = static_cast<uint8_t>(clampU(l.l1, 0, 63) | ((m & 0x0Cu) << 4));
    r[2] = static_cast<uint8_t>(clampU(l.l2, 0, 63) | ((m & 0x03u) << 6));
    r[3] = static_cast<uint8_t>(clampU(l.delay, 0, 63) | (l.human ? 0x40u : 0u) | (l.reset ? 0x80u : 0u));
}

void unpackOsc(const uint8_t* r, Sq80Osc& o) noexcept {
    const int semiTotal = static_cast<int>(r[0] & 0x7Fu);
    const int rel = semiTotal - 36;
    const int oct = (rel >= 0) ? (rel / 12) : ((rel - 11) / 12);
    o.oct = static_cast<int8_t>(std::clamp(oct, -3, 5));
    o.semi = static_cast<uint8_t>(std::clamp(rel - oct * 12, 0, 11));
    o.fine = static_cast<uint8_t>((r[1] >> 3) & 0x1Fu);
    // Low nibble = MOD1, high nibble = MOD2 (verified against live SQ-80 OS v1.80 VFD).
    o.mod1Src = static_cast<uint8_t>(r[2] & 0x0Fu);
    o.mod2Src = static_cast<uint8_t>((r[2] >> 4) & 0x0Fu);
    o.mod1Amt = decodeSignedShifted(r[3]);
    o.mod2Amt = decodeSignedShifted(r[4]);
    o.wave = clampU(r[5], 0, kNumWaves - 1);
    o.dcaOn = (r[6] & 0x80u) != 0u;
    o.dcaLevel = static_cast<uint8_t>((r[6] >> 1) & 0x3Fu);
    o.dcaMod1Src = static_cast<uint8_t>(r[7] & 0x0Fu);
    o.dcaMod2Src = static_cast<uint8_t>((r[7] >> 4) & 0x0Fu);
    o.dcaMod1Amt = decodeSignedShifted(r[8]);
    o.dcaMod2Amt = decodeSignedShifted(r[9]);
}

void packOsc(const Sq80Osc& o, uint8_t* r) noexcept {
    const int semiTotal = std::clamp((int(o.oct) + 3) * 12 + int(o.semi), 0, 107);
    r[0] = static_cast<uint8_t>(semiTotal);
    r[1] = static_cast<uint8_t>((clampU(o.fine, 0, 31) << 3) & 0xF8u);
    r[2] = static_cast<uint8_t>(((o.mod2Src & 0x0Fu) << 4) | (o.mod1Src & 0x0Fu));
    r[3] = encodeSignedShifted(o.mod1Amt);
    r[4] = encodeSignedShifted(o.mod2Amt);
    r[5] = clampU(o.wave, 0, kNumWaves - 1);
    r[6] = static_cast<uint8_t>((clampU(o.dcaLevel, 0, 63) << 1) | (o.dcaOn ? 0x80u : 0x00u));
    r[7] = static_cast<uint8_t>(((o.dcaMod2Src & 0x0Fu) << 4) | (o.dcaMod1Src & 0x0Fu));
    r[8] = encodeSignedShifted(o.dcaMod1Amt);
    r[9] = encodeSignedShifted(o.dcaMod2Amt);
}

void appendNibbles(std::vector<uint8_t>& out, const uint8_t* raw, size_t len) {
    for (size_t i = 0u; i < len; ++i) {
        out.push_back(static_cast<uint8_t>(raw[i] & 0x0Fu));
        out.push_back(static_cast<uint8_t>((raw[i] >> 4) & 0x0Fu));
    }
}

bool decodeNibbles(const uint8_t* nibs, size_t rawLen, uint8_t* out) noexcept {
    for (size_t i = 0u; i < rawLen; ++i) {
        const uint8_t lo = nibs[i * 2u];
        const uint8_t hi = nibs[i * 2u + 1u];
        if ((lo | hi) > 0x0Fu)
            return false;
        out[i] = static_cast<uint8_t>(lo | (hi << 4));
    }
    return true;
}

} // namespace

Sq80Patch makeInitPatch() noexcept {
    Sq80Patch p;
    p.osc[0].dcaOn = true;
    p.osc[0].dcaLevel = 63;
    p.osc[0].wave = 0; // SAW
    p.osc[1].dcaOn = false;
    p.osc[1].dcaLevel = 0;
    p.osc[2].dcaOn = false;
    p.osc[2].dcaLevel = 0;
    p.vcfFreq = 100;
    p.vcfQ = 4;
    p.dca4ModAmt = 63;
    p.env[3] = {63, 54, 48, 0, 18, 24, 18, false, 16, 0, 0};
    return p;
}

Sq80Patch unpackPatch(const uint8_t raw[kPatchSize]) noexcept {
    Sq80Patch p;
    for (int i = 0; i < 6; ++i) {
        const uint8_t c = raw[i];
        p.name[i] = (c >= 0x20u && c <= 0x7Eu) ? static_cast<char>(c) : ' ';
    }
    p.name[6] = '\0';

    for (size_t i = 0u; i < 4u; ++i)
        unpackEnv(raw + 6u + i * 10u, p.env[i]);
    for (size_t i = 0u; i < 3u; ++i)
        unpackLfo(raw + 46u + i * 4u, p.lfo[i]);
    for (size_t i = 0u; i < 3u; ++i)
        unpackOsc(raw + 58u + i * 10u, p.osc[i]);

    // Mode flags live in bit 7 of bytes 88, 89, 92, 93, 94, 95, 101 (verified on live ROM).
    p.am = (raw[88] & 0x80u) != 0u;
    p.dca4ModAmt = static_cast<uint8_t>((raw[88] >> 1) & 0x3Fu);
    p.sync = (raw[89] & 0x80u) != 0u;
    p.vcfFreq = static_cast<uint8_t>(raw[89] & 0x7Fu);
    p.vcfQ = static_cast<uint8_t>(raw[90] & 0x1Fu);
    p.vcfMod1Src = static_cast<uint8_t>(raw[91] & 0x0Fu);
    p.vcfMod2Src = static_cast<uint8_t>((raw[91] >> 4) & 0x0Fu);
    p.vc = (raw[92] & 0x80u) != 0u;
    p.vcfMod1Amt = decodeSigned7(raw[92]);
    p.mono = (raw[93] & 0x80u) != 0u;
    p.vcfMod2Amt = decodeSigned7(raw[93]);
    p.envRestart = (raw[94] & 0x80u) != 0u;
    p.vcfKbd = static_cast<uint8_t>((raw[94] >> 1) & 0x3Fu);
    p.oscRestart = (raw[95] & 0x80u) != 0u;
    p.glide = static_cast<uint8_t>(raw[95] & 0x3Fu);

    p.splitPoint = static_cast<uint8_t>(raw[96] & 0x7Fu);
    p.splitDir = static_cast<uint8_t>((raw[96] >> 7) & 0x01u);
    p.layerOn = (raw[97] & 0x80u) != 0u;
    p.layerProg = static_cast<uint8_t>(raw[97] & 0x7Fu);
    p.splitOn = (raw[98] & 0x80u) != 0u;
    p.splitProg = static_cast<uint8_t>(raw[98] & 0x7Fu);
    p.splitLayerOn = (raw[99] & 0x80u) != 0u;
    p.splitLayerProg = static_cast<uint8_t>(raw[99] & 0x7Fu);

    p.pan = static_cast<uint8_t>((raw[100] >> 4) & 0x0Fu);
    p.panModSrc = static_cast<uint8_t>(raw[100] & 0x0Fu);
    p.cyc = (raw[101] & 0x80u) != 0u;
    p.panModAmt = decodeSigned7(raw[101]);
    return p;
}

RawPatch packPatch(const Sq80Patch& p) noexcept {
    RawPatch raw{};
    for (int i = 0; i < 6; ++i) {
        const unsigned char c = static_cast<unsigned char>(p.name[i]);
        raw[static_cast<size_t>(i)] = (c >= 0x20u && c <= 0x7Eu) ? c : static_cast<uint8_t>(' ');
    }
    for (size_t i = 0u; i < 4u; ++i)
        packEnv(p.env[i], raw.data() + 6u + i * 10u);
    for (size_t i = 0u; i < 3u; ++i)
        packLfo(p.lfo[i], raw.data() + 46u + i * 4u);
    for (size_t i = 0u; i < 3u; ++i)
        packOsc(p.osc[i], raw.data() + 58u + i * 10u);

    raw[88] = static_cast<uint8_t>(((clampU(p.dca4ModAmt, 0, 63) << 1) & 0x7Eu) | (p.am ? 0x80u : 0u));
    raw[89] = static_cast<uint8_t>(clampU(p.vcfFreq, 0, 127) | (p.sync ? 0x80u : 0u));
    raw[90] = clampU(p.vcfQ, 0, 31);
    raw[91] = static_cast<uint8_t>(((p.vcfMod2Src & 0x0Fu) << 4) | (p.vcfMod1Src & 0x0Fu));
    raw[92] = static_cast<uint8_t>(encodeSigned7(p.vcfMod1Amt) | (p.vc ? 0x80u : 0u));
    raw[93] = static_cast<uint8_t>(encodeSigned7(p.vcfMod2Amt) | (p.mono ? 0x80u : 0u));
    raw[94] = static_cast<uint8_t>(((clampU(p.vcfKbd, 0, 63) << 1) & 0x7Eu) | (p.envRestart ? 0x80u : 0u));
    raw[95] = static_cast<uint8_t>(clampU(p.glide, 0, 63) | (p.oscRestart ? 0x80u : 0u));
    raw[96] = static_cast<uint8_t>((p.splitPoint & 0x7Fu) | ((p.splitDir & 1u) << 7));
    raw[97] = static_cast<uint8_t>((p.layerProg & 0x7Fu) | (p.layerOn ? 0x80u : 0u));
    raw[98] = static_cast<uint8_t>((p.splitProg & 0x7Fu) | (p.splitOn ? 0x80u : 0u));
    raw[99] = static_cast<uint8_t>((p.splitLayerProg & 0x7Fu) | (p.splitLayerOn ? 0x80u : 0u));
    raw[100] = static_cast<uint8_t>(((p.pan & 0x0Fu) << 4) | (p.panModSrc & 0x0Fu));
    raw[101] = static_cast<uint8_t>(encodeSigned7(p.panModAmt) | (p.cyc ? 0x80u : 0u));
    return raw;
}

std::string patchName(const uint8_t raw[kPatchSize]) {
    std::string out(6u, ' ');
    for (int i = 0; i < 6; ++i) {
        const uint8_t c = raw[i];
        out[static_cast<size_t>(i)] = (c >= 0x20u && c <= 0x7Eu) ? static_cast<char>(c) : ' ';
    }
    return out;
}

std::vector<uint8_t> encodeSingleSysex(const uint8_t raw[kPatchSize], uint8_t channel) {
    std::vector<uint8_t> out;
    out.reserve(kSingleSysexSize);
    out.push_back(0xF0u);
    out.push_back(0x0Fu);
    out.push_back(0x02u);
    out.push_back(static_cast<uint8_t>(channel & 0x0Fu));
    out.push_back(0x01u);
    appendNibbles(out, raw, kPatchSize);
    out.push_back(0xF7u);
    return out;
}

std::vector<uint8_t> encodeBankSysex(const uint8_t raw[kBankRawSize], uint8_t channel) {
    std::vector<uint8_t> out;
    out.reserve(kBankSysexSize);
    out.push_back(0xF0u);
    out.push_back(0x0Fu);
    out.push_back(0x02u);
    out.push_back(static_cast<uint8_t>(channel & 0x0Fu));
    out.push_back(0x02u);
    appendNibbles(out, raw, kBankRawSize);
    out.push_back(0xF7u);
    return out;
}

std::vector<uint8_t> encodeVirtualButtonSysex(uint8_t buttonCode, uint8_t channel) {
    return {0xF0u, 0x0Fu, 0x02u, static_cast<uint8_t>(channel & 0x0Fu), 0x0Eu,
            static_cast<uint8_t>(buttonCode & 0x7Fu), 0xF7u};
}

std::vector<uint8_t> encodeDataSliderSysex(uint8_t value0To127, uint8_t channel) {
    return {0xF0u, 0x0Fu, 0x02u, static_cast<uint8_t>(channel & 0x0Fu), 0x10u,
            static_cast<uint8_t>(value0To127 & 0x7Fu), 0xF7u};
}

DecodedSysex decodeSysex(const uint8_t* data, size_t len) {
    DecodedSysex res;
    if (data == nullptr || len < 7u)
        return res;
    if (data[0] != 0xF0u || data[1] != 0x0Fu || data[2] != 0x02u || data[len - 1u] != 0xF7u)
        return res;
    res.channel = static_cast<uint8_t>(data[3] & 0x0Fu);
    const uint8_t cmd = data[4];

    if (cmd == 0x01u && len == kSingleSysexSize) {
        RawPatch rp{};
        if (!decodeNibbles(data + 5u, kPatchSize, rp.data()))
            return res;
        res.kind = SysexKind::SinglePatch;
        res.patches.push_back(rp);
        return res;
    }
    if (cmd == 0x02u && len == kBankSysexSize) {
        std::array<uint8_t, kBankRawSize> raw{};
        if (!decodeNibbles(data + 5u, kBankRawSize, raw.data()))
            return res;
        res.kind = SysexKind::AllBank;
        res.patches.resize(kBankPatchCount);
        for (size_t i = 0u; i < kBankPatchCount; ++i)
            std::memcpy(res.patches[i].data(), raw.data() + i * kPatchSize, kPatchSize);
        return res;
    }
    if (cmd == 0x0Eu && len == 7u) {
        res.kind = SysexKind::VirtualButton;
        res.value = static_cast<uint8_t>(data[5] & 0x7Fu);
        return res;
    }
    if ((cmd == 0x10u || cmd == 0x11u) && len == 7u) {
        res.kind = SysexKind::DataSlider;
        res.value = static_cast<uint8_t>(data[5] & 0x7Fu);
        return res;
    }
    return res;
}

std::vector<RawPatch> extractPatchesFromSysexBuffer(const uint8_t* data, size_t len) {
    std::vector<RawPatch> out;
    if (data == nullptr || len == 0u)
        return out;
    size_t i = 0u;
    while (i < len) {
        if (data[i] != 0xF0u) {
            ++i;
            continue;
        }
        size_t end = i + 1u;
        while (end < len && data[end] != 0xF7u)
            ++end;
        if (end >= len)
            break;
        const DecodedSysex d = decodeSysex(data + i, end - i + 1u);
        for (const RawPatch& rp : d.patches)
            out.push_back(rp);
        i = end + 1u;
    }
    return out;
}

bool applyNrpnToPatch(Sq80Patch& p, uint16_t nrpn, uint8_t value) noexcept {
    const uint8_t v = static_cast<uint8_t>(value & 0x7Fu);
    if (nrpn == 0u) { p.vcfFreq = v; return true; }
    if (nrpn == 1u) { p.vcfQ = clampU(v >> 2, 0, 31); return true; }
    if (nrpn == 2u) { p.vcfKbd = clampU(v >> 1, 0, 63); return true; }
    if (nrpn == 3u) { p.vcfMod1Amt = static_cast<int8_t>(std::clamp(int(v) - 64, -63, 63)); return true; }
    if (nrpn == 4u) { p.vcfMod2Amt = static_cast<int8_t>(std::clamp(int(v) - 64, -63, 63)); return true; }
    if (nrpn == 5u) { p.dca4ModAmt = clampU(v >> 1, 0, 63); return true; }
    if (nrpn == 6u) { p.glide = clampU(v >> 1, 0, 63); return true; }
    if (nrpn == 7u) { p.pan = clampU(v >> 3, 0, 15); return true; }
    if (nrpn >= 10u && nrpn < 34u) {
        const size_t oi = (nrpn - 10u) / 8u;
        const size_t field = (nrpn - 10u) % 8u;
        Sq80Osc& o = p.osc[oi];
        if (field == 0u) o.wave = clampU(v, 0, kNumWaves - 1);
        if (field == 1u) o.oct = static_cast<int8_t>(std::clamp(int(v) - 64, -3, 5));
        if (field == 2u) o.semi = clampU(v, 0, 11);
        if (field == 3u) o.fine = clampU(v >> 2, 0, 31);
        if (field == 4u) o.dcaOn = (v >= 64u);
        if (field == 5u) o.dcaLevel = clampU(v >> 1, 0, 63);
        if (field == 6u) o.mod1Amt = static_cast<int8_t>(std::clamp(int(v) - 64, -63, 63));
        if (field == 7u) o.dcaMod1Amt = static_cast<int8_t>(std::clamp(int(v) - 64, -63, 63));
        return true;
    }
    if (nrpn >= 40u && nrpn < 80u) {
        const size_t ei = (nrpn - 40u) / 10u;
        const size_t field = (nrpn - 40u) % 10u;
        Sq80Env& e = p.env[ei];
        if (field == 0u) e.l1 = static_cast<int8_t>(std::clamp(int(v) - 64, -63, 63));
        if (field == 1u) e.l2 = static_cast<int8_t>(std::clamp(int(v) - 64, -63, 63));
        if (field == 2u) e.l3 = static_cast<int8_t>(std::clamp(int(v) - 64, -63, 63));
        if (field == 3u) e.t1 = clampU(v >> 1, 0, 63);
        if (field == 4u) e.t2 = clampU(v >> 1, 0, 63);
        if (field == 5u) e.t3 = clampU(v >> 1, 0, 63);
        if (field == 6u) e.t4 = clampU(v >> 1, 0, 63);
        if (field == 7u) e.lv = clampU(v >> 1, 0, 63);
        if (field == 8u) e.t1v = clampU(v >> 1, 0, 63);
        if (field == 9u) e.tk = clampU(v >> 1, 0, 63);
        return true;
    }
    return false;
}

} // namespace sq80
