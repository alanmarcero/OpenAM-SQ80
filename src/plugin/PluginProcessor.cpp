// SPDX-License-Identifier: MPL-2.0
#include "plugin/PluginProcessor.h"
#include "plugin/PluginEditor.h"
#include "Sq80BinaryData.h"

#if defined(OPENAM_SQ80_HAS_EMBEDDED_ROM) && OPENAM_SQ80_HAS_EMBEDDED_ROM
 #include "Sq80EmbeddedRomData.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>
#include <random>
#if defined(_M_X64) || defined(_M_IX86) || defined(__i386__) || defined(__x86_64__)
 #include <immintrin.h>
#endif

namespace sq80_plugin {

namespace {

bool isNoRomFlagPresent() {
    if (const char* env = std::getenv("OPENAM_SQ80_NOROM")) {
        if (env[0] == '1')
            return true;
    }
    const auto args = juce::JUCEApplicationBase::getCommandLineParameterArray();
    for (const auto& a : args) {
        if (a == "--norom")
            return true;
    }
    return false;
}

#if defined(OPENAM_SQ80_HAS_EMBEDDED_ROM) && OPENAM_SQ80_HAS_EMBEDDED_ROM
bool isSafeZipData(const uint8_t* p, size_t len) noexcept {
    return len >= 4u && p[0] == 'P' && p[1] == 'K' && p[2] == 3u && p[3] == 4u;
}
#endif

void copyRomPathList(const juce::String& savedPath, std::vector<juce::File>& out) {
    if (savedPath.isNotEmpty())
        out.emplace_back(savedPath);
    const auto docs = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    out.push_back(docs.getChildFile("OpenAM-SQ80/ROMs"));
    out.push_back(docs.getChildFile("OpenAM-SQ80/roms"));
    out.push_back(docs.getChildFile("Alan Marcero/OpenAM-SQ80/ROMs"));
    out.push_back(juce::File::getCurrentWorkingDirectory().getChildFile("roms"));
    const auto exeDir = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory();
    out.push_back(exeDir.getChildFile("roms"));
    out.push_back(exeDir);
    const auto modDir = juce::File::getSpecialLocation(juce::File::currentApplicationFile).getParentDirectory();
    if (modDir != exeDir) {
        out.push_back(modDir.getChildFile("roms"));
        out.push_back(modDir);
    }
    out.push_back(juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Downloads"));
}

void copyCString(char* dst, size_t cap, const std::string& src) noexcept {
    if (cap == 0u)
        return;
    const size_t n = std::min(cap - 1u, src.size());
    std::memcpy(dst, src.data(), n);
    dst[n] = '\0';
}

bool tryLoadSingleRomBlob(sq80::Sq80RomSet& set, const juce::File& file) {
    if (!file.exists())
        return false;
    return sq80::ingestRomPath(set, file.getFullPathName().toStdString());
}

} // namespace

ProcessorOptions& OpenAMSQ80Processor::globalDefaultOptions() noexcept {
    static ProcessorOptions opts;
    return opts;
}

OpenAMSQ80Processor::OpenAMSQ80Processor() : OpenAMSQ80Processor(globalDefaultOptions()) {}

OpenAMSQ80Processor::OpenAMSQ80Processor(const ProcessorOptions& opts)
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      opts_(opts),
      apvts_(*this, nullptr, "OpenAMSQ80Params", sq80_params::createLayout()),
      midiCc_(apvts_),
      patchManager_("OpenAM-SQ80") {
    for (auto& brd : boards_)
        brd = std::make_unique<sq80::Sq80Board>();
    if (isNoRomFlagPresent())
        opts_.disableRomAutoDiscovery = true;
    initAfterConstruction();
}

OpenAMSQ80Processor::~OpenAMSQ80Processor() {
    if (lastSession_ != nullptr)
        lastSession_->shutdown();
    for (const auto& s : specs_)
        apvts_.removeParameterListener(s.id, this);
    apvts_.removeParameterListener("master_vol", this);
    apvts_.removeParameterListener("data_slider", this);
}

void OpenAMSQ80Processor::initAfterConstruction() {
    specs_ = sq80_params::patchSpecs();
    rawParams_.reserve(specs_.size());
    for (const auto& s : specs_) {
        rawParams_.push_back(apvts_.getRawParameterValue(s.id));
        apvts_.addParameterListener(s.id, this);
    }
    masterVolRaw_ = apvts_.getRawParameterValue("master_vol");
    dataSliderRaw_ = apvts_.getRawParameterValue("data_slider");
    unisonRefs_.bind(apvts_);
    apvts_.addParameterListener("master_vol", this);
    apvts_.addParameterListener("data_slider", this);

    if (opts_.isolatedDataDir != juce::File()) {
        opts_.isolatedDataDir.createDirectory();
        patchManager_.setDatabaseFile(opts_.isolatedDataDir.getChildFile("patch-db.json"));
    } else if (wrapperType != wrapperType_Undefined) {
        patchManager_.loadDatabase();
    }

    settings_.loadDefaults("OpenAM-SQ80", settingsFile());
    settings_.useClassicBender = false;
    keybedVisible_.store(settings_.keyboardVisible, std::memory_order_release);
    pushRtSettings();
    updateReportedLatency();

    loadFactoryBank();
    if (!banks_.empty() && !banks_[0].patches.empty()) {
        currentRawPatch_ = banks_[0].patches[0];
        rtLastEditBuf_ = currentRawPatch_;
        const auto p = sq80::unpackPatch(currentRawPatch_.data());
        standalone_.setPatch(p);
        syncApvtsFromPatch(p);
    }

    patchManager_.setCartridgeSlots({
        {"cart_a", "Cartridge A", {}},
        {"cart_b", "Cartridge B", {}}
    });

    if (!opts_.disableRomAutoDiscovery)
        runRomAutoDiscovery();

    {
        std::lock_guard<std::mutex> lk(boardMutex_);
        refreshFallbackVfdLocked();
        publishSnapshot(romLoaded_.load(std::memory_order_acquire));
    }
    const auto initBlock = capturePatchBlock();
    abSlots_.captureCurrentIntoActive(initBlock);
    undo_.reset(initBlock);

    if (!opts_.disableLastSession && opts_.isolatedDataDir == juce::File()) {
        lastSession_ = std::make_unique<suite::LastSessionState>(*this, "OpenAM-SQ80");
        lastSession_->initialize();
    }
}

juce::File OpenAMSQ80Processor::settingsFile() const {
    if (opts_.isolatedDataDir != juce::File())
        return opts_.isolatedDataDir.getChildFile("extended-preferences.xml");
    return {};
}

juce::File OpenAMSQ80Processor::userBanksRoot() const {
    if (opts_.isolatedDataDir != juce::File())
        return opts_.isolatedDataDir.getChildFile("UserBanks");
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
        .getChildFile("OpenAM-SQ80")
        .getChildFile("UserBanks");
}

void OpenAMSQ80Processor::loadFactoryBank() {
    banks_.clear();
    auto addBundled = [&](const char* id, const char* name, const char* data, int size) {
        StoredBank sb;
        sb.id = id;
        sb.name = name;
        sb.kind = suite::BankKind::Factory;
        sb.readOnly = true;
        const auto* ptr = reinterpret_cast<const uint8_t*>(data);
        sb.patches = sq80::extractPatchesFromSysexBuffer(ptr, static_cast<size_t>(size));
        if (sb.patches.empty())
            sb.patches.push_back(sq80::packPatch(sq80::makeInitPatch()));
        banks_.push_back(std::move(sb));
    };
    addBundled("sq80_alan_m", "Alan M Bank A",
               Sq80BinaryData::Alan_M_SQ80_Bank_A_syx, Sq80BinaryData::Alan_M_SQ80_Bank_A_syxSize);
    addBundled("sq80_factory", "INT Factory v1.80",
               Sq80BinaryData::sq80_factory_v180_syx, Sq80BinaryData::sq80_factory_v180_syxSize);

    const auto& primary = banks_[0];
    rtFactoryPatchCount_ = static_cast<int>(std::min<size_t>(primary.patches.size(), rtFactoryPatches_.size()));
    for (int i = 0; i < rtFactoryPatchCount_; ++i)
        rtFactoryPatches_[static_cast<size_t>(i)] = primary.patches[static_cast<size_t>(i)];

    scanDiskUserBanks();
    rebuildPatchManager();
}

void OpenAMSQ80Processor::scanDiskUserBanks() {
    static constexpr int64_t kMaxSysexBytes = 16LL * 1024LL * 1024LL;
    banks_.erase(std::remove_if(banks_.begin(), banks_.end(),
                                [](const StoredBank& b) { return b.fromDiskScan; }),
                 banks_.end());

    const auto zipCache = patchManager_.zipCacheDirectory();
    auto scanTarget = [&](const juce::String& bankId, const juce::String& bankName,
                          const juce::File& target, bool readOnly, bool recursive) {
        if (findBankMut(bankId) != nullptr)
            return;
        const auto files = suite::PatchBankManager::collectPatchFiles(
            target, ".syx;.mid", zipCache, recursive);
        StoredBank sb;
        sb.id = bankId;
        sb.name = bankName;
        sb.kind = suite::BankKind::User;
        sb.readOnly = readOnly;
        sb.fromDiskScan = true;
        sb.folderPath = target;
        for (const auto& f : files) {
            if (!f.existsAsFile() || f.getSize() <= 0 || f.getSize() > kMaxSysexBytes)
                continue;
            juce::MemoryBlock mb;
            if (!f.loadFileAsData(mb) || mb.getSize() == 0u)
                continue;
            const auto extracted = sq80::extractPatchesFromSysexBuffer(
                static_cast<const uint8_t*>(mb.getData()), mb.getSize());
            for (const auto& rp : extracted) {
                sb.patches.push_back(rp);
                sb.patchFiles.push_back(f);
            }
        }
        if (!sb.patches.empty())
            banks_.push_back(std::move(sb));
    };

    const auto root = userBanksRoot();
    if (root.isDirectory()) {
        scanTarget("user_root", "UserBanks Root", root, false, false);
        const bool skipCache = (zipCache != juce::File() && zipCache.isAChildOf(root));
        for (const auto& sub : root.findChildFiles(juce::File::findDirectories, false)) {
            if (sub.isSymbolicLink() || (skipCache && (sub == zipCache || sub.isAChildOf(zipCache))))
                continue;
            scanTarget("user_" + sub.getFileName(), sub.getFileName(), sub, false, true);
        }
    }
    for (const auto& src : patchManager_.externalSources()) {
        if (!src.enabled)
            continue;
        const juce::File target(src.path);
        if (!target.exists())
            continue;
        scanTarget("ext_" + src.id, target.getFileNameWithoutExtension(), target, true, true);
    }
}

void OpenAMSQ80Processor::rescanUserBanks() {
    scanDiskUserBanks();
    rebuildPatchManager();
}

void OpenAMSQ80Processor::rebuildPatchManager() {
    std::vector<suite::BankRecord> recs;
    recs.reserve(banks_.size());
    for (size_t bi = 0u; bi < banks_.size(); ++bi) {
        const auto& b = banks_[bi];
        suite::BankRecord br;
        br.id = b.id;
        br.name = b.name;
        br.kind = b.kind;
        br.readOnly = b.readOnly || (b.kind == suite::BankKind::Factory);
        br.originalIndex = static_cast<int>(bi);
        br.folderPath = b.folderPath;
        br.patches.reserve(b.patches.size());
        for (size_t si = 0u; si < b.patches.size(); ++si) {
            suite::PatchRecord pr;
            pr.uri = b.id + "::" + juce::String(static_cast<int>(si));
            pr.bankId = b.id;
            pr.bankIndex = static_cast<int>(bi);
            pr.slotIndex = static_cast<int>(si);
            pr.name = juce::String(sq80::patchName(b.patches[si].data())).trim();
            pr.stdCategory = suite::mapNativeCategoryToStandard({}, pr.name);
            pr.contentHash = suite::fnv1a64(b.patches[si].data(), sq80::kPatchSize);
            pr.readOnly = br.readOnly;
            if (si < b.patchFiles.size())
                pr.sourceFile = b.patchFiles[si];
            br.patches.push_back(std::move(pr));
        }
        recs.push_back(std::move(br));
    }
    patchManager_.setBanks(std::move(recs));
}

void OpenAMSQ80Processor::tryLoadEmbeddedRom(sq80::Sq80RomSet& set) const {
#if defined(OPENAM_SQ80_HAS_EMBEDDED_ROM) && OPENAM_SQ80_HAS_EMBEDDED_ROM
    for (int i = 0; i < Sq80EmbeddedRomData::namedResourceListSize; ++i) {
        int sz = 0;
        const char* raw = Sq80EmbeddedRomData::getNamedResource(Sq80EmbeddedRomData::namedResourceList[i], sz);
        if (raw == nullptr || sz <= 0)
            continue;
        const auto* u = reinterpret_cast<const uint8_t*>(raw);
        if (isSafeZipData(u, static_cast<size_t>(sz))) {
            sq80::ingestZipBytes(set, u, static_cast<size_t>(sz));
            continue;
        }
        sq80::ingestRomBlob(set, Sq80EmbeddedRomData::originalFilenames[i], u, static_cast<size_t>(sz));
    }
#else
    juce::ignoreUnused(set);
#endif
}

void OpenAMSQ80Processor::runRomAutoDiscovery() {
    sq80::Sq80RomSet set;
    juce::String msg;
    tryLoadEmbeddedRom(set);
    if (set.isComplete()) {
        commitRomSet(set, "(Embedded)", msg);
        return;
    }

    juce::String saved;
    {
        std::lock_guard<std::mutex> lk(metaMutex_);
        saved = savedRomPath_;
    }
    std::vector<juce::File> paths;
    copyRomPathList(saved, paths);
    juce::File firstHit;
    for (const auto& candidate : paths) {
        if (!candidate.exists())
            continue;
        if (tryLoadSingleRomBlob(set, candidate) && firstHit == juce::File())
            firstHit = candidate;
        if (set.isComplete()) {
            commitRomSet(set, firstHit.getFullPathName(), msg);
            return;
        }
    }
}

bool OpenAMSQ80Processor::commitRomSet(const sq80::Sq80RomSet& set, const juce::String& label, juce::String& outMsg) {
    if (!set.isComplete()) {
        outMsg = "Incomplete SQ-80 ROM set (need OS low/high + 2202/2203/2204/2205 or voice rom 020).";
        return false;
    }

    {
        std::lock_guard<std::mutex> lk(boardMutex_);
        for (auto& brd : boards_) {
            brd->loadRomSet(set);
            brd->bootUntilReady(5000);
            brd->setSysexEnabled(true);
        }
        syncBoardCartridgeLocked();
        const bool activeIsCartA = (currentBankId_ == "sq80_cart_a");
        const bool activeIsCartB = (currentBankId_ == "sq80_cart_b");
        if (const auto* intBank = findBank((activeIsCartA || activeIsCartB) ? lastInternalBankId_ : currentBankId_);
            intBank != nullptr && intBank->patches.size() == sq80::kBankPatchCount) {
            seedInternalBankLocked(*intBank, true);
        }
        if (const auto* activeBank = findBank(currentBankId_);
            activeBank != nullptr && !activeBank->patches.empty()) {
            const int slot = std::clamp(currentPatchIdx_, 0, static_cast<int>(activeBank->patches.size()) - 1) % 40;
            const int hwProg = activeIsCartA ? (40 + slot) : (activeIsCartB ? (80 + slot) : slot);
            const uint8_t bounceProg = static_cast<uint8_t>((slot + 1) % static_cast<int>(sq80::kBankPatchCount));
            for (auto& brd : boards_) {
                brd->sendMidiByte(0xC0u);
                brd->sendMidiByte(bounceProg);
                brd->stepCycles(80000, true);
                brd->writeEditBuffer(activeBank->patches[static_cast<size_t>(slot)].data());
                brd->sendMidiByte(0xC0u);
                brd->sendMidiByte(static_cast<uint8_t>(hwProg));
                brd->stepCycles(240000, true);
            }
            rtCurrentSlot_ = slot;
            rtCurrentProgram_ = hwProg;
            rtLastFwProgram_ = static_cast<uint8_t>(hwProg);
        }
        boards_[0]->readEditBuffer(rtLastEditBuf_.data());
        for (auto& eng : hwEngines_)
            eng.prepare(sampleRate_);
        resetHwRoutingStateRt();
        rtHwScopeRing_.fill(0.0f);
        rtHwScopePos_ = 0;
    }
    romLoaded_.store(true, std::memory_order_release);

    {
        std::lock_guard<std::mutex> lk(metaMutex_);
        savedRomPath_ = label;
        romVersionStr_ = set.firmwareRevision.empty() ? juce::String("SQ-80 OS") : juce::String(set.firmwareRevision);
        romCrcStr_ = juce::String(sq80::formatHex32(set.osLowInfo.crc32)) + " / " + juce::String(sq80::formatHex32(set.osHighInfo.crc32));
        romShaStr_ = juce::String(set.osLowInfo.sha256).substring(0, 16) + "...";
        romWarningStr_ = juce::String(set.warning);
    }

    outMsg = "Loaded " + juce::String(set.firmwareRevision.empty() ? "SQ-80 OS" : set.firmwareRevision);
    if (!set.warning.empty())
        outMsg += " (Warning: " + juce::String(set.warning) + ")";
    {
        std::lock_guard<std::mutex> lk(boardMutex_);
        publishSnapshot(true);
    }
    return true;
}

bool OpenAMSQ80Processor::loadRomFileOrDir(const juce::File& file, juce::String& outMessage) {
    if (!file.exists()) {
        outMessage = "Selected ROM path does not exist.";
        return false;
    }
    sq80::Sq80RomSet set;
    {
        std::lock_guard<std::mutex> lk(boardMutex_);
        if (boards_[0]->romLoaded())
            set = boards_[0]->romSet();
    }
    tryLoadSingleRomBlob(set, file);
    if (!set.isComplete() && file.existsAsFile())
        tryLoadSingleRomBlob(set, file.getParentDirectory());
    if (!set.isComplete()) {
        outMessage = "Need OS low/high plus wave chips 2202, 2203, 2204, 2205 (or a combined zip).";
        return false;
    }
    const bool ok = commitRomSet(set, file.getFullPathName(), outMessage);
    if (ok && lastSession_ != nullptr)
        lastSession_->markDirty();
    return ok;
}

bool OpenAMSQ80Processor::importSysexFile(const juce::File& file, juce::String& outMessage, const juce::String& targetCartSlot) {
    if (!file.existsAsFile()) {
        outMessage = "File not found.";
        return false;
    }
    juce::MemoryBlock mb;
    if (!file.loadFileAsData(mb) || mb.getSize() == 0u) {
        outMessage = "Could not read file.";
        return false;
    }
    const auto* data = static_cast<const uint8_t*>(mb.getData());
    const size_t sz = mb.getSize();
    auto patches = sq80::extractPatchesFromSysexBuffer(data, sz);

    // Also allow loading raw 8 KB+ EEPROM cartridge images (40 x 102 B patches).
    if (patches.empty() && sz >= sq80::kBankRawSize && (sz == 8192u || sz == 16384u || sz == 32768u)) {
        for (size_t i = 0u; i + sq80::kPatchSize <= std::min<size_t>(sz, sq80::kBankRawSize * 2u); i += sq80::kPatchSize) {
            sq80::RawPatch rp{};
            std::memcpy(rp.data(), data + i, sq80::kPatchSize);
            patches.push_back(rp);
        }
    }
    if (patches.empty()) {
        outMessage = "No valid SQ-80 / ESQ-1 SysEx patches found.";
        return false;
    }

    const bool isCartA = (targetCartSlot == "cart_a");
    const bool isCartB = (targetCartSlot == "cart_b");
    const juce::String bankId = isCartA ? "sq80_cart_a" : (isCartB ? "sq80_cart_b" : ("user_" + file.getFileNameWithoutExtension()));
    const juce::String bankName = isCartA ? ("CART A: " + file.getFileNameWithoutExtension())
                                          : (isCartB ? ("CART B: " + file.getFileNameWithoutExtension())
                                                     : file.getFileNameWithoutExtension());

    if (auto* existing = findBankMut(bankId)) {
        existing->name = bankName;
        existing->patches = patches;
    }
    if (findBankMut(bankId) == nullptr) {
        StoredBank sb;
        sb.id = bankId;
        sb.name = bankName;
        sb.kind = (isCartA || isCartB) ? suite::BankKind::Cartridge : suite::BankKind::User;
        sb.patches = patches;
        banks_.push_back(std::move(sb));
    }
    if (isCartA) {
        cartARaw_.assign(data, data + sz);
        cartALoaded_.store(true, std::memory_order_release);
        patchManager_.setCartridgePath("cart_a", file.getFullPathName());
        std::lock_guard<std::mutex> lk(boardMutex_);
        syncBoardCartridgeLocked();
    }
    if (isCartB) {
        cartBRaw_.assign(data, data + sz);
        cartBLoaded_.store(true, std::memory_order_release);
        patchManager_.setCartridgePath("cart_b", file.getFullPathName());
        std::lock_guard<std::mutex> lk(boardMutex_);
        syncBoardCartridgeLocked();
    }
    rebuildPatchManager();
    selectBankPatch(bankId, 0);
    outMessage = "Imported " + juce::String(static_cast<int>(patches.size())) + " patch(es) from " + file.getFileName();
    return true;
}

bool OpenAMSQ80Processor::exportCurrentPatchSysex(const juce::File& file) const {
    const auto raw = packCurrentApvtsRaw();
    const auto syx = sq80::encodeSingleSysex(raw.data(), 0u);
    return file.replaceWithData(syx.data(), syx.size());
}

bool OpenAMSQ80Processor::exportCurrentBankSysex(const juce::File& file) const {
    std::array<uint8_t, sq80::kBankRawSize> raw{};
    const auto* bank = findBank(currentBankId_);
    for (size_t i = 0u; i < sq80::kBankPatchCount; ++i) {
        const auto& src = (bank != nullptr && i < bank->patches.size()) ? bank->patches[i] : currentRawPatch_;
        std::memcpy(raw.data() + i * sq80::kPatchSize, src.data(), sq80::kPatchSize);
    }
    const auto syx = sq80::encodeBankSysex(raw.data(), 0u);
    return file.replaceWithData(syx.data(), syx.size());
}

bool OpenAMSQ80Processor::backupOsRam(const juce::File& file) const {
    auto& mtx = const_cast<std::mutex&>(boardMutex_);
    std::lock_guard<std::mutex> lk(mtx);
    return file.replaceWithData(boards_[0]->osRam().data(), boards_[0]->osRam().size());
}

bool OpenAMSQ80Processor::restoreOsRam(const juce::File& file) {
    juce::MemoryBlock mb;
    if (!file.loadFileAsData(mb) || mb.getSize() != sq80::Sq80Board::kOsRamSize)
        return false;
    {
        std::lock_guard<std::mutex> lk(boardMutex_);
        for (auto& brd : boards_) {
            std::memcpy(brd->osRam().data(), mb.getData(), sq80::Sq80Board::kOsRamSize);
            if (brd->romLoaded()) {
                brd->reset(true);
                brd->bootUntilReady(5000);
                brd->setSysexEnabled(true);
            }
        }
        resetHwRoutingStateRt();
        publishSnapshot(romLoaded_.load(std::memory_order_acquire));
    }
    return true;
}

void OpenAMSQ80Processor::selectBankPatch(const juce::String& bankId, int slotIdx) {
    const auto* bank = findBank(bankId);
    if (bank == nullptr || bank->patches.empty())
        return;
    const bool bankChanged = (currentBankId_ != bank->id);
    const int clamped = std::clamp(slotIdx, 0, static_cast<int>(bank->patches.size()) - 1);
    currentBankId_ = bank->id;
    currentPatchIdx_ = clamped;
    currentRawPatch_ = bank->patches[static_cast<size_t>(clamped)];
    patchManager_.recordRecent(bank->id + "::" + juce::String(clamped));

    // Preserve parameter-locked values across patch changes.
    auto unpacked = sq80::unpackPatch(currentRawPatch_.data());
    for (size_t i = 0u; i < specs_.size(); ++i) {
        if (!midiCc_.isLocked(specs_[i].id))
            continue;
        specs_[i].set(unpacked, static_cast<int>(std::lround(rawParams_[i]->load())));
    }
    currentRawPatch_ = sq80::packPatch(unpacked);

    syncApvtsFromPatch(unpacked);
    const bool romReady = romLoaded_.load(std::memory_order_acquire);
    const bool isCartA = (bank->id == "sq80_cart_a");
    const bool isCartB = (bank->id == "sq80_cart_b");
    if (!isCartA && !isCartB)
        lastInternalBankId_ = bank->id;
    const bool isInternalBank = (bank->id == "sq80_alan_m" || bank->id == "sq80_factory");
    const int slot = clamped % 40;
    const int hwProg = isCartA ? (40 + slot) : (isCartB ? (80 + slot) : slot);
    {
        std::lock_guard<std::mutex> lk(boardMutex_);
        if (!isCartA && !isCartB && bankChanged && bank->patches.size() == sq80::kBankPatchCount)
            seedInternalBankLocked(*bank, boards_[0]->romLoaded());
        rtCurrentSlot_ = slot;
        rtCurrentProgram_ = hwProg;
        rtLastEditBuf_ = currentRawPatch_;
        standalone_.setPatch(unpacked);
        refreshFallbackVfdLocked();
        publishSnapshot(romReady);
    }
    if (romReady) {
        UiCmd cmd;
        cmd.type = UiCmd::Type::SelectProgram;
        cmd.a = static_cast<uint8_t>(hwProg);
        cmd.b = (isCartA || isCartB) ? 2u : (isInternalBank ? 0u : 1u);
        cmd.raw = currentRawPatch_;
        uiQueue_.push(cmd);
    }
    if (!romReady)
        queuePatchToAudio(unpacked, false);
    if (lastSession_ != nullptr)
        lastSession_->markDirty();
}

void OpenAMSQ80Processor::stepPatch(int delta) {
    const auto* bank = findBank(currentBankId_);
    if (bank == nullptr || bank->patches.empty())
        return;
    const int n = static_cast<int>(bank->patches.size());
    const int next = ((currentPatchIdx_ + delta) % n + n) % n;
    selectBankPatch(currentBankId_, next);
}

void OpenAMSQ80Processor::loadInitPatch() {
    pushUndoSnapshot("init");
    const auto p = sq80::makeInitPatch();
    currentRawPatch_ = sq80::packPatch(p);
    syncApvtsFromPatch(p);
    queuePatchToAudio(p, false);
    {
        std::lock_guard<std::mutex> lk(boardMutex_);
        rtLastEditBuf_ = currentRawPatch_;
        standalone_.setPatch(p);
        refreshFallbackVfdLocked();
        publishSnapshot(romLoaded_.load(std::memory_order_acquire));
    }
}

void OpenAMSQ80Processor::loadMutatedPatch(float amount01) {
    pushUndoSnapshot("mutate");
    auto p = sq80::unpackPatch(currentRawPatch_.data());
    std::mt19937 rng(static_cast<uint32_t>(juce::Time::getMillisecondCounter()));
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
    const float amt = std::clamp(amount01, 0.0f, 1.0f) * 0.35f;
    for (const auto& s : specs_) {
        if (midiCc_.isLocked(s.id) || s.kind == sq80_params::Kind::Bool)
            continue;
        const int cur = s.get(p);
        const int span = s.maxVal - s.minVal;
        const int next = std::clamp(cur + static_cast<int>(std::lround(dist(rng) * amt * float(span))), s.minVal, s.maxVal);
        s.set(p, next);
    }
    currentRawPatch_ = sq80::packPatch(p);
    syncApvtsFromPatch(p);
    queuePatchToAudio(p, false);
    {
        std::lock_guard<std::mutex> lk(boardMutex_);
        rtLastEditBuf_ = currentRawPatch_;
        standalone_.setPatch(p);
        refreshFallbackVfdLocked();
        publishSnapshot(romLoaded_.load(std::memory_order_acquire));
    }
    if (lastSession_ != nullptr)
        lastSession_->markDirty();
}

void OpenAMSQ80Processor::revertCurrentPatch() {
    selectBankPatch(currentBankId_, currentPatchIdx_);
}

void OpenAMSQ80Processor::parameterChanged(const juce::String& paramID, float newValue) {
    if (suppressParamListener_.load(std::memory_order_acquire))
        return;
    if (paramID == "data_slider") {
        pendingDataSlider_.store(static_cast<int>(std::lround(newValue)), std::memory_order_release);
        return;
    }
    if (paramID == "master_vol")
        return;
    // SYNC and AM are hardware-mutually-exclusive; clear the partner APVTS param so processBlock never reverts it.
    if (paramID == "mode_sync" && newValue > 0.5f) {
        if (auto* am = apvts_.getParameter("mode_am"); am != nullptr && am->getValue() > 0.5f) {
            suppressParamListener_.store(true, std::memory_order_release);
            am->setValueNotifyingHost(0.0f);
            suppressParamListener_.store(false, std::memory_order_release);
        }
    } else if (paramID == "mode_am" && newValue > 0.5f) {
        if (auto* sync = apvts_.getParameter("mode_sync"); sync != nullptr && sync->getValue() > 0.5f) {
            suppressParamListener_.store(true, std::memory_order_release);
            sync->setValueNotifyingHost(0.0f);
            suppressParamListener_.store(false, std::memory_order_release);
        }
    }
    apvtsDirty_.store(true, std::memory_order_release);
}

void OpenAMSQ80Processor::syncApvtsFromPatch(const sq80::Sq80Patch& p) {
    suppressParamListener_.store(true, std::memory_order_release);
    for (const auto& s : specs_) {
        if (auto* rp = apvts_.getParameter(s.id)) {
            const float norm = rp->convertTo0to1(static_cast<float>(s.get(p)));
            if (std::abs(rp->getValue() - norm) > 1e-5f)
                rp->setValueNotifyingHost(norm);
        }
    }
    suppressParamListener_.store(false, std::memory_order_release);
}

void OpenAMSQ80Processor::queuePatchToAudio(const sq80::Sq80Patch& p, bool pushUndo) {
    if (pushUndo)
        pushUndoSnapshot("edit");
    UiCmd cmd;
    cmd.type = UiCmd::Type::ApplyPatch;
    cmd.raw = sq80::packPatch(p);
    currentRawPatch_ = cmd.raw;
    uiQueue_.push(cmd);
}

bool OpenAMSQ80Processor::consumeBoardPatchChanged(sq80::Sq80Patch& outPatch) noexcept {
    if (!boardPatchDirty_.exchange(false, std::memory_order_acq_rel))
        return false;
    outPatch = sq80::unpackPatch(rtBoardPatchCopy_.data());
    currentRawPatch_ = rtBoardPatchCopy_;
    return true;
}

void OpenAMSQ80Processor::syncPendingMidiProgramMessageThread() {
    const int pc = pendingMidiPcSlot_.exchange(-1, std::memory_order_acq_rel);
    if (pc < 0 || pc >= 120)
        return;
    const int bankGroup = pc / 40;
    const int slot = pc % 40;
    if (bankGroup == 1 && findBank("sq80_cart_a") != nullptr) {
        currentBankId_ = "sq80_cart_a";
    } else if (bankGroup == 2 && findBank("sq80_cart_b") != nullptr) {
        currentBankId_ = "sq80_cart_b";
    } else if (bankGroup == 0 && (currentBankId_ == "sq80_cart_a" || currentBankId_ == "sq80_cart_b")) {
        if (findBank(lastInternalBankId_) != nullptr)
            currentBankId_ = lastInternalBankId_;
        else
            currentBankId_ = findBank("sq80_alan_m") != nullptr ? "sq80_alan_m" : "sq80_factory";
    }
    currentPatchIdx_ = slot;
    std::lock_guard<std::mutex> lk(boardMutex_);
    refreshFallbackVfdLocked();
    publishSnapshot(romLoaded_.load(std::memory_order_acquire));
}

void OpenAMSQ80Processor::sendUiButton(sq80::Sq80Button btn, bool pressed) {
    if (!romLoaded_.load(std::memory_order_acquire)) {
        if (pressed) {
            const int page = currentPatchIdx_ / 10;
            switch (btn) {
                case sq80::Sq80Button::SoftTop1: selectBankPatch(currentBankId_, page * 10 + 0); return;
                case sq80::Sq80Button::SoftTop2: selectBankPatch(currentBankId_, page * 10 + 1); return;
                case sq80::Sq80Button::SoftTop3: selectBankPatch(currentBankId_, page * 10 + 2); return;
                case sq80::Sq80Button::SoftTop4: selectBankPatch(currentBankId_, page * 10 + 3); return;
                case sq80::Sq80Button::SoftTop5: selectBankPatch(currentBankId_, page * 10 + 4); return;
                case sq80::Sq80Button::SoftBot1: selectBankPatch(currentBankId_, page * 10 + 5); return;
                case sq80::Sq80Button::SoftBot2: selectBankPatch(currentBankId_, page * 10 + 6); return;
                case sq80::Sq80Button::SoftBot3: selectBankPatch(currentBankId_, page * 10 + 7); return;
                case sq80::Sq80Button::SoftBot4: selectBankPatch(currentBankId_, page * 10 + 8); return;
                case sq80::Sq80Button::SoftBot5: selectBankPatch(currentBankId_, page * 10 + 9); return;
                case sq80::Sq80Button::Bank1:    selectBankPatch(currentBankId_, 0 * 10 + (currentPatchIdx_ % 10)); return;
                case sq80::Sq80Button::Bank2:    selectBankPatch(currentBankId_, 1 * 10 + (currentPatchIdx_ % 10)); return;
                case sq80::Sq80Button::Bank3:    selectBankPatch(currentBankId_, 2 * 10 + (currentPatchIdx_ % 10)); return;
                case sq80::Sq80Button::Bank4:    selectBankPatch(currentBankId_, 3 * 10 + (currentPatchIdx_ % 10)); return;
                case sq80::Sq80Button::Up:       stepPatch(+1); return;
                case sq80::Sq80Button::Down:     stepPatch(-1); return;
                case sq80::Sq80Button::Internal: selectBankPatch(findBank("sq80_alan_m") ? "sq80_alan_m" : "sq80_factory", 0); return;
                case sq80::Sq80Button::CartA:    if (findBank("sq80_cart_a")) selectBankPatch("sq80_cart_a", 0); return;
                case sq80::Sq80Button::CartB:    if (findBank("sq80_cart_b")) selectBankPatch("sq80_cart_b", 0); return;
                case sq80::Sq80Button::Compare:  selectAbSlot(1 - activeAbSlot()); return;
                default: break;
            }
        }
        return;
    }
    UiCmd cmd;
    cmd.type = UiCmd::Type::Button;
    cmd.a = static_cast<uint8_t>(btn);
    cmd.b = pressed ? 1u : 0u;
    uiQueue_.push(cmd);
}

void OpenAMSQ80Processor::sendUiNoteOn(int midiNote, int velocity) noexcept {
    UiCmd cmd;
    cmd.type = UiCmd::Type::NoteOn;
    cmd.a = static_cast<uint8_t>(std::clamp(midiNote, 0, 127));
    cmd.b = static_cast<uint8_t>(std::clamp(velocity, 1, 127));
    uiQueue_.push(cmd);
}

void OpenAMSQ80Processor::sendUiNoteOff(int midiNote) noexcept {
    UiCmd cmd;
    cmd.type = UiCmd::Type::NoteOff;
    cmd.a = static_cast<uint8_t>(std::clamp(midiNote, 0, 127));
    uiQueue_.push(cmd);
}

void OpenAMSQ80Processor::sendUiPolyAftertouch(int midiNote, int pressure) noexcept {
    UiCmd cmd;
    cmd.type = UiCmd::Type::PolyAt;
    cmd.a = static_cast<uint8_t>(std::clamp(midiNote, 0, 127));
    cmd.b = static_cast<uint8_t>(std::clamp(pressure, 0, 127));
    uiQueue_.push(cmd);
}

void OpenAMSQ80Processor::sendUiPitchBend(int value14) noexcept {
    UiCmd cmd;
    cmd.type = UiCmd::Type::PitchBend;
    cmd.v16 = static_cast<int16_t>(std::clamp(value14, 0, 16383));
    uiQueue_.push(cmd);
}

void OpenAMSQ80Processor::sendUiModWheel(int value7) noexcept {
    UiCmd cmd;
    cmd.type = UiCmd::Type::ModWheel;
    cmd.a = static_cast<uint8_t>(std::clamp(value7, 0, 127));
    uiQueue_.push(cmd);
}

void OpenAMSQ80Processor::sendUiDataSlider(int value7) noexcept {
    UiCmd cmd;
    cmd.type = UiCmd::Type::DataSlider;
    cmd.a = static_cast<uint8_t>(std::clamp(value7, 0, 127));
    uiQueue_.push(cmd);
}

void OpenAMSQ80Processor::sendUiSustain(bool down) noexcept {
    UiCmd cmd;
    cmd.type = UiCmd::Type::Sustain;
    cmd.a = down ? 1u : 0u;
    uiQueue_.push(cmd);
}

void OpenAMSQ80Processor::triggerPanic() noexcept {
    UiCmd cmd;
    cmd.type = UiCmd::Type::Panic;
    uiQueue_.push(cmd);
}

void OpenAMSQ80Processor::updateHeldMask(int note, bool down) noexcept {
    if (note < 0 || note > 127)
        return;
    if (note < 64) {
        const uint64_t bit = 1ull << note;
        rtHeldLo_ = down ? (rtHeldLo_ | bit) : (rtHeldLo_ & ~bit);
        return;
    }
    const uint64_t bit = 1ull << (note - 64);
    rtHeldHi_ = down ? (rtHeldHi_ | bit) : (rtHeldHi_ & ~bit);
}

void OpenAMSQ80Processor::resetHwRoutingStateRt() noexcept {
    rtHwNotes_.fill(HwNoteOwner{});
    rtHwNoteAge_ = 0u;
    rtBoardHeldCount_.fill(0);
    rtBoardSustainedCount_.fill(0);
    rtBoardWakeSamples_.fill(0);
    rtHwStealRr_ = 0u;
    rtSustainDown_ = false;
    rtChannelAt7_ = 0;
    rtMidiVol7_ = 127;
    rtBoardLastPitchBend_.fill(rtPitchBend14_);
    rtBoardLastModWheel_.fill(rtModWheel7_);
    rtBoardLastChanAt_.fill(0);
    rtBoardLastMidiVol_.fill(127);
    rtBoardLastSustain_.fill(false);
    rtPendingPcMask_ = 0u;
}

bool OpenAMSQ80Processor::boardNeedsStepRt(size_t boardIdx) const noexcept {
    if (boardIdx == 0u)
        return true;
    if (rtBoardHeldCount_[boardIdx] > 0 || rtBoardSustainedCount_[boardIdx] > 0 || rtBoardWakeSamples_[boardIdx] > 0)
        return true;
    if (boards_[boardIdx]->duart().rxAQueued() > 0u || boards_[boardIdx]->duart().rxBQueued() > 0u)
        return true;
    for (const auto& vc : boards_[boardIdx]->voiceCv()) {
        if (vc.vca > 9u)
            return true;
    }
    return !hwEngines_[boardIdx].isSilent();
}

void OpenAMSQ80Processor::syncEditBufferToBoardsRt(const sq80::RawPatch& raw,
                                                   bool writeInternalSlot,
                                                   size_t firstBoard) noexcept {
    const size_t slotOff = sq80::Sq80Board::kInternalPatchesAddr
                         + static_cast<size_t>(rtCurrentSlot_ % 40) * sq80::kPatchSize;
    for (size_t b = firstBoard; b < kNumHwBoards; ++b) {
        boards_[b]->writeEditBuffer(raw.data());
        if (writeInternalSlot)
            std::memcpy(boards_[b]->osRam().data() + slotOff, raw.data(), sq80::kPatchSize);
    }
}

void OpenAMSQ80Processor::dispatchHwNoteOnRt(bool fromUi, uint8_t ch, uint8_t note, uint8_t vel) noexcept {
    const bool mono = (boards_[0]->osRam()[sq80::Sq80Board::kEditBufferAddr + 93u] & 0x80u) != 0u;
    size_t boardIdx = 0u;
    HwNoteOwner* slot = nullptr;
    for (auto& entry : rtHwNotes_) {
        if ((entry.active || entry.sustained) && entry.fromUi == fromUi && entry.ch == ch && entry.note == note) {
            slot = &entry;
            boardIdx = mono ? 0u : static_cast<size_t>(entry.board);
            break;
        }
    }

    if (slot != nullptr) {
        if (slot->active)
            rtBoardHeldCount_[slot->board] = std::max(0, rtBoardHeldCount_[slot->board] - 1);
        if (slot->sustained)
            rtBoardSustainedCount_[slot->board] = std::max(0, rtBoardSustainedCount_[slot->board] - 1);
        slot->active = true;
        slot->sustained = false;
        slot->board = static_cast<uint8_t>(boardIdx);
        slot->age = ++rtHwNoteAge_;
        ++rtBoardHeldCount_[boardIdx];
    }

    if (slot == nullptr) {
        if (!mono) {
            const bool layered = (boards_[0]->osRam()[sq80::Sq80Board::kEditBufferAddr + 97u] & 0x80u) != 0u;
            const int voicesPerNote = layered ? 2 : 1;
            bool foundFree = false;
            // Keep extra boards asleep while board 0 (or an earlier board) has free voices.
            for (size_t b = 0u; b < kNumHwBoards; ++b) {
                int activeVca = 0;
                for (const auto& vc : boards_[b]->voiceCv()) {
                    if (vc.vca > 9u)
                        ++activeVca;
                }
                const int load = std::max((rtBoardHeldCount_[b] + rtBoardSustainedCount_[b]) * voicesPerNote, activeVca);
                if (load < sq80::Sq80Board::kNumVoices) {
                    boardIdx = b;
                    foundFree = true;
                    break;
                }
            }
            if (!foundFree) {
                // All 24 voices busy: prefer stealing from a board with fewer held/sustained notes.
                size_t best = rtHwStealRr_;
                int bestHeld = rtBoardHeldCount_[best] + rtBoardSustainedCount_[best];
                for (size_t step = 1u; step < kNumHwBoards; ++step) {
                    const size_t cand = (rtHwStealRr_ + step) % kNumHwBoards;
                    const int candHeld = rtBoardHeldCount_[cand] + rtBoardSustainedCount_[cand];
                    if (candHeld < bestHeld) {
                        best = cand;
                        bestHeld = candHeld;
                    }
                }
                rtHwStealRr_ = (best + 1u) % kNumHwBoards;
                boardIdx = best;
            }
        }
        size_t freeIdx = rtHwNotes_.size();
        size_t oldestIdx = 0u;
        for (size_t i = 0u; i < rtHwNotes_.size(); ++i) {
            if (!rtHwNotes_[i].active && !rtHwNotes_[i].sustained) {
                freeIdx = i;
                break;
            }
            if (rtHwNotes_[i].age < rtHwNotes_[oldestIdx].age)
                oldestIdx = i;
        }
        if (freeIdx == rtHwNotes_.size()) {
            auto& evicted = rtHwNotes_[oldestIdx];
            if (evicted.active)
                rtBoardHeldCount_[evicted.board] = std::max(0, rtBoardHeldCount_[evicted.board] - 1);
            if (evicted.sustained)
                rtBoardSustainedCount_[evicted.board] = std::max(0, rtBoardSustainedCount_[evicted.board] - 1);
            freeIdx = oldestIdx;
        }
        rtHwNotes_[freeIdx] = {true, false, fromUi, ch, note, static_cast<uint8_t>(boardIdx), ++rtHwNoteAge_};
        ++rtBoardHeldCount_[boardIdx];
    }

    // Flush any controller changes deferred while this extra board was asleep before sending Note On.
    auto& brd = *boards_[boardIdx];
    if (boardIdx > 0u) {
        if (rtBoardLastPitchBend_[boardIdx] != rtPitchBend14_) {
            brd.sendMidiByte(static_cast<uint8_t>(0xE0u | (rtLastPitchBendCh_ & 0x0Fu)));
            brd.sendMidiByte(static_cast<uint8_t>(rtPitchBend14_ & 0x7F));
            brd.sendMidiByte(static_cast<uint8_t>((rtPitchBend14_ >> 7) & 0x7F));
            rtBoardLastPitchBend_[boardIdx] = rtPitchBend14_;
        }
        if (rtBoardLastModWheel_[boardIdx] != rtModWheel7_) {
            brd.sendMidiByte(static_cast<uint8_t>(0xB0u | (rtLastModCh_ & 0x0Fu)));
            brd.sendMidiByte(1u);
            brd.sendMidiByte(static_cast<uint8_t>(rtModWheel7_ & 0x7F));
            rtBoardLastModWheel_[boardIdx] = rtModWheel7_;
        }
        if (rtBoardLastChanAt_[boardIdx] != rtChannelAt7_) {
            brd.sendMidiByte(static_cast<uint8_t>(0xD0u | (rtLastChanAtCh_ & 0x0Fu)));
            brd.sendMidiByte(static_cast<uint8_t>(rtChannelAt7_ & 0x7F));
            rtBoardLastChanAt_[boardIdx] = rtChannelAt7_;
        }
        if (rtBoardLastMidiVol_[boardIdx] != rtMidiVol7_) {
            brd.sendMidiByte(static_cast<uint8_t>(0xB0u | (rtLastMidiVolCh_ & 0x0Fu)));
            brd.sendMidiByte(7u);
            brd.sendMidiByte(static_cast<uint8_t>(rtMidiVol7_ & 0x7F));
            rtBoardLastMidiVol_[boardIdx] = rtMidiVol7_;
        }
        if (rtBoardLastSustain_[boardIdx] != rtSustainDown_) {
            brd.sendSustain(rtSustainDown_);
            rtBoardLastSustain_[boardIdx] = rtSustainDown_;
        }
        rtBoardWakeSamples_[boardIdx] = std::max(rtBoardWakeSamples_[boardIdx], static_cast<int>(sampleRate_ * 0.05));
    }
    if (fromUi && note >= 36u && note <= 96u) {
        brd.sendKey(static_cast<uint8_t>(note - 36u), vel, true);
        return;
    }
    brd.sendMidiByte(static_cast<uint8_t>(0x90u | (fromUi ? 0u : (ch & 0x0Fu))));
    brd.sendMidiByte(note);
    brd.sendMidiByte(vel);
}

void OpenAMSQ80Processor::dispatchHwNoteOffRt(bool fromUi, uint8_t ch, uint8_t note, uint8_t vel) noexcept {
    size_t boardIdx = 0u;
    for (auto& entry : rtHwNotes_) {
        if (!entry.active || entry.fromUi != fromUi || entry.ch != ch || entry.note != note)
            continue;
        boardIdx = static_cast<size_t>(entry.board);
        rtBoardHeldCount_[boardIdx] = std::max(0, rtBoardHeldCount_[boardIdx] - 1);
        entry.active = false;
        if (rtSustainDown_) {
            entry.sustained = true;
            ++rtBoardSustainedCount_[boardIdx];
        }
        break;
    }
    if (boardIdx > 0u)
        rtBoardWakeSamples_[boardIdx] = std::max(rtBoardWakeSamples_[boardIdx], static_cast<int>(sampleRate_ * 0.05));

    auto& brd = *boards_[boardIdx];
    if (fromUi && note >= 36u && note <= 96u) {
        brd.sendKey(static_cast<uint8_t>(note - 36u), 64u, false);
        return;
    }
    brd.sendMidiByte(static_cast<uint8_t>(0x80u | (fromUi ? 0u : (ch & 0x0Fu))));
    brd.sendMidiByte(note);
    brd.sendMidiByte(fromUi ? 0u : vel);
}

void OpenAMSQ80Processor::dispatchHwPolyAtRt(bool fromUi, uint8_t ch, uint8_t note, uint8_t pressure) noexcept {
    size_t boardIdx = 0u;
    for (const auto& entry : rtHwNotes_) {
        if ((entry.active || entry.sustained) && entry.fromUi == fromUi && entry.ch == ch && entry.note == note) {
            boardIdx = static_cast<size_t>(entry.board);
            break;
        }
    }
    auto& brd = *boards_[boardIdx];
    if (fromUi && note >= 36u && note <= 96u) {
        brd.sendPolyAftertouch(static_cast<uint8_t>(note - 36u), pressure);
        return;
    }
    brd.sendMidiByte(static_cast<uint8_t>(0xA0u | (fromUi ? 0u : (ch & 0x0Fu))));
    brd.sendMidiByte(note);
    brd.sendMidiByte(pressure);
}

void OpenAMSQ80Processor::setHwSustainRt(bool down,
                                         const std::array<bool, kNumHwBoards>& activeBefore) noexcept {
    rtSustainDown_ = down;
    if (!down) {
        for (auto& entry : rtHwNotes_)
            entry.sustained = false;
        rtBoardSustainedCount_.fill(0);
    }
    for (size_t b = 0u; b < kNumHwBoards; ++b) {
        if (b > 0u && !activeBefore[b])
            continue;
        boards_[b]->sendSustain(down);
        rtBoardLastSustain_[b] = down;
        if (b > 0u)
            rtBoardWakeSamples_[b] = std::max(rtBoardWakeSamples_[b], static_cast<int>(sampleRate_ * 0.05));
    }
}

// The firmware ignores CC 120 and CC 123, so send a note-off for each held key and release the pedal.
void OpenAMSQ80Processor::releaseHeldKeysRt(int ch) noexcept {
    std::array<bool, kNumHwBoards> touched{true, false, false};
    for (size_t b = 1u; b < kNumHwBoards; ++b)
        touched[b] = boardNeedsStepRt(b);

    for (auto& entry : rtHwNotes_) {
        if (!entry.active && !entry.sustained)
            continue;
        const size_t b = static_cast<size_t>(entry.board);
        touched[b] = true;
        if (entry.fromUi && entry.note >= 36u && entry.note <= 96u) {
            boards_[b]->sendKey(static_cast<uint8_t>(entry.note - 36u), 64u, false);
        }
        if (!entry.fromUi || entry.note < 36u || entry.note > 96u) {
            boards_[b]->sendMidiByte(static_cast<uint8_t>(0x80u | (entry.ch & 0x0Fu)));
            boards_[b]->sendMidiByte(entry.note);
            boards_[b]->sendMidiByte(0u);
        }
        entry.active = false;
        entry.sustained = false;
    }

    for (int note = 0; note < 128; ++note) {
        if ((((note < 64 ? rtHeldLo_ : rtHeldHi_) >> (note & 63)) & 1u) == 0u)
            continue;
        boards_[0]->sendMidiByte(static_cast<uint8_t>(0x80 | ((ch > 0 ? ch - 1 : 0) & 0x0F)));
        boards_[0]->sendMidiByte(static_cast<uint8_t>(note));
        boards_[0]->sendMidiByte(0u);
    }

    rtBoardHeldCount_.fill(0);
    rtBoardSustainedCount_.fill(0);
    rtSustainDown_ = false;
    for (size_t b = 0u; b < kNumHwBoards; ++b) {
        if (!touched[b])
            continue;
        boards_[b]->sendSustain(false);
        rtBoardLastSustain_[b] = false;
        if (b > 0u)
            rtBoardWakeSamples_[b] = std::max(rtBoardWakeSamples_[b], static_cast<int>(sampleRate_ * 0.05));
    }
}

void OpenAMSQ80Processor::prepareToPlay(double sampleRate, int) {
    sampleRate_ = std::max(sampleRate, 8000.0);
    std::lock_guard<std::mutex> lk(boardMutex_);
    for (auto& eng : hwEngines_)
        eng.prepare(sampleRate_);
    rtHwScopeRing_.fill(0.0f);
    rtHwScopePos_ = 0;
    standalone_.prepare(sampleRate_);
    analogUnison_.prepare(sampleRate_);
    postFx_.prepare(sampleRate_);
    limiter_.prepare(sampleRate_);
    midiOutFramer_.reset();
}

void OpenAMSQ80Processor::releaseResources() {
    std::lock_guard<std::mutex> lk(boardMutex_);
    analogUnison_.reset();
}

bool OpenAMSQ80Processor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void OpenAMSQ80Processor::handleNrpnRt(int cc, int val, bool romReady) noexcept {
    if (cc == 99) { rtNrpnMsb_ = val; return; }
    if (cc == 98) { rtNrpnLsb_ = val; return; }
    const bool isData = (cc == 6);
    const bool isInc = (cc == 96);
    const bool isDec = (cc == 97);
    if (!isData && !isInc && !isDec)
        return;
    if (rtNrpnMsb_ >= 127 || rtNrpnLsb_ >= 127)
        return;
    const int step = std::max(1, val);
    if (isData)
        rtNrpnVal_ = std::clamp(val, 0, 127);
    if (isInc)
        rtNrpnVal_ = std::clamp(rtNrpnVal_ + step, 0, 127);
    if (isDec)
        rtNrpnVal_ = std::clamp(rtNrpnVal_ - step, 0, 127);
    const uint16_t nrpn = static_cast<uint16_t>((rtNrpnMsb_ << 7) | rtNrpnLsb_);
    auto p = sq80::unpackPatch(rtLastEditBuf_.data());
    if (!sq80::applyNrpnToPatch(p, nrpn, static_cast<uint8_t>(rtNrpnVal_)))
        return;
    rtLastEditBuf_ = sq80::packPatch(p);
    standalone_.setPatch(p);
    if (romReady)
        syncEditBufferToBoardsRt(rtLastEditBuf_, rtCurrentProgram_ < 40);
    if (!boardPatchDirty_.load(std::memory_order_acquire)) {
        rtBoardPatchCopy_ = rtLastEditBuf_;
        boardPatchDirty_.store(true, std::memory_order_release);
    }
}

void OpenAMSQ80Processor::drainUiCommandsRt(bool romReady) noexcept {
    UiCmd cmd;
    while (uiQueue_.pop(cmd)) {
        switch (cmd.type) {
            case UiCmd::Type::Button:
                if (romReady)
                    boards_[0]->sendButton(cmd.a, cmd.b != 0u);
                break;
            case UiCmd::Type::NoteOn:
                updateHeldMask(cmd.a, true);
                standalone_.noteOn(cmd.a, cmd.b);
                if (romReady)
                    dispatchHwNoteOnRt(true, 0u, cmd.a, cmd.b);
                break;
            case UiCmd::Type::NoteOff:
                updateHeldMask(cmd.a, false);
                standalone_.noteOff(cmd.a);
                if (romReady)
                    dispatchHwNoteOffRt(true, 0u, cmd.a, 0u);
                break;
            case UiCmd::Type::PolyAt:
                standalone_.polyAftertouch(cmd.a, cmd.b);
                if (romReady)
                    dispatchHwPolyAtRt(true, 0u, cmd.a, cmd.b);
                break;
            case UiCmd::Type::PitchBend:
                rtPitchBend14_ = cmd.v16;
                standalone_.setPitchBend(static_cast<float>(cmd.v16 - 8192) / 8192.0f);
                if (romReady) {
                    const uint8_t pw = static_cast<uint8_t>((cmd.v16 >> 6) & 0xFF);
                    for (auto& brd : boards_)
                        brd->setPitchWheel(pw);
                }
                break;
            case UiCmd::Type::ModWheel:
                rtModWheel7_ = cmd.a;
                standalone_.setModWheel(static_cast<float>(cmd.a) / 127.0f);
                if (romReady) {
                    const uint8_t mw = static_cast<uint8_t>(cmd.a << 1);
                    for (auto& brd : boards_)
                        brd->setModWheel(mw);
                }
                break;
            case UiCmd::Type::DataSlider:
                rtDataSlider7_ = cmd.a;
                if (romReady)
                    boards_[0]->setDataSlider(static_cast<uint8_t>(cmd.a << 1));
                break;
            case UiCmd::Type::Sustain:
                standalone_.setSustain(cmd.a != 0u);
                if (romReady) {
                    std::array<bool, kNumHwBoards> activeBefore{true, false, false};
                    for (size_t b = 1u; b < kNumHwBoards; ++b)
                        activeBefore[b] = boardNeedsStepRt(b);
                    setHwSustainRt(cmd.a != 0u, activeBefore);
                }
                break;
            case UiCmd::Type::Panic:
                standalone_.allSoundOff();
                analogUnison_.reset();
                if (romReady) {
                    std::array<bool, kNumHwBoards> activeBefore{true, false, false};
                    for (size_t b = 1u; b < kNumHwBoards; ++b)
                        activeBefore[b] = boardNeedsStepRt(b);
                    releaseHeldKeysRt(1);
                    for (size_t b = 0u; b < kNumHwBoards; ++b) {
                        if (!activeBefore[b])
                            continue;
                        for (int ch = 0; ch < 16; ++ch) {
                            boards_[b]->sendMidiByte(static_cast<uint8_t>(0xB0 | ch));
                            boards_[b]->sendMidiByte(120u);
                            boards_[b]->sendMidiByte(0u);
                        }
                    }
                }
                rtHeldLo_ = 0u;
                rtHeldHi_ = 0u;
                break;
            case UiCmd::Type::SelectProgram:
                rtCurrentProgram_ = std::min<int>(cmd.a, 119);
                rtCurrentSlot_ = rtCurrentProgram_ % 40;
                rtLastFwProgram_ = static_cast<uint8_t>(rtCurrentProgram_);
                rtLastEditBuf_ = cmd.raw;
                standalone_.setPatch(sq80::unpackPatch(cmd.raw.data()));
                if (romReady) {
                    const size_t slotOff = sq80::Sq80Board::kInternalPatchesAddr
                                         + static_cast<size_t>(rtCurrentSlot_) * sq80::kPatchSize;
                    bool hasDiff = true;
                    if (cmd.b != 2u) {
                        for (auto& brd : boards_) {
                            if (cmd.b != 0u) {
                                std::memcpy(brd->osRam().data() + slotOff, cmd.raw.data(), sq80::kPatchSize);
                            }
                            if (cmd.b == 0u && rtCurrentSlot_ < rtFactoryPatchCount_) {
                                std::memcpy(brd->osRam().data() + slotOff,
                                            rtFactoryPatches_[static_cast<size_t>(rtCurrentSlot_)].data(),
                                            sq80::kPatchSize);
                            }
                        }
                        hasDiff = std::memcmp(boards_[0]->osRam().data() + slotOff, cmd.raw.data(), sq80::kPatchSize) != 0;
                    }
                    // Sync $0D30 immediately (MIDI 0xC0 updates $00D1/VFD without always copying $0D30),
                    // and re-overlay locked edits if the 6809E overwrites $0D30 while applying 0xC0.
                    const uint8_t pcByte = static_cast<uint8_t>(cmd.b == 2u ? rtCurrentProgram_ : rtCurrentSlot_);
                    for (size_t b = 0u; b < kNumHwBoards; ++b) {
                        boards_[b]->writeEditBuffer(cmd.raw.data());
                        boards_[b]->sendMidiByte(0xC0u);
                        boards_[b]->sendMidiByte(pcByte);
                        if (b > 0u)
                            rtBoardWakeSamples_[b] = std::max(rtBoardWakeSamples_[b], static_cast<int>(sampleRate_ * 0.12));
                    }
                    rtPendingPcMask_ = hasDiff ? static_cast<uint8_t>((1u << kNumHwBoards) - 1u) : 0u;
                    if (hasDiff) {
                        rtPendingPcRaw_ = cmd.raw;
                        rtPendingPcCountdown_ = 16;
                    }
                }
                break;
            case UiCmd::Type::ApplyPatch:
                rtPendingPcMask_ = 0u;
                rtLastEditBuf_ = cmd.raw;
                standalone_.setPatch(sq80::unpackPatch(cmd.raw.data()));
                if (romReady)
                    syncEditBufferToBoardsRt(cmd.raw, rtCurrentProgram_ < 40);
                break;
        }
    }
}

void OpenAMSQ80Processor::processIncomingMidiRt(juce::MidiBufferIterator first, juce::MidiBufferIterator last,
                                                bool romReady) noexcept {
    const auto& rt = rtSettingsBuf_.read();
    for (auto it = first; it != last; ++it) {
        const auto msg = (*it).getMessage();
        const int ch = msg.getChannel();
        if (rt.midiChannelFilter > 0 && ch > 0 && ch != rt.midiChannelFilter)
            continue;
        rtMidiActivityHold_ = 6;

        const uint8_t midiCh = static_cast<uint8_t>((ch > 0 ? ch - 1 : 0) & 0x0F);

        if (msg.isSysEx()) {
            const uint8_t* raw = msg.getRawData();
            const int len = msg.getRawDataSize();
            if (romReady) {
                for (size_t b = 0u; b < kNumHwBoards; ++b) {
                    for (int i = 0; i < len; ++i)
                        boards_[b]->sendMidiByte(raw[i]);
                    if (b > 0u)
                        rtBoardWakeSamples_[b] = std::max(rtBoardWakeSamples_[b], static_cast<int>(sampleRate_ * 0.12));
                }
            }
            continue;
        }
        if (msg.isMidiClock() || msg.isMidiStart() || msg.isMidiStop() || msg.isMidiContinue()) {
            if (rt.midiClockForward && romReady)
                boards_[0]->sendMidiByte(msg.getRawData()[0]);
            continue;
        }
        if (msg.isNoteOn()) {
            const int note = suite::applyScaleLock(msg.getNoteNumber(), rt.scaleLockRoot,
                                                   static_cast<suite::ScaleLockType>(rt.scaleLockType));
            const int vel = suite::shapeVelocity127(msg.getVelocity(), rt.velocityCurve);
            updateHeldMask(note, true);
            standalone_.noteOn(note, vel);
            if (romReady)
                dispatchHwNoteOnRt(false, midiCh, static_cast<uint8_t>(note), static_cast<uint8_t>(vel));
            continue;
        }
        if (msg.isNoteOff()) {
            const int note = suite::applyScaleLock(msg.getNoteNumber(), rt.scaleLockRoot,
                                                   static_cast<suite::ScaleLockType>(rt.scaleLockType));
            updateHeldMask(note, false);
            standalone_.noteOff(note);
            if (romReady)
                dispatchHwNoteOffRt(false, midiCh, static_cast<uint8_t>(note), static_cast<uint8_t>(msg.getVelocity()));
            continue;
        }
        if (msg.isAftertouch()) {
            const int note = msg.getNoteNumber();
            const int p = suite::shapeVelocity127(msg.getAfterTouchValue(), rt.aftertouchCurve);
            standalone_.polyAftertouch(note, p);
            if (romReady)
                dispatchHwPolyAtRt(false, midiCh, static_cast<uint8_t>(note), static_cast<uint8_t>(p));
            continue;
        }
        if (msg.isChannelPressure()) {
            const int p = suite::shapeVelocity127(msg.getChannelPressureValue(), rt.aftertouchCurve);
            rtChannelAt7_ = p;
            rtLastChanAtCh_ = midiCh;
            standalone_.setChannelAftertouch(static_cast<float>(p) / 127.0f);
            if (romReady) {
                for (size_t b = 0u; b < kNumHwBoards; ++b) {
                    if (b > 0u && !boardNeedsStepRt(b))
                        continue;
                    boards_[b]->sendMidiByte(static_cast<uint8_t>(0xD0u | midiCh));
                    boards_[b]->sendMidiByte(static_cast<uint8_t>(p));
                    rtBoardLastChanAt_[b] = p;
                }
            }
            continue;
        }
        if (msg.isPitchWheel()) {
            rtPitchBend14_ = msg.getPitchWheelValue();
            rtLastPitchBendCh_ = midiCh;
            standalone_.setPitchBend(static_cast<float>(rtPitchBend14_ - 8192) / 8192.0f);
            if (romReady) {
                const uint8_t pw = static_cast<uint8_t>((rtPitchBend14_ >> 6) & 0xFF);
                for (size_t b = 0u; b < kNumHwBoards; ++b) {
                    boards_[b]->setPitchWheel(pw);
                    if (b > 0u && !boardNeedsStepRt(b))
                        continue;
                    boards_[b]->sendMidiByte(static_cast<uint8_t>(0xE0u | midiCh));
                    boards_[b]->sendMidiByte(static_cast<uint8_t>(rtPitchBend14_ & 0x7F));
                    boards_[b]->sendMidiByte(static_cast<uint8_t>((rtPitchBend14_ >> 7) & 0x7F));
                    rtBoardLastPitchBend_[b] = rtPitchBend14_;
                }
            }
            continue;
        }
        if (msg.isProgramChange()) {
            if (rt.ignoreProgramChange)
                continue;
            const int prog = msg.getProgramChangeNumber() % 40;
            rtPendingPcMask_ = 0u;
            rtCurrentSlot_ = prog;
            rtCurrentProgram_ = prog;
            pendingMidiPcSlot_.store(prog, std::memory_order_release);
            if (romReady) {
                const uint8_t* slotPtr = boards_[0]->osRam().data() + sq80::Sq80Board::kInternalPatchesAddr
                                       + static_cast<size_t>(prog) * sq80::kPatchSize;
                for (size_t b = 0u; b < kNumHwBoards; ++b) {
                    boards_[b]->writeEditBuffer(slotPtr);
                    boards_[b]->sendMidiByte(static_cast<uint8_t>(0xC0u | midiCh));
                    boards_[b]->sendMidiByte(static_cast<uint8_t>(prog));
                    if (b > 0u)
                        rtBoardWakeSamples_[b] = std::max(rtBoardWakeSamples_[b], static_cast<int>(sampleRate_ * 0.12));
                }
            }
            if (!romReady && rtFactoryPatchCount_ > 0) {
                rtLastEditBuf_ = rtFactoryPatches_[static_cast<size_t>(prog % rtFactoryPatchCount_)];
                standalone_.setPatch(sq80::unpackPatch(rtLastEditBuf_.data()));
                if (!boardPatchDirty_.load(std::memory_order_acquire)) {
                    rtBoardPatchCopy_ = rtLastEditBuf_;
                    boardPatchDirty_.store(true, std::memory_order_release);
                }
            }
            continue;
        }
        if (msg.isController()) {
            const int cc = msg.getControllerNumber();
            const int val = msg.getControllerValue();
            std::array<bool, kNumHwBoards> activeBefore{true, false, false};
            if (romReady) {
                for (size_t b = 1u; b < kNumHwBoards; ++b)
                    activeBefore[b] = boardNeedsStepRt(b);
            }
            const bool ccConsumed = (cc < 120) && midiCc_.applyCc(cc, val);
            if (ccConsumed)
                apvtsDirty_.store(true, std::memory_order_release);
            if (cc == 1) {
                rtModWheel7_ = val;
                rtLastModCh_ = midiCh;
                standalone_.setModWheel(static_cast<float>(val) / 127.0f);
                if (romReady) {
                    const uint8_t mw = static_cast<uint8_t>(val << 1);
                    for (auto& brd : boards_)
                        brd->setModWheel(mw);
                }
            }
            if (cc == 4) {
                if (romReady) {
                    const uint8_t ped = static_cast<uint8_t>(val << 1);
                    for (auto& brd : boards_)
                        brd->setPedal(ped);
                }
            }
            if (cc == 7) {
                rtMidiVol7_ = val;
                rtLastMidiVolCh_ = midiCh;
            }
            if (cc == 64 && !ccConsumed) {
                const bool down = rt.sustainInverted ? (val < 64) : (val >= 64);
                standalone_.setSustain(down);
                if (romReady)
                    setHwSustainRt(down, activeBefore);
            }
            if (cc == 121) {
                rtModWheel7_ = 0;
                rtPitchBend14_ = 8192;
                rtChannelAt7_ = 0;
                standalone_.setModWheel(0.0f);
                standalone_.setPitchBend(0.0f);
                if (romReady) {
                    for (auto& brd : boards_) {
                        brd->setModWheel(0u);
                        brd->setPitchWheel(0x80u);
                    }
                }
            }
            if (cc == 120 || cc == 123) {
                if (romReady)
                    releaseHeldKeysRt(ch);
                rtHeldLo_ = 0u;
                rtHeldHi_ = 0u;
                if (cc == 120) {
                    standalone_.allSoundOff();
                    analogUnison_.reset();
                    postFx_.reset();
                    limiter_.reset();
                }
                if (cc == 123)
                    standalone_.allNotesOff();
            }
            handleNrpnRt(cc, val, romReady);
            if (romReady) {
                for (size_t b = 0u; b < kNumHwBoards; ++b) {
                    if (b > 0u && !activeBefore[b])
                        continue;
                    boards_[b]->sendMidiByte(static_cast<uint8_t>(0xB0u | midiCh));
                    boards_[b]->sendMidiByte(static_cast<uint8_t>(cc));
                    boards_[b]->sendMidiByte(static_cast<uint8_t>(val));
                    if (cc == 1) rtBoardLastModWheel_[b] = val;
                    if (cc == 7) rtBoardLastMidiVol_[b] = val;
                    if (cc == 121) {
                        rtBoardLastModWheel_[b] = 0;
                        rtBoardLastPitchBend_[b] = 8192;
                        rtBoardLastChanAt_[b] = 0;
                    }
                }
            }
        }
    }
}

void OpenAMSQ80Processor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    buffer.clear();
    if (bypassReleased_)
        return;
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (!lock.owns_lock())
        return;
    deferredMidi_.clear();
    standalone_.setSustain(false);
    standalone_.allNotesOff();
    if (boards_[0] && boards_[0]->romLoaded()) {
        std::array<bool, kNumHwBoards> active{true, false, false};
        for (size_t b = 1u; b < kNumHwBoards; ++b)
            active[b] = boardNeedsStepRt(b);
        releaseHeldKeysRt(1);
        for (size_t b = 0u; b < kNumHwBoards; ++b) {
            if (!active[b])
                continue;
            for (uint8_t ch = 0; ch < 16; ++ch) {
                boards_[b]->sendMidiByte(static_cast<uint8_t>(0xB0u | ch));
                boards_[b]->sendMidiByte(64u);
                boards_[b]->sendMidiByte(0u);
                boards_[b]->sendMidiByte(static_cast<uint8_t>(0xB0u | ch));
                boards_[b]->sendMidiByte(123u);
                boards_[b]->sendMidiByte(0u);
            }
        }
    }
    bypassReleased_ = true;
}

void OpenAMSQ80Processor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    juce::ScopedNoDenormals noDenormals;
    bypassReleased_ = false;
    const int numSamples = buffer.getNumSamples();
    if (buffer.getNumChannels() < 2 || numSamples <= 0) {
        buffer.clear();
        midiMessages.clear();
        return;
    }

