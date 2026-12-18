// SPDX-License-Identifier: MPL-2.0
#include "hw/Sq80Rom.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

namespace sq80 {

namespace {

constexpr uint32_t rotr32(uint32_t x, uint32_t n) noexcept {
    return (x >> n) | (x << (32u - n));
}

constexpr uint32_t kSha256K[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

void sha256Block(uint32_t st[8], const uint8_t blk[64]) noexcept {
    uint32_t w[64]{};
    for (int i = 0; i < 16; ++i) {
        w[i] = (uint32_t(blk[i * 4]) << 24)
             | (uint32_t(blk[i * 4 + 1]) << 16)
             | (uint32_t(blk[i * 4 + 2]) << 8)
             | uint32_t(blk[i * 4 + 3]);
    }
    for (int i = 16; i < 64; ++i) {
        const uint32_t s0 = rotr32(w[i - 15], 7u) ^ rotr32(w[i - 15], 18u) ^ (w[i - 15] >> 3);
        const uint32_t s1 = rotr32(w[i - 2], 17u) ^ rotr32(w[i - 2], 19u) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = st[0], b = st[1], c = st[2], d = st[3];
    uint32_t e = st[4], f = st[5], g = st[6], h = st[7];
    for (int i = 0; i < 64; ++i) {
        const uint32_t s1 = rotr32(e, 6u) ^ rotr32(e, 11u) ^ rotr32(e, 25u);
        const uint32_t ch = (e & f) ^ ((~e) & g);
        const uint32_t t1 = h + s1 + ch + kSha256K[i] + w[i];
        const uint32_t s0 = rotr32(a, 2u) ^ rotr32(a, 13u) ^ rotr32(a, 22u);
        const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        const uint32_t t2 = s0 + maj;
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    st[0] += a; st[1] += b; st[2] += c; st[3] += d;
    st[4] += e; st[5] += f; st[6] += g; st[7] += h;
}

uint16_t rdLe16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>(uint16_t(p[0]) | (uint16_t(p[1]) << 8));
}

uint32_t rdLe32(const uint8_t* p) noexcept {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

uint16_t rdBe16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>((uint16_t(p[0]) << 8) | uint16_t(p[1]));
}

// Clean-room minimal RFC 1951 DEFLATE decompressor (stored, fixed, and dynamic Huffman).
struct BitReader {
    const uint8_t* data = nullptr;
    size_t len = 0u;
    size_t pos = 0u;
    uint32_t bitBuf = 0u;
    int bitCnt = 0;

    bool readBits(int n, uint32_t& out) noexcept {
        while (bitCnt < n) {
            if (pos >= len)
                return false;
            bitBuf |= uint32_t(data[pos++]) << bitCnt;
            bitCnt += 8;
        }
        out = bitBuf & ((1u << n) - 1u);
        bitBuf >>= n;
        bitCnt -= n;
        return true;
    }

    void alignByte() noexcept {
        const int drop = bitCnt & 7;
        bitBuf >>= drop;
        bitCnt -= drop;
    }
};

struct HuffTable {
    static constexpr int kMaxBits = 15;
    std::array<int, kMaxBits + 1> count{};
    std::array<int, 288> symbol{};

    bool build(const uint8_t* lengths, int numSyms) noexcept {
        count.fill(0);
        for (int i = 0; i < numSyms; ++i) {
            if (lengths[i] > kMaxBits)
                return false;
            ++count[lengths[i]];
        }
        if (count[0] == numSyms)
            return true;
        int left = 1;
        for (int b = 1; b <= kMaxBits; ++b) {
            left = (left << 1) - count[b];
            if (left < 0)
                return false;
        }
        std::array<int, kMaxBits + 1> offs{};
        for (int b = 1; b < kMaxBits; ++b)
            offs[b + 1] = offs[b] + count[b];
        for (int i = 0; i < numSyms; ++i) {
            if (lengths[i] != 0u)
                symbol[offs[lengths[i]]++] = i;
        }
        return true;
    }

    bool decode(BitReader& br, int& out) const noexcept {
        int code = 0;
        int first = 0;
        int index = 0;
        for (int b = 1; b <= kMaxBits; ++b) {
            uint32_t bit = 0u;
            if (!br.readBits(1, bit))
                return false;
            code |= static_cast<int>(bit);
            const int c = count[b];
            if (code - c < first) {
                out = symbol[index + (code - first)];
                return true;
            }
            index += c;
            first = (first + c) << 1;
            code <<= 1;
        }
        return false;
    }
};

bool decodeHuffmanBlock(BitReader& br, const HuffTable& litLen, const HuffTable& dist,
                        std::vector<uint8_t>& out, size_t maxOut) {
    static constexpr int kLenBase[29] = {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
        35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
    };
    static constexpr int kLenExtra[29] = {
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
        3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
    };
    static constexpr int kDistBase[30] = {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
        257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577
    };
    static constexpr int kDistExtra[30] = {
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
        7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13
    };

    while (true) {
        int sym = 0;
        if (!litLen.decode(br, sym))
            return false;
        if (sym < 256) {
            if (out.size() >= maxOut)
                return false;
            out.push_back(static_cast<uint8_t>(sym));
            continue;
        }
        if (sym == 256)
            return true;
        sym -= 257;
        if (sym < 0 || sym >= 29)
            return false;
        uint32_t ex = 0u;
        if (kLenExtra[sym] > 0 && !br.readBits(kLenExtra[sym], ex))
            return false;
        const size_t copyLen = static_cast<size_t>(kLenBase[sym]) + ex;
        int dsym = 0;
        if (!dist.decode(br, dsym) || dsym < 0 || dsym >= 30)
            return false;
        uint32_t dex = 0u;
        if (kDistExtra[dsym] > 0 && !br.readBits(kDistExtra[dsym], dex))
            return false;
        const size_t back = static_cast<size_t>(kDistBase[dsym]) + dex;
        if (back == 0u || back > out.size() || out.size() + copyLen > maxOut)
            return false;
        for (size_t i = 0; i < copyLen; ++i)
            out.push_back(out[out.size() - back]);
    }
}

bool inflateRaw(const uint8_t* src, size_t srcLen, std::vector<uint8_t>& out, size_t maxOut) {
    BitReader br{src, srcLen, 0u, 0u, 0};
    out.clear();
    out.reserve(std::min<size_t>(maxOut, 262144u));

    uint32_t bfinal = 0u;
    while (bfinal == 0u) {
        uint32_t btype = 0u;
        if (!br.readBits(1, bfinal) || !br.readBits(2, btype))
            return false;
        if (btype == 0u) {
            br.alignByte();
            uint32_t lo = 0u, nlo = 0u;
            if (!br.readBits(16, lo) || !br.readBits(16, nlo))
                return false;
            if ((lo ^ 0xFFFFu) != nlo || br.pos + lo > br.len || out.size() + lo > maxOut)
                return false;
            out.insert(out.end(), br.data + br.pos, br.data + br.pos + lo);
            br.pos += lo;
            continue;
        }
        if (btype == 1u) {
            uint8_t ll[288]{};
            uint8_t dl[32]{};
            for (int i = 0; i <= 143; ++i) ll[i] = 8u;
            for (int i = 144; i <= 255; ++i) ll[i] = 9u;
            for (int i = 256; i <= 279; ++i) ll[i] = 7u;
            for (int i = 280; i <= 287; ++i) ll[i] = 8u;
            for (int i = 0; i < 32; ++i) dl[i] = 5u;
            HuffTable lt, dt;
            if (!lt.build(ll, 288) || !dt.build(dl, 32))
                return false;
            if (!decodeHuffmanBlock(br, lt, dt, out, maxOut))
                return false;
            continue;
        }
        if (btype == 2u) {
            static constexpr int kOrder[19] = {
                16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
            };
            uint32_t hlit = 0u, hdist = 0u, hclen = 0u;
            if (!br.readBits(5, hlit) || !br.readBits(5, hdist) || !br.readBits(4, hclen))
                return false;
            hlit += 257u;
            hdist += 1u;
            hclen += 4u;
            if (hlit > 286u || hdist > 30u)
                return false;
            uint8_t cl[19]{};
            for (uint32_t i = 0u; i < hclen; ++i) {
                uint32_t v = 0u;
                if (!br.readBits(3, v))
                    return false;
                cl[kOrder[i]] = static_cast<uint8_t>(v);
            }
            HuffTable ct;
            if (!ct.build(cl, 19))
                return false;
            uint8_t lens[320]{};
            uint32_t idx = 0u;
            const uint32_t total = hlit + hdist;
            while (idx < total) {
                int sym = 0;
                if (!ct.decode(br, sym))
                    return false;
                if (sym < 16) {
                    lens[idx++] = static_cast<uint8_t>(sym);
                    continue;
                }
                uint8_t repVal = 0u;
                uint32_t rep = 0u;
                if (sym == 16) {
                    if (idx == 0u || !br.readBits(2, rep))
                        return false;
                    repVal = lens[idx - 1u];
                    rep += 3u;
                }
                if (sym == 17) {
                    if (!br.readBits(3, rep))
                        return false;
                    rep += 3u;
                }
                if (sym == 18) {
                    if (!br.readBits(7, rep))
                        return false;
                    rep += 11u;
                }
                if (idx + rep > total)
                    return false;
                for (uint32_t r = 0u; r < rep; ++r)
                    lens[idx++] = repVal;
            }
            HuffTable lt, dt;
            if (!lt.build(lens, static_cast<int>(hlit))
                || !dt.build(lens + hlit, static_cast<int>(hdist)))
                return false;
            if (!decodeHuffmanBlock(br, lt, dt, out, maxOut))
                return false;
            continue;
        }
        return false;
    }
    return true;
}

bool containsBytes(const uint8_t* data, size_t len, const char* needle) noexcept {
    const size_t nlen = std::strlen(needle);
    if (nlen == 0u || len < nlen)
        return false;
    for (size_t i = 0u; i + nlen <= len; ++i) {
        if (std::memcmp(data + i, needle, nlen) == 0)
            return true;
    }
    return false;
}

std::string parseOsRevision(const uint8_t* osLow) {
    // Verified at b0:$70B2: CC <major> <minor>, where 0x50 = 80 (v1.80), 0x32 = 50 (v1.50).
    if (osLow[0x00B2] != 0xCCu)
        return {};
    const int maj = static_cast<int>(osLow[0x00B3]);
    const int min = static_cast<int>(osLow[0x00B4]);
    if (maj < 1 || maj > 9 || min > 99)
        return {};
    char buf[32];
    std::snprintf(buf, sizeof(buf), "SQ-80 OS v%d.%02d", maj, min);
    return buf;
}

void fillChipInfo(Sq80RomChipInfo& info, const std::string& name,
                  uint32_t crc, const uint8_t* data, size_t len) {
    info.present = true;
    info.sourceName = name;
    info.crc32 = crc;
    info.sha256 = computeSha256Hex(data, len);
    info.size = len;
}

void storeWaveBank(Sq80RomSet& set, int slot, const std::string& name,
                   uint32_t crc, const uint8_t* data) {
    std::memcpy(set.waveRom.data() + static_cast<size_t>(slot) * Sq80RomSet::kWaveChipSize,
                data, Sq80RomSet::kWaveChipSize);
    fillChipInfo(set.waveBankInfo[static_cast<size_t>(slot)], name, crc,
                 data, Sq80RomSet::kWaveChipSize);
}

bool readFileBytes(const std::filesystem::path& p, std::vector<uint8_t>& out, size_t maxBytes) {
    std::error_code ec;
    const auto sz = std::filesystem::file_size(p, ec);
    if (ec || sz == 0u || sz > maxBytes)
        return false;
    std::ifstream in(p, std::ios::binary);
    if (!in)
        return false;
    out.resize(static_cast<size_t>(sz));
    return static_cast<bool>(in.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(sz)));
}

void updateRevisionString(Sq80RomSet& set) {
    if (set.osLowInfo.present)
        set.firmwareRevision = parseOsRevision(set.osLow.data());
    if (set.osLowInfo.present && set.osLowInfo.crc32 == Sq80RomSet::kCrcOsLow150) {
        set.warning = "OS v1.50 low ROM sum16 is 0x8F8D (label BF8D differs by 0x3000; likely 8/B label typo).";
    }
    if (set.osLowInfo.present && set.osLowInfo.crc32 == Sq80RomSet::kCrcOsLow180) {
        set.warning.clear();
    }
}

} // namespace

uint32_t computeCrc32(const uint8_t* data, size_t len) noexcept {
    if (data == nullptr)
        return 0u;
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0u; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            const uint32_t mask = static_cast<uint32_t>(-static_cast<int32_t>(crc & 1u));
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

uint16_t computeSum16(const uint8_t* data, size_t len) noexcept {
    if (data == nullptr)
        return 0u;
    uint32_t acc = 0u;
    for (size_t i = 0u; i < len; ++i)
        acc += data[i];
    return static_cast<uint16_t>(acc & 0xFFFFu);
}

std::string computeSha256Hex(const uint8_t* data, size_t len) {
    uint32_t st[8] = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
    };
    const size_t full = (len / 64u) * 64u;
    for (size_t i = 0u; i < full; i += 64u)
        sha256Block(st, data + i);
    uint8_t tail[128]{};
    const size_t rem = len - full;
    if (rem > 0u && data != nullptr)
        std::memcpy(tail, data + full, rem);
    tail[rem] = 0x80u;
    const size_t totalTail = (rem < 56u) ? 64u : 128u;
    const uint64_t bitLen = static_cast<uint64_t>(len) * 8u;
    for (int i = 0; i < 8; ++i)
        tail[totalTail - 8u + static_cast<size_t>(i)] = static_cast<uint8_t>((bitLen >> (56 - i * 8)) & 0xFFu);
    sha256Block(st, tail);
    if (totalTail == 128u)
        sha256Block(st, tail + 64u);

    static constexpr char kHex[] = "0123456789abcdef";
    std::string out(64u, '0');
    for (int i = 0; i < 8; ++i) {
        for (int n = 0; n < 8; ++n)
            out[static_cast<size_t>(i * 8 + n)] = kHex[(st[i] >> ((7 - n) * 4)) & 0xFu];
    }
    return out;
}

std::string formatHex32(uint32_t v) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%08x", v);
    return buf;
}

bool ingestRomBlob(Sq80RomSet& set, const std::string& sourceName,
                   const uint8_t* data, size_t len) {
    if (data == nullptr || len == 0u)
        return false;
    const uint32_t crc = computeCrc32(data, len);

    // Exact CRC32 matches first (never rely on filename globs).
    if (len == Sq80RomSet::kOsHalfSize) {
        if (crc == Sq80RomSet::kCrcOsLow180 || (crc == Sq80RomSet::kCrcOsLow150 && set.osLowInfo.crc32 != Sq80RomSet::kCrcOsLow180)) {
            std::memcpy(set.osLow.data(), data, len);
            fillChipInfo(set.osLowInfo, sourceName, crc, data, len);
            updateRevisionString(set);
            return true;
        }
        if (crc == Sq80RomSet::kCrcOsHigh180 || (crc == Sq80RomSet::kCrcOsHigh150 && set.osHighInfo.crc32 != Sq80RomSet::kCrcOsHigh180)) {
            std::memcpy(set.osHigh.data(), data, len);
            fillChipInfo(set.osHighInfo, sourceName, crc, data, len);
            return true;
        }
        if (crc == Sq80RomSet::kCrcKpc150) {
            std::memcpy(set.kpc.data(), data, len);
            fillChipInfo(set.kpcInfo, sourceName, crc, data, len);
            return true;
        }
        // Signature fallback for unlisted SQ-80 OS revisions.
        if (!set.osLowInfo.present && containsBytes(data, len, "SQ-80") && containsBytes(data, len, "CROSS WAVE")) {
            std::memcpy(set.osLow.data(), data, len);
            fillChipInfo(set.osLowInfo, sourceName, crc, data, len);
            updateRevisionString(set);
            return true;
        }
        if (!set.osHighInfo.present && containsBytes(data, len, "FILTER")) {
            const uint16_t resetVec = rdBe16(data + 0x7FFEu);
            const uint16_t irqVec = rdBe16(data + 0x7FF8u);
            if (resetVec >= 0x8000u && irqVec >= 0x8000u && rdBe16(data + 0x7FFCu) >= 0x7000u) {
                std::memcpy(set.osHigh.data(), data, len);
                fillChipInfo(set.osHighInfo, sourceName, crc, data, len);
                return true;
            }
        }
        return false;
    }

    if (len == Sq80RomSet::kWaveChipSize) {
        // Linear bank order is [2202, 2204, 2203, 2205] for bank = (CA3 << 1) | BS.
        if (crc == Sq80RomSet::kCrcWave2202) { storeWaveBank(set, 0, sourceName, crc, data); return true; }
        if (crc == Sq80RomSet::kCrcWave2204) { storeWaveBank(set, 1, sourceName, crc, data); return true; }
        if (crc == Sq80RomSet::kCrcWave2203) { storeWaveBank(set, 2, sourceName, crc, data); return true; }
        if (crc == Sq80RomSet::kCrcWave2205) { storeWaveBank(set, 3, sourceName, crc, data); return true; }
        return false;
    }

    if (len == Sq80RomSet::kWaveRomSize && crc == Sq80RomSet::kCrcVoiceRom020) {
        // SQ80m voice rom 020.bin is already ordered [2202, 2204, 2203, 2205].
        for (int s = 0; s < 4; ++s) {
            const uint8_t* slice = data + static_cast<size_t>(s) * Sq80RomSet::kWaveChipSize;
            storeWaveBank(set, s, sourceName, computeCrc32(slice, Sq80RomSet::kWaveChipSize), slice);
        }
        return true;
    }

    return false;
}

int ingestZipBytes(Sq80RomSet& set, const uint8_t* zipData, size_t zipLen) {
    if (zipData == nullptr || zipLen < 22u)
        return 0;

    // Locate End of Central Directory record (PK\x05\x06).
    size_t eocd = zipLen;
    const size_t minPos = (zipLen > 65557u) ? (zipLen - 65557u) : 0u;
    for (size_t i = zipLen - 22u; i >= minPos; --i) {
        if (rdLe32(zipData + i) == 0x06054b50u) {
            eocd = i;
            break;
        }
        if (i == minPos)
            break;
    }
    if (eocd == zipLen)
        return 0;

    const uint16_t entries = rdLe16(zipData + eocd + 10u);
    const uint32_t cdSize = rdLe32(zipData + eocd + 12u);
    const uint32_t cdOff = rdLe32(zipData + eocd + 16u);
    if (size_t(cdOff) + size_t(cdSize) > zipLen)
        return 0;

    int accepted = 0;
    size_t pos = cdOff;
    std::vector<uint8_t> inflated;
    for (uint16_t e = 0u; e < entries; ++e) {
        if (pos + 46u > zipLen || rdLe32(zipData + pos) != 0x02014b50u)
            break;
        const uint16_t method = rdLe16(zipData + pos + 10u);
        const uint32_t compSize = rdLe32(zipData + pos + 20u);
        const uint32_t uncompSize = rdLe32(zipData + pos + 24u);
        const uint16_t nameLen = rdLe16(zipData + pos + 28u);
        const uint16_t extraLen = rdLe16(zipData + pos + 30u);
        const uint16_t cmtLen = rdLe16(zipData + pos + 32u);
        const uint32_t localOff = rdLe32(zipData + pos + 42u);
        if (pos + 46u + nameLen > zipLen)
            break;
        const std::string name(reinterpret_cast<const char*>(zipData + pos + 46u), nameLen);
        pos += 46u + nameLen + extraLen + cmtLen;

        if (uncompSize == 0u || uncompSize > 1048576u)
            continue;
        if (size_t(localOff) + 30u > zipLen || rdLe32(zipData + localOff) != 0x04034b50u)
            continue;
        const uint16_t lName = rdLe16(zipData + localOff + 26u);
        const uint16_t lExtra = rdLe16(zipData + localOff + 28u);
        const size_t dataOff = size_t(localOff) + 30u + lName + lExtra;
        if (dataOff + compSize > zipLen)
            continue;

        if (method == 0u && compSize == uncompSize) {
            if (ingestRomBlob(set, name, zipData + dataOff, uncompSize))
                ++accepted;
            continue;
        }
        if (method == 8u && inflateRaw(zipData + dataOff, compSize, inflated, uncompSize)) {
            if (inflated.size() == uncompSize && ingestRomBlob(set, name, inflated.data(), inflated.size()))
                ++accepted;
        }
    }
    return accepted;
}

bool ingestRomPath(Sq80RomSet& set, const std::string& path) {
    if (path.empty())
        return false;
    std::error_code ec;
    const std::filesystem::path p(path);
    if (!std::filesystem::exists(p, ec))
        return false;

    std::vector<uint8_t> buf;
    if (std::filesystem::is_regular_file(p, ec)) {
        if (!readFileBytes(p, buf, 8u * 1024u * 1024u))
            return false;
        if (buf.size() >= 4u && rdLe32(buf.data()) == 0x04034b50u)
            return ingestZipBytes(set, buf.data(), buf.size()) > 0;
        return ingestRomBlob(set, p.filename().string(), buf.data(), buf.size());
    }

    if (!std::filesystem::is_directory(p, ec))
        return false;

    std::vector<std::filesystem::path> entries;
    for (const auto& de : std::filesystem::directory_iterator(p, ec)) {
        if (de.is_regular_file(ec))
            entries.push_back(de.path());
    }
    std::sort(entries.begin(), entries.end());

    int hits = 0;
    for (const auto& file : entries) {
        if (!readFileBytes(file, buf, 8u * 1024u * 1024u))
            continue;
        if (buf.size() >= 4u && rdLe32(buf.data()) == 0x04034b50u) {
            hits += ingestZipBytes(set, buf.data(), buf.size());
            continue;
        }
        if (ingestRomBlob(set, file.filename().string(), buf.data(), buf.size()))
            ++hits;
    }
    return hits > 0;
}

} // namespace sq80
