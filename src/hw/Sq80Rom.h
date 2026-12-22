// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <cstddef>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace sq80 {

struct Sq80RomChipInfo {
    bool present = false;
    std::string sourceName;
    uint32_t crc32 = 0u;
    std::string sha256;
    size_t size = 0u;
};

struct Sq80RomSet {
    static constexpr size_t kOsHalfSize = 32768u;
    static constexpr size_t kWaveChipSize = 65536u;
    static constexpr size_t kWaveRomSize = 262144u;

    // Primary 7-chip SQ-80 OS v1.80 CRC32s.
    static constexpr uint32_t kCrcOsLow180 = 0x97ecd9a0u;
    static constexpr uint32_t kCrcOsHigh180 = 0xf83962b1u;
    static constexpr uint32_t kCrcKpc150 = 0x8170b728u;
    static constexpr uint32_t kCrcWave2202 = 0xdffd538cu;
    static constexpr uint32_t kCrcWave2203 = 0x9be8ccebu;
    static constexpr uint32_t kCrcWave2204 = 0x4937c6f7u;
    static constexpr uint32_t kCrcWave2205 = 0x0f917d40u;

    // Combined 256 KB SQ-80m voice ROM (already ordered [2202, 2204, 2203, 2205]).
    static constexpr uint32_t kCrcVoiceRom020 = 0x8734b7f7u;

    // Optional SQ-80 OS v1.50 CRC32s (low computes sum16 = 0x8F8D vs label BF8D).
    static constexpr uint32_t kCrcOsLow150 = 0xc7da1847u;
    static constexpr uint32_t kCrcOsHigh150 = 0xf90138ceu;

    std::array<uint8_t, kOsHalfSize> osLow{};
    std::array<uint8_t, kOsHalfSize> osHigh{};
    std::array<uint8_t, kOsHalfSize> kpc{};
    // Linear wave ROM ordered [2202, 2204, 2203, 2205] for bank = (CA3 << 1) | BS.
    std::array<uint8_t, kWaveRomSize> waveRom{};

    Sq80RomChipInfo osLowInfo{};
    Sq80RomChipInfo osHighInfo{};
    Sq80RomChipInfo kpcInfo{};
    std::array<Sq80RomChipInfo, 4> waveBankInfo{}; // slots: 0=2202, 1=2204, 2=2203, 3=2205

    std::string firmwareRevision;
    std::string warning;

    bool hasOs() const noexcept { return osLowInfo.present && osHighInfo.present; }
    bool hasAllWaves() const noexcept {
        return waveBankInfo[0].present && waveBankInfo[1].present
            && waveBankInfo[2].present && waveBankInfo[3].present;
    }
    bool isComplete() const noexcept { return hasOs() && hasAllWaves(); }
    void clear() noexcept { *this = Sq80RomSet{}; }
};

uint32_t computeCrc32(const uint8_t* data, size_t len) noexcept;
uint16_t computeSum16(const uint8_t* data, size_t len) noexcept;
std::string computeSha256Hex(const uint8_t* data, size_t len);
std::string formatHex32(uint32_t v);

// Identifies a raw binary chip by CRC32 / size / signature and inserts it into `set`.
// Returns true if the blob was recognized and accepted.
bool ingestRomBlob(Sq80RomSet& set, const std::string& sourceName,
                   const uint8_t* data, size_t len);

// Extracts stored or deflated entries from a ZIP archive in memory and ingests recognized ROMs.
// Returns the number of ROM blobs accepted.
int ingestZipBytes(Sq80RomSet& set, const uint8_t* zipData, size_t zipLen);

// Loads a single file (.zip or raw chip) or scans a directory (non-recursive) for SQ-80 ROMs.
// Returns true if at least one ROM blob was accepted.
bool ingestRomPath(Sq80RomSet& set, const std::string& path);

} // namespace sq80