    // On a lock miss, spin briefly and defer events if still contended so a note-off is never lost.
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    int retry = 0;
    while (!lock.owns_lock() && retry < 8) {
        int spin = 0;
        while (spin < 64) {
#if defined(_M_X64) || defined(_M_IX86) || defined(__i386__) || defined(__x86_64__)
            _mm_pause();
#elif defined(__aarch64__)
            __asm__ __volatile__("yield" ::: "memory");
#endif
            ++spin;
        }
        (void)lock.try_lock();
        ++retry;
    }
    if (!lock.owns_lock()) {
        buffer.clear();
        for (const auto metadata : midiMessages)
            deferredMidi_.addEvent(metadata.data, metadata.numBytes, 0);
        midiMessages.clear();
        return;
    }
    if (!deferredMidi_.isEmpty()) {
        deferredMidi_.addEvents(midiMessages, 0, -1, 0);
        midiMessages.swapWith(deferredMidi_);
        deferredMidi_.clear();
    }

    const bool romReady = romLoaded_.load(std::memory_order_acquire) && boards_[0]->romLoaded();
    const auto& rt = rtSettingsBuf_.read();
    for (auto& eng : hwEngines_) {
        eng.setAuthenticDac(rt.authenticDac);
        eng.setTurboMidi(rt.turboMidi);
    }

