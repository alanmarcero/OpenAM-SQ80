// SPDX-License-Identifier: MPL-2.0
#include "DumpPath.h"
#include "hw/Sq80Rom.h"

#include <cstdio>
#include <filesystem>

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
    const uint8_t abc[9] = {'1','2','3','4','5','6','7','8','9'};
    check(sq80::computeCrc32(abc, 9u) == 0xcbf43926u, "CRC32 check vector '123456789'");
    check(sq80::computeSha256Hex(reinterpret_cast<const uint8_t*>("abc"), 3u)
          == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
          "SHA-256 check vector 'abc'");

    const std::string dumpDir = sq80_test::findDumpDir();
    if (dumpDir.empty()) {
        std::printf("test_sq80_rom: SKIP ROM-dependent checks (no dump dir found)\n");
        return (gFails == 0) ? 0 : 1;
    }

    const auto zip180 = (std::filesystem::path(dumpDir) / "ensoniq_sq-80_os-kpc-and-sound-roms.zip").string();
    if (!std::filesystem::exists(zip180)) {
        std::printf("test_sq80_rom: SKIP (v1.80 zip missing)\n");
        return (gFails == 0) ? 0 : 1;
    }

    sq80::Sq80RomSet set180;
    check(sq80::ingestRomPath(set180, zip180), "Ingest v1.80 zip");
    check(set180.isComplete(), "v1.80 set is complete");
    check(set180.osLowInfo.crc32 == sq80::Sq80RomSet::kCrcOsLow180, "v1.80 low CRC32");
    check(set180.osHighInfo.crc32 == sq80::Sq80RomSet::kCrcOsHigh180, "v1.80 high CRC32");
    check(set180.osLowInfo.sha256 == "763d638d10a4c016ddba82379c471d53b735b79c146f2328dd115dd33a3368d5", "v1.80 low SHA-256");
    check(set180.osHighInfo.sha256 == "f4e2c882d3ee9b83c17d7f1cc18efc15fb6fa243e640a289e7767559b72e05b2", "v1.80 high SHA-256");
    check(set180.kpcInfo.present && set180.kpcInfo.crc32 == sq80::Sq80RomSet::kCrcKpc150, "KPC v1.50 CRC32");
    check(set180.firmwareRevision == "SQ-80 OS v1.80", "Parsed revision SQ-80 OS v1.80");
    check(set180.warning.empty(), "v1.80 has no warning");
    // Verify linear wave order [2202, 2204, 2203, 2205] matches SQ80m voice rom 020 CRC32.
    check(sq80::computeCrc32(set180.waveRom.data(), set180.waveRom.size()) == sq80::Sq80RomSet::kCrcVoiceRom020,
          "Assembled [2202,2204,2203,2205] matches voice rom 020 CRC32");

    const auto zip020 = (std::filesystem::path(dumpDir) / "ensoniq_sq-80m_voice-rom-020.zip").string();
    if (std::filesystem::exists(zip020)) {
        sq80::Sq80RomSet set020;
        check(sq80::ingestRomPath(set020, zip020), "Ingest combined voice rom 020 zip");
        check(set020.hasAllWaves(), "voice rom 020 populates all 4 wave banks");
        check(set020.waveRom == set180.waveRom, "voice rom 020 matches 4-chip wave order");
    }

    const auto zip150 = (std::filesystem::path(dumpDir) / "ensoniq_sq-80_v1.5.0.zip").string();
    if (std::filesystem::exists(zip150)) {
        sq80::Sq80RomSet set150;
        check(sq80::ingestRomPath(set150, zip150), "Ingest v1.50 zip");
        check(set150.hasOs(), "v1.50 has both OS halves");
        check(set150.firmwareRevision == "SQ-80 OS v1.50", "Parsed revision SQ-80 OS v1.50");
        check(sq80::computeSum16(set150.osLow.data(), set150.osLow.size()) == 0x8F8Du, "v1.50 low sum16 is 0x8F8D");
        check(!set150.warning.empty(), "v1.50 emits sum16 label warning");
    }

    std::printf("test_sq80_rom: %d failures\n", gFails);
    return (gFails == 0) ? 0 : 1;
}
