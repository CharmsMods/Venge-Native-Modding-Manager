#include "app.hpp"

#include <algorithm>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace fs = std::filesystem;

namespace venge {

namespace {

std::string joinInline(const std::vector<std::string>& values) {
    std::ostringstream stream;
    for (std::size_t index = 0; index < values.size(); ++index) {
        if (index > 0) {
            stream << " | ";
        }
        stream << values[index];
    }
    return stream.str();
}

}  // namespace

void VengeApp::requestApplyActiveProfile() {
    if (deployPreviewInFlight_ || loadingState_.deployPreview || loadingState_.appStartup) {
        return;
    }
    deployPreviewInFlight_ = true;
    loadingState_.deployApply = true;
    beginBlockingOverlay("Applying active profile...");
    const auto catalog = catalog_;
    const auto variantsByAssetId = variantsByAssetId_;
    const auto activeProfile = activeProfile_;
    const auto deploymentRecord = deploymentRecord_;
    const auto deployRoots = deployRoots_;
    auto hashCache = hashCache_;
    enqueueWorkerTask([this, catalog, variantsByAssetId, activeProfile, deploymentRecord, deployRoots, hashCache = std::move(hashCache)](IWICImagingFactory*) mutable {
        auto result = applyActiveProfileWithState(catalog, variantsByAssetId, activeProfile, deploymentRecord, std::move(hashCache), deployRoots);
        enqueueMainThreadTask([this, result = std::move(result)]() mutable {
            deployPreviewInFlight_ = false;
            loadingState_.deployApply = false;
            endBlockingOverlay();
            if (!result.success) {
                appendLog("Failed to apply active profile.");
                return;
            }
            hashCache_ = std::move(result.hashCache);
            deploymentRecord_ = std::move(result.deploymentRecord);
            diffPreview_ = std::move(result.preview);
            for (const auto& line : result.logs) {
                appendLog(line);
            }
            saveDeploymentRecord();
            saveHashCache();
            previewDirty_ = false;
            appendLog("Apply completed. Active deployed files: " + std::to_string(deploymentRecord_.files.size()));
        });
    });
}

void VengeApp::requestFullCleanReset() {
    if (!canStartExclusiveOperation()) {
        return;
    }
    exclusiveOperationInFlight_ = true;
    loadingState_.deployReset = true;
    beginBlockingOverlay("Purging client folders...");
    const auto deploymentRecord = deploymentRecord_;
    const auto deployRoots = deployRoots_;
    auto hashCache = hashCache_;
    enqueueWorkerTask([this, deploymentRecord, deployRoots, hashCache = std::move(hashCache)](IWICImagingFactory*) mutable {
        auto result = fullCleanResetWithState(deploymentRecord, std::move(hashCache), deployRoots);
        enqueueMainThreadTask([this, result = std::move(result)]() mutable {
            exclusiveOperationInFlight_ = false;
            loadingState_.deployReset = false;
            endBlockingOverlay();
            if (!result.success) {
                appendLog("Full clean/reset failed.");
                return;
            }
            deploymentRecord_ = std::move(result.deploymentRecord);
            hashCache_ = std::move(result.hashCache);
            diffPreview_ = std::move(result.preview);
            for (const auto& line : result.logs) {
                appendLog(line);
            }
            saveDeploymentRecord();
            saveHashCache();
            previewDirty_ = false;
            appendLog("Full clean/reset completed.");
        });
    });
}

bool VengeApp::loadEditorModToClient() {
    ModLibraryItem* mod = editorMod();
    if (mod == nullptr) {
        return false;
    }
    appendLog("Loading editor mod into client: " + mod->manifest.displayName);
    if (mod->manifest.isDraft || !mod->manifest.linkPromptCompleted) {
        editorPendingLoadModId_ = mod->manifest.modId;
        openEditorLoadConfirmPopup_ = true;
        return true;
    }
    return loadLibraryModToClient(mod->manifest.modId);
}

bool VengeApp::loadLibraryModToClient(const std::string& modId) {
    const auto it = mods_.find(modId);
    if (it == mods_.end() || !canStartExclusiveOperation()) {
        return false;
    }

    exclusiveOperationInFlight_ = true;
    loadingState_.deployApply = true;
    beginBlockingOverlay("Loading mod into client...");
    appendLog("Loading mod into client: " + it->second.manifest.displayName);

    const ModLibraryItem modSnapshot = it->second;
    const auto catalogById = catalogById_;
    const auto deployRoots = deployRoots_;
    auto hashCache = hashCache_;
    enqueueWorkerTask([this, modSnapshot, catalogById, deployRoots, hashCache = std::move(hashCache)](IWICImagingFactory*) mutable {
        auto result = loadModCleanlyWithState(modSnapshot, catalogById, std::move(hashCache), deployRoots);
        enqueueMainThreadTask([this, modSnapshot, result = std::move(result)]() mutable {
            exclusiveOperationInFlight_ = false;
            loadingState_.deployApply = false;
            endBlockingOverlay();
            if (!result.success) {
                appendLog(result.errorMessage.empty() ? "Failed to load mod into client." : result.errorMessage);
                return;
            }

            deploymentRecord_ = std::move(result.deploymentRecord);
            hashCache_ = std::move(result.hashCache);
            diffPreview_.clear();
            previewDirty_ = false;
            activeProfile_.clear();
            for (const auto& assetId : modSnapshot.manifest.assetIds) {
                activeProfile_[assetId] = modSnapshot.manifest.modId;
            }
            saveProfile();
            saveDeploymentRecord();
            saveHashCache();
            for (const auto& line : result.logs) {
                appendLog(line);
            }
            appendLog("Loaded mod into client: " + modSnapshot.manifest.displayName);
        });
    });
    return true;
}

bool VengeApp::loadEasyModdingWhiteProbe(const std::string& entryId) {
    const auto found = std::find_if(easyModdingEntries_.begin(), easyModdingEntries_.end(), [&](const EasyModdingEntry& entry) {
        return entry.id == entryId;
    });
    if (found == easyModdingEntries_.end() || !canStartExclusiveOperation()) {
        return false;
    }

    exclusiveOperationInFlight_ = true;
    loadingState_.deployApply = true;
    beginBlockingOverlay("Loading white reference texture(s)...");
    appendLog("Loading Easy Modding white probe: " + found->title);

    const EasyModdingEntry entrySnapshot = *found;
    auto catalogById = catalogById_;
    auto hashCache = hashCache_;
    const auto deployRoots = deployRoots_;
    enqueueWorkerTask([this, entrySnapshot, catalogById = std::move(catalogById), hashCache = std::move(hashCache), deployRoots](IWICImagingFactory* factory) mutable {
        auto result = loadEasyModdingWhiteProbeWithState(entrySnapshot, std::move(catalogById), std::move(hashCache), deployRoots, factory);
        enqueueMainThreadTask([this, entrySnapshot, result = std::move(result)]() mutable {
            exclusiveOperationInFlight_ = false;
            loadingState_.deployApply = false;
            endBlockingOverlay();
            if (!result.success) {
                appendLog(result.errorMessage.empty() ? "Failed to load Easy Modding white probe." : result.errorMessage);
                return;
            }

            deploymentRecord_ = std::move(result.deploymentRecord);
            hashCache_ = std::move(result.hashCache);
            diffPreview_.clear();
            previewDirty_ = true;
            saveDeploymentRecord();
            saveHashCache();
            for (const auto& line : result.logs) {
                appendLog(line);
            }
            appendLog("Loaded Easy Modding white probe: " + entrySnapshot.title);
        });
    });
    return true;
}

bool VengeApp::loadEasyModdingWhiteProbeAsset(const std::string& assetId, const std::string& label) {
    const auto catalogIt = catalogById_.find(assetId);
    if (catalogIt == catalogById_.end() || !canStartExclusiveOperation()) {
        return false;
    }

    EasyModdingEntry singleAssetEntry{};
    singleAssetEntry.id = "white_probe_asset_" + assetId;
    singleAssetEntry.title = label.empty() ? catalogIt->second.filename : label;
    singleAssetEntry.badge = "Texture";
    singleAssetEntry.summary = "Temporary white-reference load for a single texture note.";
    singleAssetEntry.description = "Generated on demand so you can capture one in-game reference image at a time.";
    singleAssetEntry.isStandalone = true;
    singleAssetEntry.assets.push_back(EasyModdingAssetNote{
        assetId,
        catalogIt->second.filename,
        "Temporary white probe asset.",
    });

    exclusiveOperationInFlight_ = true;
    loadingState_.deployApply = true;
    beginBlockingOverlay("Loading white reference texture...");
    appendLog("Loading Easy Modding white probe for asset: " + catalogIt->second.filename);

    auto catalogById = catalogById_;
    auto hashCache = hashCache_;
    const auto deployRoots = deployRoots_;
    enqueueWorkerTask([this, singleAssetEntry, catalogById = std::move(catalogById), hashCache = std::move(hashCache), deployRoots](IWICImagingFactory* factory) mutable {
        auto result = loadEasyModdingWhiteProbeWithState(singleAssetEntry, std::move(catalogById), std::move(hashCache), deployRoots, factory);
        enqueueMainThreadTask([this, singleAssetEntry, result = std::move(result)]() mutable {
            exclusiveOperationInFlight_ = false;
            loadingState_.deployApply = false;
            endBlockingOverlay();
            if (!result.success) {
                appendLog(result.errorMessage.empty() ? "Failed to load Easy Modding white probe texture." : result.errorMessage);
                return;
            }

            deploymentRecord_ = std::move(result.deploymentRecord);
            hashCache_ = std::move(result.hashCache);
            diffPreview_.clear();
            previewDirty_ = true;
            saveDeploymentRecord();
            saveHashCache();
            for (const auto& line : result.logs) {
                appendLog(line);
            }
            appendLog("Loaded Easy Modding white probe texture: " + singleAssetEntry.title);
        });
    });
    return true;
}

std::vector<DiffPreviewItem> VengeApp::buildPreview() {
    return buildPreviewWithState(catalog_, variantsByAssetId_, activeProfile_, deploymentRecord_, hashCache_).preview;
}

VengeApp::PreviewBuildResult VengeApp::buildPreviewWithState(
    const std::vector<AssetCatalogEntry>& catalog,
    const std::unordered_map<std::string, std::vector<ModAssetVariant>>& variantsByAssetId,
    const std::unordered_map<std::string, std::string>& activeProfile,
    const DeploymentRecord& deploymentRecord,
    std::unordered_map<std::string, HashCacheEntry> hashCache) const {
    struct ExpectedFile {
        const AssetCatalogEntry* asset = nullptr;
        std::string selectedSource;
        fs::path sourcePath;
        FingerprintRecord sourceFingerprint;
    };

    std::unordered_map<std::string, ExpectedFile> expected;
    for (const auto& asset : catalog) {
        const auto selectedIt = activeProfile.find(asset.id);
        const std::string selected = selectedIt == activeProfile.end() ? "base" : selectedIt->second;
        if (selected == "base") {
            continue;
        }

        const auto variantIt = variantsByAssetId.find(asset.id);
        if (variantIt == variantsByAssetId.end()) {
            continue;
        }

        const auto found = std::find_if(variantIt->second.begin(), variantIt->second.end(), [&](const ModAssetVariant& variant) {
            return variant.modId == selected;
        });
        if (found == variantIt->second.end()) {
            continue;
        }

        const fs::path source = absolutePathFromRuntimeRelative(found->sourcePath);
        const auto fingerprint = fingerprintFileWithCache(source, asset.deployRelativePath, hashCache);
        if (!fingerprint.has_value()) {
            continue;
        }

        expected[asset.deployRelativePath] = ExpectedFile{&asset, selected, source, *fingerprint};
    }

    std::unordered_map<std::string, DeploymentItem> previous;
    for (const auto& item : deploymentRecord.files) {
        previous[item.fingerprint.relativePath] = item;
    }

    std::vector<DiffPreviewItem> preview;
    for (const auto& [deployRelativePath, file] : expected) {
        std::vector<std::string> missingTargets;
        std::vector<std::string> changedTargets;
        bool externalChangeDetected = false;

        for (const auto& deployRoot : deployRoots_) {
            const fs::path deployPath = deployRoot / file.asset->deployRelativePath;
            const auto currentFingerprint = fingerprintFileWithCache(deployPath, deployRelativePath, hashCache);
            if (!currentFingerprint.has_value()) {
                missingTargets.push_back(deployRoot.string());
                continue;
            }

            if (currentFingerprint->contentHash != file.sourceFingerprint.contentHash) {
                changedTargets.push_back(deployRoot.string());
                const auto previousIt = previous.find(deployRelativePath);
                if (previousIt != previous.end() && currentFingerprint->contentHash != previousIt->second.fingerprint.contentHash) {
                    externalChangeDetected = true;
                }
            }
        }

        if (!missingTargets.empty()) {
            preview.push_back({"COPY", deployRelativePath, file.sourcePath.string(), "Missing from target(s): " + joinInline(missingTargets), false});
            continue;
        }

        if (!changedTargets.empty()) {
            std::string message = "File differs from selected variant in target(s): " + joinInline(changedTargets);
            if (externalChangeDetected) {
                message += " (external change detected)";
            }
            preview.push_back({"UPDATE", deployRelativePath, file.sourcePath.string(), message, externalChangeDetected});
        }
    }

    for (const auto& item : deploymentRecord.files) {
        if (expected.contains(item.fingerprint.relativePath)) {
            continue;
        }

        std::vector<std::string> existingTargets;
        bool warning = false;
        for (const auto& deployRoot : deployRoots_) {
            const fs::path deployPath = deployRoot / item.fingerprint.relativePath;
            if (const auto currentFingerprint = fingerprintFileWithCache(deployPath, item.fingerprint.relativePath, hashCache)) {
                existingTargets.push_back(deployRoot.string());
                if (currentFingerprint->contentHash != item.fingerprint.contentHash) {
                    warning = true;
                }
            }
        }
        if (!existingTargets.empty()) {
            std::string message = "Previously deployed file will be removed from target(s): " + joinInline(existingTargets);
            if (warning) {
                message += " (external change detected)";
            }
            preview.push_back({"REMOVE", item.fingerprint.relativePath, item.sourcePath, message, warning});
        }
    }

    std::sort(preview.begin(), preview.end(), [](const auto& a, const auto& b) { return a.deployRelativePath < b.deployRelativePath; });
    return PreviewBuildResult{std::move(preview), std::move(hashCache)};
}

bool VengeApp::applyActiveProfile() {
    const auto result = applyActiveProfileWithState(catalog_, variantsByAssetId_, activeProfile_, deploymentRecord_, hashCache_, deployRoots_);
    if (!result.success) {
        return false;
    }
    hashCache_ = result.hashCache;
    deploymentRecord_ = result.deploymentRecord;
    diffPreview_ = result.preview;
    for (const auto& line : result.logs) {
        appendLog(line);
    }
    saveDeploymentRecord();
    saveHashCache();
    previewDirty_ = false;
    appendLog("Apply completed. Active deployed files: " + std::to_string(deploymentRecord_.files.size()));
    return true;
}

VengeApp::ApplyProfileResult VengeApp::applyActiveProfileWithState(
    const std::vector<AssetCatalogEntry>& catalog,
    const std::unordered_map<std::string, std::vector<ModAssetVariant>>& variantsByAssetId,
    const std::unordered_map<std::string, std::string>& activeProfile,
    const DeploymentRecord& deploymentRecord,
    std::unordered_map<std::string, HashCacheEntry> hashCache,
    const std::vector<std::filesystem::path>& deployRoots) const {
    const auto previewResult = buildPreviewWithState(catalog, variantsByAssetId, activeProfile, deploymentRecord, std::move(hashCache));
    hashCache = previewResult.hashCache;

    struct ExpectedWrite {
        const AssetCatalogEntry* asset = nullptr;
        std::string selectedSource;
        fs::path sourcePath;
        FingerprintRecord sourceFingerprint;
    };

    std::unordered_map<std::string, ExpectedWrite> expected;
    for (const auto& asset : catalog) {
        const auto selectedIt = activeProfile.find(asset.id);
        const std::string selected = selectedIt == activeProfile.end() ? "base" : selectedIt->second;
        if (selected == "base") {
            continue;
        }
        const auto variantIt = variantsByAssetId.find(asset.id);
        if (variantIt == variantsByAssetId.end()) {
            continue;
        }
        const auto found = std::find_if(variantIt->second.begin(), variantIt->second.end(), [&](const ModAssetVariant& variant) {
            return variant.modId == selected;
        });
        if (found == variantIt->second.end()) {
            continue;
        }
        const fs::path source = absolutePathFromRuntimeRelative(found->sourcePath);
        const auto fingerprint = fingerprintFileWithCache(source, asset.deployRelativePath, hashCache);
        if (!fingerprint.has_value()) {
            continue;
        }
        expected[asset.deployRelativePath] = ExpectedWrite{&asset, selected, source, *fingerprint};
    }

    std::vector<std::string> logs;
    for (const auto& deployRoot : deployRoots) {
        fs::create_directories(deployAssetsRootFor(deployRoot));
    }

    for (const auto& [deployRelativePath, write] : expected) {
        for (const auto& deployRoot : deployRoots) {
            const fs::path destination = deployRoot / write.asset->deployRelativePath;
            fs::create_directories(destination.parent_path());

            bool shouldCopy = true;
            if (const auto current = fingerprintFileWithCache(destination, deployRelativePath, hashCache)) {
                shouldCopy = current->contentHash != write.sourceFingerprint.contentHash;
            }

            if (shouldCopy) {
                fs::copy_file(write.sourcePath, destination, fs::copy_options::overwrite_existing);
                logs.push_back("Applied asset to client target '" + deployRoot.string() + "': " + deployRelativePath);
            }
        }
    }

    for (const auto& oldItem : deploymentRecord.files) {
        if (expected.contains(oldItem.fingerprint.relativePath)) {
            continue;
        }

        for (const auto& deployRoot : deployRoots) {
            const fs::path destination = deployRoot / oldItem.fingerprint.relativePath;
            if (fs::exists(destination)) {
                fs::remove(destination);
                logs.push_back("Removed stale deployed file from target '" + deployRoot.string() + "': " + oldItem.fingerprint.relativePath);
            }
        }
    }

    DeploymentRecord nextRecord{};
    nextRecord.updatedAt = timestampNow();
    for (const auto& [deployRelativePath, write] : expected) {
        nextRecord.files.push_back(DeploymentItem{
            write.asset->id,
            write.selectedSource,
            makeRuntimeRelative(write.sourcePath),
            write.sourceFingerprint,
        });
    }

    return ApplyProfileResult{true, previewResult.preview, std::move(nextRecord), std::move(hashCache), std::move(logs)};
}

VengeApp::CleanLoadResult VengeApp::loadModCleanlyWithState(
    const ModLibraryItem& mod,
    const std::unordered_map<std::string, AssetCatalogEntry>& catalogById,
    std::unordered_map<std::string, HashCacheEntry> hashCache,
    const std::vector<std::filesystem::path>& deployRoots) const {
    struct ExpectedWrite {
        const AssetCatalogEntry* asset = nullptr;
        fs::path sourcePath;
        FingerprintRecord sourceFingerprint;
    };

    std::vector<ExpectedWrite> expected;
    expected.reserve(mod.manifest.assetIds.size());
    for (const auto& assetId : mod.manifest.assetIds) {
        const auto catalogIt = catalogById.find(assetId);
        if (catalogIt == catalogById.end()) {
            return CleanLoadResult{false, {}, std::move(hashCache), {}, "Load failed: missing catalog entry for asset id " + assetId};
        }
        const auto variantIt = mod.variantsByAssetId.find(assetId);
        if (variantIt == mod.variantsByAssetId.end()) {
            return CleanLoadResult{false, {}, std::move(hashCache), {}, "Load failed: missing mod source for asset id " + assetId};
        }
        const fs::path source = absolutePathFromRuntimeRelative(variantIt->second.sourcePath);
        const auto fingerprint = fingerprintFileWithCache(source, catalogIt->second.deployRelativePath, hashCache);
        if (!fingerprint.has_value()) {
            return CleanLoadResult{false, {}, std::move(hashCache), {}, "Load failed: unable to fingerprint source file for " + catalogIt->second.filename};
        }
        expected.push_back(ExpectedWrite{&catalogIt->second, source, *fingerprint});
    }

    std::vector<std::string> logs;
    for (const auto& deployRoot : deployRoots) {
        const fs::path resourceSwapperRoot = deployResourceSwapperRootFor(deployRoot);
        if (fs::exists(resourceSwapperRoot)) {
            std::error_code ec;
            fs::remove_all(resourceSwapperRoot, ec);
            if (ec) {
                return CleanLoadResult{false, {}, std::move(hashCache), std::move(logs), "Load failed: unable to purge Resource Swapper at " + resourceSwapperRoot.string()};
            }
            logs.push_back("Purged Resource Swapper at target '" + deployRoot.string() + "'");
        }
        fs::create_directories(deployAssetsRootFor(deployRoot));
    }

    for (const auto& write : expected) {
        for (const auto& deployRoot : deployRoots) {
            const fs::path destination = deployRoot / write.asset->deployRelativePath;
            fs::create_directories(destination.parent_path());
            std::error_code ec;
            fs::copy_file(write.sourcePath, destination, fs::copy_options::overwrite_existing, ec);
            if (ec) {
                return CleanLoadResult{false, {}, std::move(hashCache), std::move(logs), "Load failed while copying " + write.asset->filename + " to " + destination.string()};
            }
            logs.push_back("Loaded asset into client target '" + deployRoot.string() + "': " + write.asset->deployRelativePath);
        }
    }

    DeploymentRecord nextRecord{};
    nextRecord.updatedAt = timestampNow();
    for (const auto& write : expected) {
        nextRecord.files.push_back(DeploymentItem{
            write.asset->id,
            mod.manifest.modId,
            makeRuntimeRelative(write.sourcePath),
            write.sourceFingerprint,
        });
    }

    return CleanLoadResult{true, std::move(nextRecord), std::move(hashCache), std::move(logs), {}};
}

VengeApp::CleanLoadResult VengeApp::loadEasyModdingWhiteProbeWithState(
    const EasyModdingEntry& entry,
    std::unordered_map<std::string, AssetCatalogEntry> catalogById,
    std::unordered_map<std::string, HashCacheEntry> hashCache,
    const std::vector<std::filesystem::path>& deployRoots,
    IWICImagingFactory* factory) const {
    struct ExpectedWrite {
        const AssetCatalogEntry* asset = nullptr;
        fs::path sourcePath;
        FingerprintRecord sourceFingerprint;
    };

    std::vector<std::string> assetIds;
    assetIds.reserve(entry.assets.size());
    std::unordered_set<std::string> seen;
    for (const auto& note : entry.assets) {
        if (seen.insert(note.assetId).second) {
            assetIds.push_back(note.assetId);
        }
    }

    const fs::path probeRoot = dataDir_ / "easy_modding_probe" / entry.id;
    std::error_code removeError;
    fs::remove_all(probeRoot, removeError);
    fs::create_directories(probeRoot);

    std::vector<ExpectedWrite> expected;
    expected.reserve(assetIds.size());
    std::vector<std::string> logs;

    for (const auto& assetId : assetIds) {
        const auto catalogIt = catalogById.find(assetId);
        if (catalogIt == catalogById.end()) {
            return CleanLoadResult{false, {}, std::move(hashCache), std::move(logs), "White probe failed: missing catalog entry for asset id " + assetId};
        }
        if (catalogIt->second.type == "mp3") {
            continue;
        }

        const fs::path probePath = probeRoot / catalogIt->second.deployRelativePath;
        if (!writeWhiteProbeAssetToPath(catalogIt->second, probePath, factory)) {
            return CleanLoadResult{false, {}, std::move(hashCache), std::move(logs), "White probe failed while generating " + catalogIt->second.filename};
        }
        const auto fingerprint = fingerprintFileWithCache(probePath, catalogIt->second.deployRelativePath, hashCache);
        if (!fingerprint.has_value()) {
            return CleanLoadResult{false, {}, std::move(hashCache), std::move(logs), "White probe failed: unable to fingerprint generated file for " + catalogIt->second.filename};
        }
        expected.push_back(ExpectedWrite{&catalogIt->second, probePath, *fingerprint});
    }

    for (const auto& deployRoot : deployRoots) {
        const fs::path resourceSwapperRoot = deployResourceSwapperRootFor(deployRoot);
        if (fs::exists(resourceSwapperRoot)) {
            std::error_code ec;
            fs::remove_all(resourceSwapperRoot, ec);
            if (ec) {
                return CleanLoadResult{false, {}, std::move(hashCache), std::move(logs), "White probe failed: unable to purge Resource Swapper at " + resourceSwapperRoot.string()};
            }
        }
        logs.push_back("Purged Resource Swapper at target '" + deployRoot.string() + "'");
        fs::create_directories(deployAssetsRootFor(deployRoot));
    }

    for (const auto& write : expected) {
        for (const auto& deployRoot : deployRoots) {
            const fs::path destination = deployRoot / write.asset->deployRelativePath;
            fs::create_directories(destination.parent_path());
            std::error_code ec;
            fs::copy_file(write.sourcePath, destination, fs::copy_options::overwrite_existing, ec);
            if (ec) {
                return CleanLoadResult{false, {}, std::move(hashCache), std::move(logs), "White probe failed while copying " + write.asset->filename + " to " + destination.string()};
            }
            logs.push_back("Applied white probe asset to client target '" + deployRoot.string() + "': " + write.asset->deployRelativePath);
        }
    }

    DeploymentRecord nextRecord{};
    nextRecord.updatedAt = timestampNow();
    for (const auto& write : expected) {
        nextRecord.files.push_back(DeploymentItem{
            write.asset->id,
            "easy_probe:" + entry.id,
            makeRuntimeRelative(write.sourcePath),
            write.sourceFingerprint,
        });
    }

    return CleanLoadResult{true, std::move(nextRecord), std::move(hashCache), std::move(logs), {}};
}

bool VengeApp::fullCleanReset() {
    const auto result = fullCleanResetWithState(deploymentRecord_, hashCache_, deployRoots_);
    if (!result.success) {
        return false;
    }
    deploymentRecord_ = result.deploymentRecord;
    hashCache_ = result.hashCache;
    diffPreview_ = result.preview;
    for (const auto& line : result.logs) {
        appendLog(line);
    }
    saveDeploymentRecord();
    saveHashCache();
    previewDirty_ = false;
    appendLog("Full clean/reset completed.");
    return true;
}

VengeApp::CleanResetResult VengeApp::fullCleanResetWithState(
    const DeploymentRecord& deploymentRecord,
    std::unordered_map<std::string, HashCacheEntry> hashCache,
    const std::vector<std::filesystem::path>& deployRoots) const {
    std::vector<std::string> logs;
    for (const auto& deployRoot : deployRoots) {
        const fs::path resourceSwapperRoot = deployResourceSwapperRootFor(deployRoot);
        if (!fs::exists(resourceSwapperRoot)) {
            continue;
        }
        std::error_code ec;
        fs::remove_all(resourceSwapperRoot, ec);
        if (!ec) {
            logs.push_back("Clean reset removed Resource Swapper from target '" + deployRoot.string() + "'");
        }
    }
    (void)deploymentRecord;
    return CleanResetResult{true, DeploymentRecord{}, std::move(hashCache), {}, std::move(logs)};
}

std::filesystem::path VengeApp::deployResourceSwapperRootFor(const fs::path& deployRoot) const {
    return deployRoot / "Resource Swapper";
}

}  // namespace venge