    const float vol = (masterVolRaw_ != nullptr) ? std::clamp(midiCc_.valueFor(masterVolRaw_), 0.0f, 1.0f) : 0.80f;
    const float linGain = vol * vol * 1.45f;
    for (auto& eng : hwEngines_)
        eng.setMasterGain(linGain);
    standalone_.setMasterGain(linGain);

    const int ds = pendingDataSlider_.exchange(-1, std::memory_order_acq_rel);
    if (ds >= 0) {
        rtDataSlider7_ = std::clamp(ds, 0, 127);
        rtLastDataSliderCc7_ = rtDataSlider7_;
        if (romReady)
            boards_[0]->setDataSlider(static_cast<uint8_t>(rtDataSlider7_ << 1));
    } else if (dataSliderRaw_ != nullptr) {
        const int dsEff = std::clamp(static_cast<int>(std::lround(midiCc_.valueFor(dataSliderRaw_))), 0, 127);
        if (rtLastDataSliderCc7_ >= 0 && dsEff != rtLastDataSliderCc7_) {
            rtDataSlider7_ = dsEff;
            if (romReady)
                boards_[0]->setDataSlider(static_cast<uint8_t>(rtDataSlider7_ << 1));
        }
        rtLastDataSliderCc7_ = dsEff;
    }

