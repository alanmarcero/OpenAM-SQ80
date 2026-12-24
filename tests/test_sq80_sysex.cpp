// SPDX-License-Identifier: MPL-2.0
#include "sysex/Sq80Patch.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>

namespace {

int gFails = 0;

void check(bool cond, const char* msg) {
    if (cond)
        return;
    std::fprintf(stderr, "FAIL: %s\n", msg);
    ++gFails;
}

} // namespace

int main() {
    // 1. Single patch encode/decode round-trip (210 bytes, LSN-first, no checksum).
    auto init = sq80::makeInitPatch();
    std::snprintf(init.name, sizeof(init.name), "TEST80");
    init.osc[0].wave = 54; // BOWING
    init.osc[1].dcaOn = true;
    init.osc[1].dcaLevel = 42;
    init.vcfFreq = 77;
    init.vcfQ = 19;
    init.env[2].l1 = -40;
    init.env[2].secondRel = true;
    const auto raw = sq80::packPatch(init);
    const auto syx = sq80::encodeSingleSysex(raw.data(), 3u);
    check(syx.size() == sq80::kSingleSysexSize, "Single SysEx is 210 bytes");
    check(syx[0] == 0xF0u && syx[1] == 0x0Fu && syx[2] == 0x02u && syx[3] == 0x03u && syx[4] == 0x01u, "Single header valid");
    check(syx[5] == ('T' & 0x0Fu) && syx[6] == (('T' >> 4) & 0x0Fu), "LSN-first nibblization");
    check(syx.back() == 0xF7u, "Ends with F7");

    const auto dec = sq80::decodeSysex(syx.data(), syx.size());
    check(dec.kind == sq80::SysexKind::SinglePatch && dec.channel == 3u && dec.patches.size() == 1u, "Single SysEx decodes");
    check(dec.patches[0] == raw, "Raw bytes round-trip identically");
    const auto unp = sq80::unpackPatch(dec.patches[0].data());
    check(unp.osc[0].wave == 54 && unp.vcfFreq == 77 && unp.vcfQ == 19 && unp.env[2].l1 == -40 && unp.env[2].secondRel,
          "Unpacked fields round-trip");

    // 2. Virtual button & data slider messages.
    const auto btn = sq80::encodeVirtualButtonSysex(0x12u, 2u);
    const auto decBtn = sq80::decodeSysex(btn.data(), btn.size());
    check(decBtn.kind == sq80::SysexKind::VirtualButton && decBtn.value == 0x12u && decBtn.channel == 2u, "Virtual button SysEx");
    const auto ds = sq80::encodeDataSliderSysex(99u, 0u);
    const auto decDs = sq80::decodeSysex(ds.data(), ds.size());
    check(decDs.kind == sq80::SysexKind::DataSlider && decDs.value == 99u, "Data slider SysEx");

    // 3. Bundled Alan M Bank A + Factory v1.80 40-patch bank files (8,166 bytes each).
    const auto alanMPath = std::filesystem::path(SQ80_PRESETS_DIR) / "Alan_M_SQ80_Bank_A.syx";
    if (std::filesystem::exists(alanMPath)) {
        std::ifstream in(alanMPath, std::ios::binary);
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        check(bytes.size() == sq80::kBankSysexSize, "Alan M bank file is 8,166 bytes");
        const auto patches = sq80::extractPatchesFromSysexBuffer(bytes.data(), bytes.size());
        check(patches.size() == 40u, "Alan M bank contains 40 patches");
        for (const auto& p : patches) {
            const auto rt = sq80::packPatch(sq80::unpackPatch(p.data()));
            check(rt == p, "Alan M patch round-trips identically");
        }
    }
    const auto bankPath = std::filesystem::path(SQ80_PRESETS_DIR) / "sq80_factory_v180.syx";
    if (std::filesystem::exists(bankPath)) {
        std::ifstream in(bankPath, std::ios::binary);
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        check(bytes.size() == sq80::kBankSysexSize, "Factory bank file is 8,166 bytes");
        const auto patches = sq80::extractPatchesFromSysexBuffer(bytes.data(), bytes.size());
        check(patches.size() == 40u, "Factory bank contains 40 patches");
        if (patches.size() == 40u) {
            check(sq80::patchName(patches[0].data()) == "BELTOM", "Patch 0 is BELTOM");
            check(sq80::patchName(patches[10].data()) == "PIANO ", "Patch 10 is PIANO ");
            check(sq80::patchName(patches[39].data()) == "SQ-BEL", "Patch 39 is SQ-BEL");
        }
        for (const auto& p : patches) {
            const auto rt = sq80::packPatch(sq80::unpackPatch(p.data()));
            check(rt[13] == p[13] && rt[23] == p[23] && rt[33] == p[33] && rt[43] == p[43],
                  "Factory envelope LV bytes keep their low bits through unpack and pack");
        }
    }

    // 4. Reject corrupted nibble (> 0x0F).
    auto bad = syx;
    bad[10] = 0x10u;
    check(sq80::decodeSysex(bad.data(), bad.size()).kind == sq80::SysexKind::Invalid, "Reject invalid nibble > 0x0F");

    // 5. NRPN application.
    check(sq80::applyNrpnToPatch(init, 0u, 111u) && init.vcfFreq == 111u, "NRPN 0 sets VCF cutoff");
    check(sq80::applyNrpnToPatch(init, 10u, 69u) && init.osc[0].wave == 69u, "NRPN 10 sets OSC1 wave");

    std::printf("test_sq80_sysex: %d failures\n", gFails);
    return (gFails == 0) ? 0 : 1;
}
