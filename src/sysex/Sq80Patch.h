// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <cstddef>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace sq80 {

static constexpr size_t kPatchSize = 102u;
static constexpr size_t kBankPatchCount = 40u;
static constexpr size_t kBankRawSize = kPatchSize * kBankPatchCount;
static constexpr size_t kSingleSysexSize = 210u;
static constexpr size_t kBankSysexSize = 8166u;
static constexpr int kNumWaves = 75;
static constexpr int kNumModSources = 16;

// Unpacked SQ-80 voice parameters matching the 102-byte Program Control Block ($0D30..$0D95).
struct Sq80Env {
    int8_t l1 = 63;    // -63..+63 (ENV4 uses 0..63)
    int8_t l2 = 63;    // -63..+63
    int8_t l3 = 63;    // -63..+63
    uint8_t t1 = 0;    // 0..63
    uint8_t t2 = 20;   // 0..63
    uint8_t t3 = 30;   // 0..63
    uint8_t t4 = 20;   // 0..63
    bool secondRel = false; // bit 7 of T4 byte (SQ-80 2nd release)
    uint8_t lv = 0;    // 0..63
    uint8_t lvLowBits = 0; // LV byte bits 1..0; bit 0 is the linear/exponential flag
    uint8_t t1v = 0;   // 0..63
    uint8_t tk = 0;    // 0..63
};

struct Sq80Lfo {
    uint8_t freq = 20;     // 0..63
    bool reset = false;
    bool human = false;
    uint8_t wave = 0;      // 0=TRI, 1=SAW, 2=SQR, 3=NOI
    uint8_t l1 = 0;        // 0..63
    uint8_t l2 = 63;       // 0..63
    uint8_t delay = 0;     // 0..63
    uint8_t modSrc = 15;   // 0..15 (15=*OFF*)
};

struct Sq80Osc {
    int8_t oct = 0;        // -3..+5
    uint8_t semi = 0;      // 0..11
    uint8_t fine = 0;      // 0..31
    uint8_t mod1Src = 15;  // 0..15
    uint8_t mod2Src = 15;  // 0..15
    int8_t mod1Amt = 0;    // -63..+63
    int8_t mod2Amt = 0;    // -63..+63
    uint8_t wave = 0;      // 0..74
    bool dcaOn = true;
    uint8_t dcaLevel = 63; // 0..63
    uint8_t dcaMod1Src = 15;
    uint8_t dcaMod2Src = 15;
    int8_t dcaMod1Amt = 0; // -63..+63
    int8_t dcaMod2Amt = 0; // -63..+63
};

struct Sq80Patch {
    char name[7] = "INIT  ";
    std::array<Sq80Env, 4> env{};
    std::array<Sq80Lfo, 3> lfo{};
    std::array<Sq80Osc, 3> osc{};

    uint8_t dca4ModAmt = 63; // 0..63 (ENV4 depth into DCA4)
    uint8_t vcfFreq = 90;    // 0..127
    uint8_t vcfQ = 0;        // 0..31
    uint8_t vcfMod1Src = 15;
    uint8_t vcfMod2Src = 15;
    int8_t vcfMod1Amt = 0;   // -63..+63
    int8_t vcfMod2Amt = 0;   // -63..+63
    uint8_t vcfKbd = 32;     // 0..63

    uint8_t splitPoint = 60; // MIDI note (0..127)
    bool layerOn = false;
    uint8_t layerProg = 0;   // 0..39
    bool splitOn = false;
    uint8_t splitProg = 0;   // 0..39
    bool splitLayerOn = false;
    uint8_t splitLayerProg = 0;
    uint8_t splitDir = 0;    // 0=lower, 1=upper

    uint8_t glide = 0;       // 0..63
    bool sync = false;
    bool am = false;
    bool mono = false;
    bool vc = true;          // voice restart
    bool envRestart = false; // ENV restart
    bool oscRestart = false; // OSC restart
    bool cyc = false;        // envelope cycle (one-shot through T1-T4 without sustain hold)
    uint8_t pan = 8;         // 0..15 (8 = center)
    uint8_t panModSrc = 15;  // 0..15
    int8_t panModAmt = 0;    // -63..+63
};

using RawPatch = std::array<uint8_t, kPatchSize>;
using RawBank = std::array<RawPatch, kBankPatchCount>;

// Verified from SQ-80 OS v1.80 b6:$73B9 (6 chars each) and b6:$7587 (5 chars each).
extern const std::array<const char*, kNumWaves> kWaveNames;
extern const std::array<const char*, kNumModSources> kModSourceNames;
extern const std::array<const char*, 4> kLfoWaveNames;

Sq80Patch makeInitPatch() noexcept;
Sq80Patch unpackPatch(const uint8_t raw[kPatchSize]) noexcept;
RawPatch packPatch(const Sq80Patch& p) noexcept;
std::string patchName(const uint8_t raw[kPatchSize]);

// SQ-80 / ESQ-1 SysEx F0 0F 02 <ch> <cmd> ... F7 (LSN-first nibblization, no checksum).
std::vector<uint8_t> encodeSingleSysex(const uint8_t raw[kPatchSize], uint8_t channel = 0u);
std::vector<uint8_t> encodeBankSysex(const uint8_t raw[kBankRawSize], uint8_t channel = 0u);
std::vector<uint8_t> encodeVirtualButtonSysex(uint8_t buttonCode, uint8_t channel = 0u);
std::vector<uint8_t> encodeDataSliderSysex(uint8_t value0To127, uint8_t channel = 0u);

enum class SysexKind : uint8_t {
    Invalid = 0,
    SinglePatch,
    AllBank,
    VirtualButton,
    DataSlider
};

struct DecodedSysex {
    SysexKind kind = SysexKind::Invalid;
    uint8_t channel = 0u;
    uint8_t value = 0u;
    std::vector<RawPatch> patches;
};

DecodedSysex decodeSysex(const uint8_t* data, size_t len);

// Scans a buffer containing one or more concatenated SQ-80/ESQ-1 SysEx messages.
std::vector<RawPatch> extractPatchesFromSysexBuffer(const uint8_t* data, size_t len);

// Decodes an incoming NRPN (0..127) + data value (0..127) directly onto an Sq80Patch.
bool applyNrpnToPatch(Sq80Patch& patch, uint16_t nrpn, uint8_t value) noexcept;

} // namespace sq80