    drainUiCommandsRt(romReady);

    float* outL = buffer.getWritePointer(0);
    float* outR = buffer.getWritePointer(1);
    int rendered = 0;
    std::array<bool, kNumHwBoards> boardStepped{true, false, false};
    // Render up to each event, so MIDI timing does not change with the host block size.
    auto renderUpTo = [&](int end) {
        const auto curCcRev = midiCc_.revision();
        const bool ccChanged = (curCcRev != rtLastCcRev_);
        if (ccChanged)
            rtLastCcRev_ = curCcRev;
        if (apvtsDirty_.exchange(false, std::memory_order_acq_rel) || ccChanged) {
            auto p = sq80::unpackPatch(rtLastEditBuf_.data());
            for (size_t i = 0u; i < specs_.size(); ++i)
                specs_[i].set(p, static_cast<int>(std::lround(midiCc_.valueFor(rawParams_[i]))));
            rtLastEditBuf_ = sq80::packPatch(p);
            standalone_.setPatch(p);
            if (romReady)
                syncEditBufferToBoardsRt(rtLastEditBuf_, rtCurrentProgram_ < 40);
            if (masterVolRaw_ != nullptr) {
                const float effVol = std::clamp(midiCc_.valueFor(masterVolRaw_), 0.0f, 1.0f);
                const float effGain = effVol * effVol * 1.45f;
                for (auto& eng : hwEngines_)
                    eng.setMasterGain(effGain);
                standalone_.setMasterGain(effGain);
            }
            if (dataSliderRaw_ != nullptr) {
                const int dsEff = std::clamp(static_cast<int>(std::lround(midiCc_.valueFor(dataSliderRaw_))), 0, 127);
                if (dsEff != rtLastDataSliderCc7_) {
                    rtDataSlider7_ = dsEff;
                    rtLastDataSliderCc7_ = dsEff;
                    if (romReady)
                        boards_[0]->setDataSlider(static_cast<uint8_t>(rtDataSlider7_ << 1));
                }
            }
        }
        if (end <= rendered)
            return;
        if (romReady) {
            const int slice = end - rendered;
            hwEngines_[0].renderBlock(*boards_[0], outL + rendered, outR + rendered, slice);
            for (size_t b = 1u; b < kNumHwBoards; ++b) {
                if (boards_[b]->duart().rxAQueued() > 0u || boards_[b]->duart().rxBQueued() > 0u)
                    rtBoardWakeSamples_[b] = std::max(rtBoardWakeSamples_[b], static_cast<int>(sampleRate_ * 0.05));
                if (!boardNeedsStepRt(b))
                    continue;
                boardStepped[b] = true;
                int pos = 0;
                while (pos < slice) {
                    constexpr int kMixChunk = 256;
                    float tmpL[kMixChunk];
                    float tmpR[kMixChunk];
                    const int chunk = std::min(kMixChunk, slice - pos);
                    hwEngines_[b].renderBlock(*boards_[b], tmpL, tmpR, chunk);
                    for (int j = 0; j < chunk; ++j) {
                        outL[rendered + pos + j] += tmpL[j];
                        outR[rendered + pos + j] += tmpR[j];
                    }
                    pos += chunk;
                }
                rtBoardWakeSamples_[b] = std::max(0, rtBoardWakeSamples_[b] - slice);
            }
            for (int j = 0; j < slice; ++j) {
                if (((rendered + j) & 1) == 0) {
                    rtHwScopeRing_[static_cast<size_t>(rtHwScopePos_)] = 0.5f * (outL[rendered + j] + outR[rendered + j]);
                    rtHwScopePos_ = (rtHwScopePos_ + 1) & (sq80::Sq80Engine::kScopeSize - 1);
                }
            }
        }
        if (!romReady)
            standalone_.renderBlock(outL + rendered, outR + rendered, end - rendered);
        rendered = end;
    };
    for (auto it = midiMessages.cbegin(); it != midiMessages.cend(); ++it) {
        renderUpTo(std::clamp((*it).samplePosition, rendered, numSamples));
        processIncomingMidiRt(it, std::next(it), romReady);
    }
    renderUpTo(numSamples);
    if (romReady) {
        for (size_t b = 1u; b < kNumHwBoards; ++b) {
            if (!boardStepped[b])
                hwEngines_[b].decayMeters();
        }
    }
    midiMessages.clear();

    analogUnison_.process(outL, outR, numSamples, unisonRefs_.readWithCc(midiCc_));

    if (rt.postFx.enabled) {
        double bpm = 120.0;
        if (auto* ph = getPlayHead()) {
            if (auto pos = ph->getPosition())
                bpm = pos->getBpm().orFallback(120.0);
        }
        postFx_.process(outL, outR, numSamples, rt.postFx, bpm);
    }

    limiter_.setMode(suite::SafetyLimiter::effectiveMode(rt.limiterMode, rt.zeroLatencyMode));
    limiter_.setMasterVolumeDb(rt.masterVolumeDb);
    limiter_.setCeilingDb(rt.limiterCeilingDb);
    limiter_.process(outL, outR, numSamples);

    auto& bridge = suite::StandaloneAudioBridge::instance();
    bridge.mixMetronomeIfEnabled(outL, outR, numSamples, sampleRate_);
    const float* tapPtrs[2] = {outL, outR};
    bridge.tapAudioBlock(tapPtrs, 2, numSamples);

    if (romReady) {
        uint8_t b = 0u;
        while (boards_[0]->popMidiOut(b)) {
            midiOutFramer_.pushByte(b, 0, [&midiMessages](const uint8_t* d, int n, int pos) {
                midiMessages.addEvent(d, n, pos);
            });
        }
        // Follow faceplate program changes, so that deck edits go to the program that plays.
        const uint8_t fwProgram = boards_[0]->osRam()[sq80::Sq80Board::kCurrentProgramAddr];
        if (fwProgram != rtLastFwProgram_) {
            rtLastFwProgram_ = fwProgram;
            if (fwProgram < 120u && static_cast<int>(fwProgram) != rtCurrentProgram_) {
                rtPendingPcMask_ = 0u;
                rtCurrentProgram_ = static_cast<int>(fwProgram);
                rtCurrentSlot_ = rtCurrentProgram_ % 40;
                pendingMidiPcSlot_.store(rtCurrentProgram_, std::memory_order_release);
                const uint8_t* srcPatch = nullptr;
                if (fwProgram < 40u) {
                    srcPatch = boards_[0]->osRam().data() + sq80::Sq80Board::kInternalPatchesAddr
                             + static_cast<size_t>(fwProgram) * sq80::kPatchSize;
                }
                if (fwProgram >= 40u) {
                    const size_t cartOff = static_cast<size_t>(fwProgram - 40u) * sq80::kPatchSize;
                    if (cartOff + sq80::kPatchSize <= boards_[0]->cartRom().size())
                        srcPatch = boards_[0]->cartRom().data() + cartOff;
                }
                if (srcPatch != nullptr) {
                    for (auto& brd : boards_)
                        brd->writeEditBuffer(srcPatch);
                }
                for (size_t bi = 1u; bi < kNumHwBoards; ++bi)
                    boards_[bi]->osRam()[sq80::Sq80Board::kCurrentProgramAddr] = fwProgram;
            }
        }
        sq80::RawPatch curEdit{};
        boards_[0]->readEditBuffer(curEdit.data());
        if (rtPendingPcMask_ != 0u) {
            const bool timedOut = (--rtPendingPcCountdown_ <= 0);
            for (size_t bi = 0u; bi < kNumHwBoards; ++bi) {
                const uint8_t bit = static_cast<uint8_t>(1u << bi);
                if ((rtPendingPcMask_ & bit) == 0u)
                    continue;
                sq80::RawPatch bEdit{};
                boards_[bi]->readEditBuffer(bEdit.data());
                if (bEdit != rtPendingPcRaw_ || timedOut) {
                    rtPendingPcMask_ = static_cast<uint8_t>(rtPendingPcMask_ & ~bit);
                    boards_[bi]->writeEditBuffer(rtPendingPcRaw_.data());
                    if (bi == 0u)
                        curEdit = rtPendingPcRaw_;
                }
            }
        }
        if (curEdit != rtLastEditBuf_) {
            rtLastEditBuf_ = curEdit;
            standalone_.setPatch(sq80::unpackPatch(curEdit.data()));
            syncEditBufferToBoardsRt(curEdit, rtCurrentProgram_ < 40, 1u);
            if (!boardPatchDirty_.load(std::memory_order_acquire)) {
                rtBoardPatchCopy_ = curEdit;
                boardPatchDirty_.store(true, std::memory_order_release);
            }
        }
    }

    if (rtMidiActivityHold_ > 0)
        --rtMidiActivityHold_;
    publishSnapshot(romReady);
}

void OpenAMSQ80Processor::fillWavePreviews(UiSnapshot& snap, const sq80::Sq80Patch& p, bool romReady) const noexcept {
    for (size_t oi = 0u; oi < 3u; ++oi) {
        const int wi = std::clamp<int>(p.osc[oi].wave, 0, sq80::kNumWaves - 1);
        standalone_.copyWavePreview(wi, snap.oscWavePreview[oi].data());
        if (!romReady)
            continue;
        // Sample the actual wave-ROM entry for mid-octave (column 4) via b1:$7000 / $74B0.
        const auto& low = boards_[0]->romSet().osLow;
        const auto& wrom = boards_[0]->romSet().waveRom;
        const uint8_t descIdx = low[0x1000u + static_cast<size_t>(wi) * 16u + 4u];
        const size_t dOff = 0x14B0u + static_cast<size_t>(descIdx) * 4u;
        if (dOff + 2u >= low.size())
            continue;
        const uint8_t ptr = low[dOff];
        const uint8_t wr = low[dOff + 1u];
        const uint32_t bank = ((wr >> 7) << 1) | ((wr >> 6) & 1u);
        const uint32_t wts = (wr >> 3) & 7u;
        const uint32_t tblLen = 256u << wts;
        const uint32_t base = (bank << 16) | ((uint32_t(ptr) << 8) & ~(tblLen - 1u));
        const uint32_t span = std::min<uint32_t>(tblLen, 1024u);
        for (int i = 0; i < 128; ++i) {
            const uint32_t off = (static_cast<uint32_t>(i) * span) / 128u;
            const uint8_t raw = wrom[(base + off) & (sq80::Es5503Doc::kWaveRomSize - 1u)];
            snap.oscWavePreview[oi][static_cast<size_t>(i)] = (raw == 0u) ? 0.0f : ((float(raw) - 128.0f) * (1.0f / 128.0f));
        }
    }
}

void OpenAMSQ80Processor::refreshFallbackVfdLocked() {
    rtFallbackChars_.fill(' ');
    rtFallbackUnder_.fill(false);
    const auto* bank = findBank(currentBankId_);
    const int page = currentPatchIdx_ / 10;
    const char* pfx = "INT";
    if (currentBankId_ == "sq80_cart_a")
        pfx = "CA ";
    if (currentBankId_ == "sq80_cart_b")
        pfx = "CB ";
    char hdr[6];
    std::snprintf(hdr, sizeof(hdr), " %s%d", pfx, page + 1);
    std::memcpy(rtFallbackChars_.data(), hdr, 5u);
    static constexpr int kSlotPos[10] = {6, 13, 20, 27, 34, 46, 53, 60, 67, 74};
    for (int i = 0; i < 10; ++i) {
        const int pi = page * 10 + i;
        if (bank == nullptr || pi >= static_cast<int>(bank->patches.size()))
            continue;
        for (int c = 0; c < 6; ++c) {
            const uint8_t ch = bank->patches[static_cast<size_t>(pi)][static_cast<size_t>(c)];
            rtFallbackChars_[static_cast<size_t>(kSlotPos[i] + c)] = (ch >= 0x20u && ch < 0x7Fu) ? static_cast<char>(ch) : ' ';
            rtFallbackUnder_[static_cast<size_t>(kSlotPos[i] + c)] = (pi == currentPatchIdx_);
        }
    }
    ++rtFallbackRev_;
}

void OpenAMSQ80Processor::syncFallbackVfd(UiSnapshot& snap) const noexcept {
    snap.vfdChars = rtFallbackChars_;
    snap.vfdUnderline = rtFallbackUnder_;
    snap.vfdCursorVisible = false;
    snap.vfdCursorBlink = false;
    snap.vfdRevision = rtFallbackRev_;
}

void OpenAMSQ80Processor::publishSnapshot(bool romReady) noexcept {
    auto& s = snapshotBuf_.writeSlot();
    s.romLoaded = romReady;
    s.authenticDac = hwEngines_[0].authenticDac();
    s.deckExpanded = deckExpanded_.load(std::memory_order_relaxed);
    s.keybedVisible = keybedVisible_.load(std::memory_order_relaxed);
    s.cartALoaded = cartALoaded_.load(std::memory_order_relaxed);
    s.cartBLoaded = cartBLoaded_.load(std::memory_order_relaxed);
    s.midiActivity = (rtMidiActivityHold_ > 0);
    s.heldNotesLo = rtHeldLo_;
    s.heldNotesHi = rtHeldHi_;
    s.pitchBend14 = rtPitchBend14_;
    s.modWheel7 = rtModWheel7_;
    s.dataSlider7 = rtDataSlider7_;
    s.masterVol01 = (masterVolRaw_ != nullptr) ? std::clamp(midiCc_.valueFor(masterVolRaw_), 0.0f, 1.0f) : 0.80f;
    s.currentPatchIdx = rtCurrentSlot_;

    if (romReady) {
        s.vfdChars = boards_[0]->kpc().chars();
        s.vfdUnderline = boards_[0]->kpc().underline();
        s.vfdCursorPos = boards_[0]->kpc().cursorPos();
        s.vfdCursorVisible = boards_[0]->kpc().cursorVisible();
        s.vfdCursorBlink = boards_[0]->kpc().cursorBlink();
        s.vfdRevision = boards_[0]->kpc().revision();
        for (size_t v = 0u; v < s.voiceLevels.size(); ++v) {
            float lvl = hwEngines_[0].voiceLevels()[v];
            for (size_t bi = 1u; bi < kNumHwBoards; ++bi)
                lvl = std::max(lvl, hwEngines_[bi].voiceLevels()[v]);
            s.voiceLevels[v] = lvl;
        }
        s.peakL = limiter_.peakL();
        s.peakR = limiter_.peakR();
        for (int i = 0; i < sq80::Sq80Engine::kScopeSize; ++i)
            s.scope[static_cast<size_t>(i)] = rtHwScopeRing_[static_cast<size_t>((rtHwScopePos_ + i) & (sq80::Sq80Engine::kScopeSize - 1))];
    }
    if (!romReady) {
        const auto& lv = standalone_.voiceLevels();
        for (size_t v = 0u; v < s.voiceLevels.size(); ++v) {
            float lvl = 0.0f;
            for (size_t i = v; i < lv.size(); i += s.voiceLevels.size())
                lvl = std::max(lvl, lv[i]);
            s.voiceLevels[v] = lvl;
        }
        s.peakL = limiter_.peakL();
        s.peakR = limiter_.peakR();
        standalone_.copyScope(s.scope.data());
        syncFallbackVfd(s);
    }

    const sq80::RawPatch& activeRaw = rtLastEditBuf_;
    s.patch = sq80::unpackPatch(activeRaw.data());
    std::memcpy(s.patchName, s.patch.name, 7u);
    fillWavePreviews(s, s.patch, romReady);
    if (romReady)
        copyCString(s.romVersion, sizeof(s.romVersion),
                    boards_[0]->romSet().firmwareRevision.empty() ? "SQ-80 OS" : boards_[0]->romSet().firmwareRevision);
    if (!romReady)
        copyCString(s.romVersion, sizeof(s.romVersion), "NO ROM - SYNTH MODE");
    snapshotBuf_.publish();
}

void OpenAMSQ80Processor::setShowcaseState(const sq80::Sq80Patch& p, uint64_t heldLo, uint64_t heldHi,
                                           int bend14, int mod7, bool freezeScope) {
    std::lock_guard<std::mutex> lk(boardMutex_);
    const bool romReady = romLoaded_.load(std::memory_order_acquire);
    auto& s = snapshotBuf_.writeSlot();
    s = snapshotBuf_.read();
    s.patch = p;
    s.heldNotesLo = heldLo;
    s.heldNotesHi = heldHi;
    s.pitchBend14 = bend14;
    s.modWheel7 = mod7;
    s.deckExpanded = deckExpanded_.load(std::memory_order_relaxed);
    s.keybedVisible = keybedVisible_.load(std::memory_order_relaxed);
    s.midiActivity = (heldLo != 0u || heldHi != 0u);
    for (int v = 0; v < 8; ++v)
        s.voiceLevels[static_cast<size_t>(v)] = (v < 4 && (heldLo != 0u || heldHi != 0u)) ? (0.85f - 0.14f * float(v)) : 0.0f;
    s.peakL = (heldLo != 0u || heldHi != 0u) ? 0.72f : 0.0f;
    s.peakR = (heldLo != 0u || heldHi != 0u) ? 0.66f : 0.0f;
    if (freezeScope) {
        for (int i = 0; i < 256; ++i) {
            const float t = static_cast<float>(i) / 256.0f * 6.2831853f * 3.0f;
            s.scope[static_cast<size_t>(i)] = (heldLo != 0u || heldHi != 0u)
                ? (0.58f * std::sin(t) + 0.24f * std::sin(t * 2.0f + 0.5f) + 0.12f * std::sin(t * 3.0f))
                : 0.0f;
        }
    }
    fillWavePreviews(s, p, romReady);
    snapshotBuf_.publish();
}

void OpenAMSQ80Processor::setDeckExpanded(bool expanded) noexcept {
    deckExpanded_.store(expanded, std::memory_order_release);
}

void OpenAMSQ80Processor::setKeybedVisible(bool visible) noexcept {
    keybedVisible_.store(visible, std::memory_order_release);
    settings_.keyboardVisible = visible;
}

void OpenAMSQ80Processor::pushRtSettings() noexcept {
    rtSettingsBuf_.publish(settings_.rt);
}

void OpenAMSQ80Processor::updateReportedLatency() {
    const auto eff = suite::SafetyLimiter::effectiveMode(settings_.rt.limiterMode, settings_.rt.zeroLatencyMode);
    setLatencySamples(suite::SafetyLimiter::latencyForMode(eff));
}

void OpenAMSQ80Processor::applyExtendedSettings(const suite::ExtendedSettings& s) {
    settings_ = s;
    settings_.useClassicBender = false;
    pushRtSettings();
    updateReportedLatency();
    if (lastSession_ != nullptr)
        lastSession_->markDirty();
}

void OpenAMSQ80Processor::saveDefaultSettings() {
    settings_.saveDefaults("OpenAM-SQ80", settingsFile());
}

sq80::RawPatch OpenAMSQ80Processor::packCurrentApvtsRaw() const {
    auto p = sq80::unpackPatch(currentRawPatch_.data());
    for (size_t i = 0u; i < specs_.size(); ++i)
        specs_[i].set(p, static_cast<int>(std::lround(rawParams_[i]->load(std::memory_order_relaxed))));
    return sq80::packPatch(p);
}

juce::MemoryBlock OpenAMSQ80Processor::capturePatchBlock() const {
    const auto raw = packCurrentApvtsRaw();
    return juce::MemoryBlock(raw.data(), sq80::kPatchSize);
}

void OpenAMSQ80Processor::applyPatchBlock(const juce::MemoryBlock& mb) {
    if (mb.getSize() != sq80::kPatchSize)
        return;
    std::memcpy(currentRawPatch_.data(), mb.getData(), sq80::kPatchSize);
    const auto p = sq80::unpackPatch(currentRawPatch_.data());
    syncApvtsFromPatch(p);
    queuePatchToAudio(p, false);
}

void OpenAMSQ80Processor::selectAbSlot(int slot) {
    abSlots_.selectSlot(slot, [this]() { return capturePatchBlock(); },
                        [this](const juce::MemoryBlock& mb) { applyPatchBlock(mb); });
}

void OpenAMSQ80Processor::copyAbSlot() {
    abSlots_.copyActiveToOther([this]() { return capturePatchBlock(); });
}

void OpenAMSQ80Processor::pushUndoSnapshot(const juce::String& tag) {
    undo_.pushSnapshot(capturePatchBlock(), tag);
}

void OpenAMSQ80Processor::undoEdit() {
    juce::MemoryBlock prev;
    if (undo_.undo(prev))
        applyPatchBlock(prev);
}

void OpenAMSQ80Processor::redoEdit() {
    juce::MemoryBlock next;
    if (undo_.redo(next))
        applyPatchBlock(next);
}

int OpenAMSQ80Processor::getNumPrograms() {
    const auto* b = findBank(currentBankId_);
    return (b != nullptr && !b->patches.empty()) ? static_cast<int>(b->patches.size()) : 1;
}

int OpenAMSQ80Processor::getCurrentProgram() { return currentPatchIdx_; }
void OpenAMSQ80Processor::setCurrentProgram(int index) { selectBankPatch(currentBankId_, index); }

const juce::String OpenAMSQ80Processor::getProgramName(int index) {
    const auto* b = findBank(currentBankId_);
    if (b == nullptr || index < 0 || index >= static_cast<int>(b->patches.size()))
        return "INIT";
    return juce::String(sq80::patchName(b->patches[static_cast<size_t>(index)].data())).trim();
}

void OpenAMSQ80Processor::changeProgramName(int, const juce::String&) {}

void OpenAMSQ80Processor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = apvts_.copyState();
    midiCc_.writeState(state);
    auto xml = state.createXml();
    if (xml == nullptr)
        return;

    xml->setAttribute("stateVersion", 2);
    xml->setAttribute("currentBankId", currentBankId_);
    xml->setAttribute("currentPatchIdx", currentPatchIdx_);
    xml->setAttribute("deckExpanded", isDeckExpanded());
    xml->setAttribute("keybedVisible", isKeybedVisible());
    {
        std::lock_guard<std::mutex> lk(metaMutex_);
        xml->setAttribute("savedRomPath", savedRomPath_);
    }

    xml->deleteAllChildElementsWithTagName("OpenAMExtendedSettings");
    xml->deleteAllChildElementsWithTagName("OpenAMAbCompare");
    if (auto extXml = settings_.toXml())
        xml->addChildElement(extXml.release());
    if (auto abXml = abSlots_.toXml())
        xml->addChildElement(abXml.release());

    const auto packedRaw = packCurrentApvtsRaw();
    juce::MemoryBlock rawMb(packedRaw.data(), sq80::kPatchSize);
    xml->setAttribute("currentPatchB64", rawMb.toBase64Encoding());

    if (!cartARaw_.empty()) {
        juce::MemoryBlock mb(cartARaw_.data(), cartARaw_.size());
        xml->setAttribute("cartAB64", mb.toBase64Encoding());
    }
    if (!cartBRaw_.empty()) {
        juce::MemoryBlock mb(cartBRaw_.data(), cartBRaw_.size());
        xml->setAttribute("cartBB64", mb.toBase64Encoding());
    }

    std::array<uint8_t, sq80::Sq80Board::kOsRamSize> osSnap{};
    bool hasOsSnap = false;
    {
        std::lock_guard<std::mutex> lk(boardMutex_);
        if (boards_[0]->romLoaded()) {
            osSnap = boards_[0]->osRam();
            hasOsSnap = true;
        }
    }
    if (hasOsSnap) {
        juce::MemoryBlock osMb(osSnap.data(), osSnap.size());
        xml->setAttribute("osramB64", osMb.toBase64Encoding());
    }
    copyXmlToBinary(*xml, destData);
}

void OpenAMSQ80Processor::setStateInformation(const void* data, int sizeInBytes) {
    if (lastSession_ != nullptr && lastSession_->shouldIgnoreIncomingState())
        return;
    std::optional<suite::LastSessionState::ScopedSuppression> suppress;
    if (lastSession_ != nullptr)
        suppress.emplace(lastSession_->suppressMarkingDirty());

    auto xml = getXmlFromBinary(data, sizeInBytes);
    if (xml == nullptr)
        return;

    const int stateVersion = xml->getIntAttribute("stateVersion", 1);
    suppressParamListener_.store(true, std::memory_order_release);
    if (xml->hasTagName(apvts_.state.getType())) {
        auto tree = juce::ValueTree::fromXml(*xml);
        tree.removeChild(tree.getChildWithName("OpenAMExtendedSettings"), nullptr);
        tree.removeChild(tree.getChildWithName("OpenAMAbCompare"), nullptr);
        if (stateVersion < 2) {
            auto isEnv4Lvl = [](const juce::String& id) {
                return id == "env4_l1" || id == "env4_l2" || id == "env4_l3";
            };
            int ci = 0;
            while (ci < tree.getNumChildren()) {
                auto ch = tree.getChild(ci);
                if (ch.hasType("PARAM") && isEnv4Lvl(ch.getProperty("id").toString()) && ch.hasProperty("value")) {
                    const double v = std::clamp(static_cast<double>(ch.getProperty("value")), 0.0, 63.0);
                    ch.setProperty("value", v, nullptr);
                }
                ++ci;
            }
            auto mappings = tree.getChildWithName("MidiCcMappings");
            int mi = 0;
            while (mappings.isValid() && mi < mappings.getNumChildren()) {
                auto m = mappings.getChild(mi);
                if (m.hasType("Mapping") && isEnv4Lvl(m.getProperty("id").toString())) {
                    const double mn = std::clamp(static_cast<double>(m.getProperty("min", 0.0)), 0.0, 1.0);
                    const double mx = std::clamp(static_cast<double>(m.getProperty("max", 1.0)), 0.0, 1.0);
                    m.setProperty("min", 0.5 + 0.5 * mn, nullptr);
                    m.setProperty("max", 0.5 + 0.5 * mx, nullptr);
                }
                ++mi;
            }
        }
        apvts_.replaceState(tree);
        suite::resetMissingUnisonParams(apvts_, xml.get());
        // replaceState keeps a raw host value, such as 0.6, in a bool parameter.
        for (auto* p : getParameters())
            if (auto* b = dynamic_cast<juce::AudioParameterBool*>(p)) p->setValue(b->get() ? 1.0f : 0.0f);
        midiCc_.restoreState(tree);
    }
    suppressParamListener_.store(false, std::memory_order_release);

    if (auto* extXml = xml->getChildByName("OpenAMExtendedSettings")) {
        settings_.fromXml(extXml);
        settings_.useClassicBender = false;
        pushRtSettings();
        updateReportedLatency();
    }
    if (auto* abXml = xml->getChildByName("OpenAMAbCompare"))
        abSlots_.fromXml(abXml);

    deckExpanded_.store(xml->getBoolAttribute("deckExpanded", false), std::memory_order_release);
    keybedVisible_.store(xml->getBoolAttribute("keybedVisible", true), std::memory_order_release);
    currentBankId_ = xml->getStringAttribute("currentBankId", "sq80_factory");
    currentPatchIdx_ = xml->getIntAttribute("currentPatchIdx", 0);

    const auto savedPath = xml->getStringAttribute("savedRomPath");
    if (savedPath.isNotEmpty()) {
        std::lock_guard<std::mutex> lk(metaMutex_);
        savedRomPath_ = savedPath;
    }

    const auto patchB64 = xml->getStringAttribute("currentPatchB64");
    if (patchB64.isNotEmpty()) {
        juce::MemoryBlock mb;
        if (mb.fromBase64Encoding(patchB64) && mb.getSize() == sq80::kPatchSize)
            std::memcpy(currentRawPatch_.data(), mb.getData(), sq80::kPatchSize);
    }
    currentRawPatch_ = packCurrentApvtsRaw();
    queuePatchToAudio(sq80::unpackPatch(currentRawPatch_.data()), false);

    const auto cartAB64 = xml->getStringAttribute("cartAB64");
    if (cartAB64.isNotEmpty()) {
        juce::MemoryBlock mb;
        if (mb.fromBase64Encoding(cartAB64) && mb.getSize() > 0u) {
            const auto* d = static_cast<const uint8_t*>(mb.getData());
            cartARaw_.assign(d, d + mb.getSize());
            cartALoaded_.store(true, std::memory_order_release);
            ensureCartBankFromRaw("sq80_cart_a", "CART A: Restored", cartARaw_);
        }
    }
    const auto cartBB64 = xml->getStringAttribute("cartBB64");
    if (cartBB64.isNotEmpty()) {
        juce::MemoryBlock mb;
        if (mb.fromBase64Encoding(cartBB64) && mb.getSize() > 0u) {
            const auto* d = static_cast<const uint8_t*>(mb.getData());
            cartBRaw_.assign(d, d + mb.getSize());
            cartBLoaded_.store(true, std::memory_order_release);
            ensureCartBankFromRaw("sq80_cart_b", "CART B: Restored", cartBRaw_);
        }
    }
    if (!cartARaw_.empty() || !cartBRaw_.empty())
        rebuildPatchManager();
    if (currentBankId_ != "sq80_cart_a" && currentBankId_ != "sq80_cart_b")
        lastInternalBankId_ = currentBankId_;

    {
        std::lock_guard<std::mutex> lk(boardMutex_);
        const auto osB64 = xml->getStringAttribute("osramB64");
        bool restoredOsRam = false;
        if (osB64.isNotEmpty() && boards_[0]->romLoaded()) {
            juce::MemoryBlock mb;
            if (mb.fromBase64Encoding(osB64) && mb.getSize() == sq80::Sq80Board::kOsRamSize) {
                std::memcpy(boards_[0]->osRam().data(), mb.getData(), sq80::Sq80Board::kOsRamSize);
                for (size_t bi = 1u; bi < kNumHwBoards; ++bi) {
                    std::memcpy(boards_[bi]->osRam().data(), mb.getData(), sq80::Sq80Board::kOsRamSize);
                    boards_[bi]->reset(true);
                    boards_[bi]->bootUntilReady(5000);
                    boards_[bi]->setSysexEnabled(true);
                }
                restoredOsRam = true;
            }
        }
        if (const auto* activeBank = findBank((currentBankId_ == "sq80_cart_a" || currentBankId_ == "sq80_cart_b")
                                                  ? lastInternalBankId_
                                                  : currentBankId_);
            activeBank != nullptr && activeBank->patches.size() == sq80::kBankPatchCount) {
            seedInternalBankLocked(*activeBank, !restoredOsRam && boards_[0]->romLoaded());
        }
        syncBoardCartridgeLocked();
        resetHwRoutingStateRt();
        rtCurrentSlot_ = std::max(0, currentPatchIdx_) % 40;
        rtCurrentProgram_ = (currentBankId_ == "sq80_cart_a") ? (40 + rtCurrentSlot_)
                          : (currentBankId_ == "sq80_cart_b" ? (80 + rtCurrentSlot_) : rtCurrentSlot_);
        rtLastEditBuf_ = currentRawPatch_;
        standalone_.setPatch(sq80::unpackPatch(currentRawPatch_.data()));
        refreshFallbackVfdLocked();
        publishSnapshot(romLoaded_.load(std::memory_order_acquire));
    }
    suppress.reset();
    if (lastSession_ != nullptr)
        lastSession_->onExternalStateRestored();
}

suite::HardwareRomInfo OpenAMSQ80Processor::buildHardwareRomInfo(
    std::function<void()> onBrowse,
    std::function<void()> onBackup,
    std::function<void()> onRestore) const {
    suite::HardwareRomInfo info;
    info.isHardwareEmulator = true;
    info.expectedFiles = "sq80rom.low, sq80rom.hig, 2202..2205.bin (or zip / voice rom 020)";
    {
        std::lock_guard<std::mutex> lk(metaMutex_);
        info.loadedPath = savedRomPath_;
        info.firmwareRevision = romVersionStr_;
        info.crc32Hex = romCrcStr_;
        info.sha256 = romShaStr_;
        info.dspTelemetry = romWarningStr_.isNotEmpty()
            ? romWarningStr_
            : juce::String(romLoaded_.load() ? "24-voice: 3x (6809E 2 MHz / ES5503 / 8x CEM3379)"
                                             : "Standalone 24-voice 75-wave synth fallback");
    }
    info.onBrowseRom = std::move(onBrowse);
    info.onBackupNvram = std::move(onBackup);
    info.onRestoreNvram = std::move(onRestore);
    return info;
}

juce::String OpenAMSQ80Processor::lastRomPath() const {
    std::lock_guard<std::mutex> lk(metaMutex_);
    return savedRomPath_;
}

juce::String OpenAMSQ80Processor::currentBankId() const { return currentBankId_; }

std::vector<std::pair<juce::String, juce::String>> OpenAMSQ80Processor::bankList() const {
    std::vector<std::pair<juce::String, juce::String>> out;
    out.reserve(banks_.size());
    for (const auto& b : banks_)
        out.emplace_back(b.id, b.name);
    return out;
}

const OpenAMSQ80Processor::StoredBank* OpenAMSQ80Processor::findBank(const juce::String& id) const noexcept {
    for (const auto& b : banks_) {
        if (b.id == id)
            return &b;
    }
    return nullptr;
}

OpenAMSQ80Processor::StoredBank* OpenAMSQ80Processor::findBankMut(const juce::String& id) noexcept {
    for (auto& b : banks_) {
        if (b.id == id)
            return &b;
    }
    return nullptr;
}

void OpenAMSQ80Processor::seedInternalBankLocked(const StoredBank& bank, bool writeBoard) noexcept {
    const size_t n = std::min(bank.patches.size(), sq80::kBankPatchCount);
    rtFactoryPatchCount_ = static_cast<int>(n);
    std::array<uint8_t, sq80::kBankRawSize> rawBank{};
    for (size_t i = 0u; i < n; ++i) {
        rtFactoryPatches_[i] = bank.patches[i];
        std::memcpy(rawBank.data() + i * sq80::kPatchSize, bank.patches[i].data(), sq80::kPatchSize);
    }
    if (writeBoard && n == sq80::kBankPatchCount) {
        for (auto& brd : boards_)
            brd->writeInternalBank(rawBank.data());
    }
}

void OpenAMSQ80Processor::ensureCartBankFromRaw(const juce::String& bankId,
                                                const juce::String& label,
                                                const std::vector<uint8_t>& raw) {
    if (raw.empty())
        return;
    auto patches = sq80::extractPatchesFromSysexBuffer(raw.data(), raw.size());
    if (patches.empty() && raw.size() >= sq80::kBankRawSize
        && (raw.size() == 8192u || raw.size() == 16384u || raw.size() == 32768u)) {
        for (size_t i = 0u; i + sq80::kPatchSize <= std::min<size_t>(raw.size(), sq80::kBankRawSize * 2u); i += sq80::kPatchSize) {
            sq80::RawPatch rp{};
            std::memcpy(rp.data(), raw.data() + i, sq80::kPatchSize);
            patches.push_back(rp);
        }
    }
    if (patches.empty())
        return;
    if (auto* existing = findBankMut(bankId)) {
        existing->patches = std::move(patches);
        return;
    }
    StoredBank sb;
    sb.id = bankId;
    sb.name = label;
    sb.kind = suite::BankKind::Cartridge;
    sb.patches = std::move(patches);
    banks_.push_back(std::move(sb));
}

void OpenAMSQ80Processor::syncBoardCartridgeLocked() noexcept {
    const bool hasA = cartALoaded_.load(std::memory_order_acquire);
    const bool hasB = cartBLoaded_.load(std::memory_order_acquire);
    if (!hasA && !hasB) {
        for (auto& brd : boards_)
            brd->clearCartridge();
        return;
    }
    std::vector<uint8_t> img(sq80::Sq80Board::kCartBankSize, 0x00u);
    const auto initRaw = sq80::packPatch(sq80::makeInitPatch());
    for (size_t i = 0u; i < sq80::kBankPatchCount; ++i) {
        std::memcpy(img.data() + i * sq80::kPatchSize, initRaw.data(), sq80::kPatchSize);
        std::memcpy(img.data() + 0x0FF0u + i * sq80::kPatchSize, initRaw.data(), sq80::kPatchSize);
    }
    if (const auto* ca = findBank("sq80_cart_a")) {
        const size_t n = std::min(ca->patches.size(), sq80::kBankPatchCount);
        for (size_t i = 0u; i < n; ++i)
            std::memcpy(img.data() + i * sq80::kPatchSize, ca->patches[i].data(), sq80::kPatchSize);
    }
    if (const auto* cb = findBank("sq80_cart_b")) {
        const size_t n = std::min(cb->patches.size(), sq80::kBankPatchCount);
        for (size_t i = 0u; i < n; ++i)
            std::memcpy(img.data() + 0x0FF0u + i * sq80::kPatchSize, cb->patches[i].data(), sq80::kPatchSize);
    }
    // SQ-80 OS v1.80 ($EB32 + $BB75): IP2=1, $3FFF=0x01, $3FFE=0x00 (Cart A), $3FFD=0x00 (Cart B enabled -> $00BC=119).
    img[0x1FFDu] = hasB ? 0x00u : 0xFFu;
    img[0x1FFEu] = 0x00u;
    img[0x1FFFu] = 0x01u;
    for (auto& brd : boards_) {
        brd->setCartridge(img);
        if (brd->romLoaded())
            brd->stepCycles(40000, true);
    }
}

juce::AudioProcessorEditor* OpenAMSQ80Processor::createEditor() {
    return new OpenAMSQ80Editor(*this);
}

} // namespace sq80_plugin

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new sq80_plugin::OpenAMSQ80Processor();
}
