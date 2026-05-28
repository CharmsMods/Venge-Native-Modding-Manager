#include "app.hpp"

#include <Windows.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <unordered_set>

#include <nlohmann/json.hpp>

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace venge {

namespace {

constexpr const char* kWorkspaceModId = "workspace";

std::string toLowerCopy(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

bool isSupportedImageImportExtension(const fs::path& path) {
    const std::string ext = toLowerCopy(path.extension().string());
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".webp";
}

bool isImageAssetType(const std::string& type) {
    return type == "png" || type == "jpg";
}

template <typename T>
bool loadJsonFile(const fs::path& path, T& output) {
    if (!fs::exists(path)) {
        return false;
    }
    std::ifstream stream(path);
    if (!stream.is_open()) {
        return false;
    }
    json payload;
    stream >> payload;
    output = payload.get<T>();
    return true;
}

template <typename T>
bool saveJsonFile(const fs::path& path, const T& input) {
    fs::create_directories(path.parent_path());
    std::ofstream stream(path);
    if (!stream.is_open()) {
        return false;
    }
    stream << json(input).dump(2);
    return true;
}

}  // namespace

bool VengeApp::writeBaseAssetToPath(const AssetCatalogEntry& asset, const fs::path& destination) const {
    fs::create_directories(destination.parent_path());
    if (asset.type == "mp3") {
        if (const auto bytes = baseAssetStore_.embeddedAudioBytes(asset.id); bytes.has_value()) {
            std::ofstream stream(destination, std::ios::binary | std::ios::trunc);
            if (!stream.is_open()) {
                return false;
            }
            stream.write(reinterpret_cast<const char*>(bytes->data()), static_cast<std::streamsize>(bytes->size()));
            return stream.good();
        }
        const auto sourcePath = baseAssetStore_.externalBasePath(asset);
        if (!sourcePath.has_value()) {
            return false;
        }
        fs::copy_file(*sourcePath, destination, fs::copy_options::overwrite_existing);
        return true;
    }

    const auto bytes = baseAssetStore_.embeddedTextureBytes(asset.id);
    if (!bytes.has_value()) {
        return false;
    }
    std::ofstream stream(destination, std::ios::binary | std::ios::trunc);
    if (!stream.is_open()) {
        return false;
    }
    stream.write(reinterpret_cast<const char*>(bytes->data()), static_cast<std::streamsize>(bytes->size()));
    return stream.good();
}

bool VengeApp::writeImportedAssetToPath(const AssetCatalogEntry& asset, const fs::path& sourcePath, const fs::path& destination) const {
    return writeImportedAssetToPathWithFactory(imagingFactory_, asset, sourcePath, destination).success;
}

bool VengeApp::writeWhiteProbeAssetToPath(const AssetCatalogEntry& asset, const fs::path& destination, IWICImagingFactory* factory) const {
    if (!isImageAssetType(asset.type)) {
        return false;
    }

    const fs::path cachePath = dataDir_ / "easy_modding_probe_cache" / asset.deployRelativePath;
    if (!writeBaseAssetToPath(asset, cachePath)) {
        return false;
    }

    auto image = factory != nullptr ? loadEditableImageWithFactory(factory, cachePath) : loadEditableImage(cachePath);
    if (!image.has_value()) {
        image = loadEditableImage(cachePath);
    }
    if (!image.has_value()) {
        return false;
    }

    image->containerType = asset.type;
    for (std::size_t index = 0; index + 3 < image->pixels.size(); index += 4) {
        image->pixels[index + 0] = 255;
        image->pixels[index + 1] = 255;
        image->pixels[index + 2] = 255;
        image->pixels[index + 3] = 255;
    }

    if (factory != nullptr) {
        if (saveEditableImageWithFactory(factory, destination, *image)) {
            return true;
        }
    }
    return saveEditableImage(destination, *image);
}

bool VengeApp::refreshModAfterEditorWrite(ModLibraryItem& mod, std::span<const std::string> changedAssetIds) {
    const ModVersionManifest* version = editorVersion(mod);
    if (version == nullptr) {
        return false;
    }
    scanVersionVariants(mod, *version);
    rebuildEffectiveVariantsForMod(mod);
    rebuildVariantIndex();
    if (changedAssetIds.empty()) {
        clearPreviewCaches();
    } else {
        invalidatePreviewForEditorAssets(mod.manifest.modId, changedAssetIds);
    }
    saveManifest(mod);
    saveHashCache();
    previewDirty_ = true;
    return true;
}

bool VengeApp::importReplacementForAsset(const AssetCatalogEntry& asset, const fs::path& filePath) {
    const fs::path workspaceDir = modsDir_ / kWorkspaceModId;
    fs::create_directories(workspaceDir / "files");
    const fs::path destination = workspaceDir / asset.deployRelativePath;
    if (!writeImportedAssetToPath(asset, filePath, destination)) {
        appendLog("Failed to import replacement for asset: " + asset.filename);
        return false;
    }

    ImportManifest manifest{};
    const fs::path manifestPath = workspaceDir / "manifest.json";
    loadJsonFile(manifestPath, manifest);
    manifest.modId = kWorkspaceModId;
    manifest.displayName = "Workspace";
    manifest.originalImportType = "direct-replacement";
    if (std::find(manifest.assetIds.begin(), manifest.assetIds.end(), asset.id) == manifest.assetIds.end()) {
        manifest.assetIds.push_back(asset.id);
    }
    saveJsonFile(manifestPath, manifest);

    loadMods();
    setSelectedSourceForAsset(asset.id, kWorkspaceModId);
    previewDirty_ = true;
    appendLog("Imported replacement for asset: " + asset.filename);
    return true;
}

bool VengeApp::createDraftMod(const std::string& displayName) {
    const std::string trimmedName = displayName.empty() ? "New Mod" : displayName;
    const std::string modId = makeModId(trimmedName);
    if (mods_.contains(modId)) {
        return false;
    }

    ModLibraryItem mod{};
    mod.rootPath = modsDir_ / modId;
    fs::create_directories(mod.rootPath / "versions" / "working" / "files");
    mod.manifest.modId = modId;
    mod.manifest.displayName = trimmedName;
    mod.manifest.originalImportType = "editor-draft";
    mod.manifest.importedAt = timestampNow();
    mod.manifest.rootImportId = modId;
    mod.manifest.effectiveVersionId = "working";
    mod.manifest.isDraft = true;
    mod.manifest.linkPromptCompleted = false;
    mod.manifest.linkedParentModId.clear();

    ModVersionManifest working{};
    working.versionId = "working";
    working.parentVersionId.clear();
    working.kind = "working";
    working.immutable = false;
    working.createdAt = mod.manifest.importedAt;
    working.rootRelativePath = "versions/working";
    mod.manifest.versions.push_back(working);

    mods_[modId] = mod;
    saveManifest(mods_.at(modId));
    appendLog("Created draft mod: " + trimmedName);
    return openModInEditor(modId);
}

void VengeApp::openGroupsAddFlow(const std::string& label, std::vector<std::string> assetIds) {
    groupsAddTargetLabel_ = label;
    groupsAddTargetAssetIds_ = std::move(assetIds);
    groupsAddImportFile_.clear();
    groupsAddSourceModeIndex_ = 0;
    groupsAddSelectedModId_.clear();
    if (editorMod() != nullptr) {
        std::snprintf(groupsAddProjectNameBuffer_.data(), groupsAddProjectNameBuffer_.size(), "%s", editorMod()->manifest.displayName.c_str());
    } else {
        std::snprintf(groupsAddProjectNameBuffer_.data(), groupsAddProjectNameBuffer_.size(), "%s", "New Mod");
    }
    for (const auto& [modId, mod] : mods_) {
        if (editorMod() != nullptr && modId == editorMod()->manifest.modId) {
            continue;
        }
        groupsAddSelectedModId_ = modId;
        break;
    }
    openGroupsAddPopup_ = true;
}

void VengeApp::openEditorColorTextureFlow(std::vector<std::string> assetIds) {
    editorColorTargetAssetIds_ = std::move(assetIds);
    editorColorRgba_ = {1.0f, 1.0f, 1.0f, 1.0f};
    openEditorColorTexturePopup_ = true;
}

bool VengeApp::openModInEditor(const std::string& modId) {
    const auto it = mods_.find(modId);
    if (it == mods_.end()) {
        return false;
    }
    if (findVersion(it->second.manifest, "original") != nullptr && findVersion(it->second.manifest, "working") == nullptr && !it->second.manifest.isDraft) {
        ensureWorkingCopy(modId);
    }

    editorOpenModId_ = modId;
    selectedModId_ = modId;
    editorSelectedAssetIds_.clear();
    editorFocusedAssetId_.clear();
    if (!it->second.manifest.assetIds.empty()) {
        setEditorSelectionSingle(it->second.manifest.assetIds.front());
    }
    requestedTab_ = MainTab::ModEditor;
    hasPendingTabSwitch_ = true;
    appendLog("Opened mod in editor: " + it->second.manifest.displayName);
    return true;
}

bool VengeApp::addAssetToEditorFromSource(
    const AssetCatalogEntry& asset,
    const std::string& sourceKind,
    const fs::path& sourcePath,
    const std::string& sourceModId,
    const std::string& sourceAssetId) {
    ModLibraryItem* mod = editorMod();
    if (mod == nullptr) {
        return false;
    }

    const fs::path originalDestination = editorOriginalAssetPath(*mod, asset);
    const fs::path destination = editorAssetPath(*mod, asset);
    fs::create_directories(originalDestination.parent_path());
    fs::create_directories(destination.parent_path());
    bool wrote = false;
    if (sourceKind == "base") {
        wrote = writeBaseAssetToPath(asset, originalDestination);
        if (wrote) {
            std::error_code copyError;
            fs::copy_file(originalDestination, destination, fs::copy_options::overwrite_existing, copyError);
            wrote = !copyError;
        }
        if (!wrote) {
            appendLog("Failed to add base asset to editor: " + asset.filename);
        }
    } else {
        const auto writeResult = writeImportedAssetToPathWithFactory(imagingFactory_, asset, sourcePath, originalDestination);
        wrote = writeResult.success;
        if (wrote) {
            std::error_code copyError;
            fs::copy_file(originalDestination, destination, fs::copy_options::overwrite_existing, copyError);
            wrote = !copyError;
        }
        if (!wrote) {
            appendLog("Failed to add imported asset to editor: " + asset.filename + " (" + writeResult.errorMessage + ")");
        }
    }
    if (!wrote) {
        return false;
    }

    EditorAssetRecord* record = findEditorAssetRecord(*mod, asset.id);
    if (record == nullptr) {
        mod->manifest.editorAssets.push_back(EditorAssetRecord{});
        record = &mod->manifest.editorAssets.back();
        record->assetId = asset.id;
    }
    record->sourceKind = sourceKind;
    record->sourceModId = sourceModId;
    record->sourceAssetId = sourceAssetId.empty() ? asset.id : sourceAssetId;
    record->originalRelativePath = makeRuntimeRelative(originalDestination);
    record->currentRelativePath = makeRuntimeRelative(destination);
    record->brightness = 0.0f;
    record->contrast = 1.0f;
    record->saturation = 1.0f;
    record->blurRadius = 0;
    record->updatedAt = timestampNow();

    if (!refreshModAfterEditorWrite(*mod, std::span<const std::string>(&asset.id, 1))) {
        return false;
    }
    setEditorSelectionSingle(asset.id);
    appendLog("Added asset to editor: " + asset.filename);
    return true;
}

bool VengeApp::addColorAssetToEditor(const AssetCatalogEntry& asset, const std::array<float, 4>& rgba) {
    if (!isImageAssetType(asset.type)) {
        appendLog("Color texture generation is only supported for png/jpg assets: " + asset.filename);
        return false;
    }
    ModLibraryItem* mod = editorMod();
    if (mod == nullptr) {
        return false;
    }

    const fs::path originalDestination = editorOriginalAssetPath(*mod, asset);
    const fs::path destination = editorAssetPath(*mod, asset);
    fs::create_directories(originalDestination.parent_path());
    fs::create_directories(destination.parent_path());

    EditableImageData image{};
    image.width = 2;
    image.height = 2;
    image.containerType = asset.type;
    image.pixels.resize(2U * 2U * 4U);
    const auto toByte = [](float value) {
        const float clamped = std::clamp(value, 0.0f, 1.0f);
        return static_cast<std::uint8_t>(std::round(clamped * 255.0f));
    };
    const std::uint8_t r = toByte(rgba[0]);
    const std::uint8_t g = toByte(rgba[1]);
    const std::uint8_t b = toByte(rgba[2]);
    const std::uint8_t a = asset.type == "jpg" ? 255 : toByte(rgba[3]);
    for (std::size_t index = 0; index + 3 < image.pixels.size(); index += 4) {
        image.pixels[index + 0] = r;
        image.pixels[index + 1] = g;
        image.pixels[index + 2] = b;
        image.pixels[index + 3] = a;
    }

    if (!saveEditableImage(originalDestination, image)) {
        appendLog("Failed to generate color texture for asset: " + asset.filename);
        return false;
    }
    std::error_code copyError;
    fs::copy_file(originalDestination, destination, fs::copy_options::overwrite_existing, copyError);
    if (copyError) {
        appendLog("Failed to copy generated color texture into the project: " + asset.filename);
        return false;
    }

    EditorAssetRecord* record = findEditorAssetRecord(*mod, asset.id);
    if (record == nullptr) {
        mod->manifest.editorAssets.push_back(EditorAssetRecord{});
        record = &mod->manifest.editorAssets.back();
        record->assetId = asset.id;
    }
    record->sourceKind = "generated-color";
    record->sourceModId.clear();
    record->sourceAssetId = asset.id;
    record->originalRelativePath = makeRuntimeRelative(originalDestination);
    record->currentRelativePath = makeRuntimeRelative(destination);
    record->brightness = 0.0f;
    record->contrast = 1.0f;
    record->saturation = 1.0f;
    record->blurRadius = 0;
    record->updatedAt = timestampNow();

    if (!refreshModAfterEditorWrite(*mod, std::span<const std::string>(&asset.id, 1))) {
        return false;
    }
    setEditorSelectionSingle(asset.id);
    appendLog("Generated color texture for asset: " + asset.filename);
    return true;
}

bool VengeApp::removeAssetFromEditor(const std::string& assetId) {
    ModLibraryItem* mod = editorMod();
    if (mod == nullptr) {
        return false;
    }
    const auto catalogIt = catalogById_.find(assetId);
    if (catalogIt == catalogById_.end()) {
        return false;
    }

    const fs::path destination = editorAssetPath(*mod, catalogIt->second);
    if (fs::exists(destination)) {
        fs::remove(destination);
    }
    mod->manifest.editorAssets.erase(
        std::remove_if(mod->manifest.editorAssets.begin(), mod->manifest.editorAssets.end(), [&](const EditorAssetRecord& record) {
            return record.assetId == assetId;
        }),
        mod->manifest.editorAssets.end());

    const std::string changedAssetId = assetId;
    refreshModAfterEditorWrite(*mod, std::span<const std::string>(&changedAssetId, 1));
    toggleEditorSelection(assetId);
    appendLog("Removed asset from editor: " + catalogIt->second.filename);
    return true;
}

bool VengeApp::replaceEditorAssetFromFile(const AssetCatalogEntry& asset, const fs::path& filePath) {
    if (asset.type == "mp3") {
        if (toLowerCopy(filePath.extension().string()) != ".mp3") {
            appendLog("Editor replace failed: mp3 assets require an mp3 source for " + asset.filename);
            return false;
        }
    } else if (!isSupportedImageImportExtension(filePath)) {
        appendLog("Editor replace failed: image assets require png, jpg, jpeg, or webp source for " + asset.filename);
        return false;
    }
    return addAssetToEditorFromSource(asset, "import", filePath, "", asset.id);
}

bool VengeApp::importMappedEditorFiles() {
    ModLibraryItem* mod = editorMod();
    if (mod == nullptr) {
        return false;
    }

    bool importedAny = false;
    std::vector<std::string> changedAssetIds;
    for (const auto& item : editorPendingImports_) {
        const auto selectedAssetIds = resolveImportMappingSelectedAssetIds(item);
        if (selectedAssetIds.empty()) {
            continue;
        }
        for (const auto& selectedAssetId : selectedAssetIds) {
            const auto catalogIt = catalogById_.find(selectedAssetId);
            if (catalogIt == catalogById_.end()) {
                continue;
            }
            if (addAssetToEditorFromSource(catalogIt->second, "import", item.filePath, "", selectedAssetId)) {
                changedAssetIds.push_back(selectedAssetId);
                importedAny = true;
            }
        }
    }
    if (importedAny) {
        appendLog("Imported mapped files into editor mod.");
    }
    return importedAny;
}

bool VengeApp::applyGroupsAddToProject() {
    if (groupsAddTargetAssetIds_.empty()) {
        return false;
    }
    if (editorMod() == nullptr) {
        const std::string draftName = std::string(groupsAddProjectNameBuffer_.data());
        if (draftName.empty()) {
            appendLog("Cannot add to project: project name is required.");
            return false;
        }
        if (!createDraftMod(draftName)) {
            appendLog("Failed to create a new draft project from the Groups tab.");
            return false;
        }
    }

    ModLibraryItem* mod = editorMod();
    if (mod == nullptr) {
        return false;
    }

    bool changedAny = false;
    for (const auto& assetId : groupsAddTargetAssetIds_) {
        const auto catalogIt = catalogById_.find(assetId);
        if (catalogIt == catalogById_.end()) {
            continue;
        }
        const auto& asset = catalogIt->second;
        bool changed = false;
        if (groupsAddSourceModeIndex_ == 0) {
            changed = addAssetToEditorFromSource(asset, "base", {}, "", asset.id);
        } else if (groupsAddSourceModeIndex_ == 1) {
            if (groupsAddSelectedModId_.empty()) {
                appendLog("No library mod selected for edited-version add.");
                continue;
            }
            if (const auto sourcePath = resolveSourcePath(asset, groupsAddSelectedModId_); sourcePath.has_value()) {
                changed = addAssetToEditorFromSource(asset, "mod", *sourcePath, groupsAddSelectedModId_, asset.id);
            } else {
                appendLog("Skipped asset because the selected library mod does not contain it: " + asset.filename);
            }
        } else if (groupsAddSourceModeIndex_ == 2) {
            if (groupsAddImportFile_.empty()) {
                appendLog("No import file chosen for Groups add flow.");
                continue;
            }
            changed = addAssetToEditorFromSource(asset, "import", groupsAddImportFile_, "", asset.id);
        }
        changedAny = changedAny || changed;
    }

    if (changedAny) {
        requestedTab_ = MainTab::ModEditor;
        hasPendingTabSwitch_ = true;
        appendLog("Added Groups tab selection to project: " + groupsAddTargetLabel_);
    }
    return changedAny;
}

void VengeApp::requestImportMappedEditorFiles() {
    if (!canStartExclusiveOperation()) {
        return;
    }
    ModLibraryItem* mod = editorMod();
    if (mod == nullptr) {
        return;
    }
    const bool ready = std::all_of(editorPendingImports_.begin(), editorPendingImports_.end(), [&](const EditorImportMappingItem& item) {
        return !resolveImportMappingSelectedAssetIds(item).empty();
    });
    if (!ready) {
        return;
    }

    exclusiveOperationInFlight_ = true;
    loadingState_.editorImport = true;
    beginBlockingOverlay("Importing assets...");
    const std::string modId = mod->manifest.modId;
    const auto pendingImports = editorPendingImports_;
    const auto catalogById = catalogById_;
    struct ImportJob {
        AssetCatalogEntry asset;
        fs::path sourceFile;
        fs::path originalDestination;
        fs::path currentDestination;
    };
    std::vector<ImportJob> jobs;
    for (const auto& item : pendingImports) {
        for (const auto& assetId : resolveImportMappingSelectedAssetIds(item)) {
            const auto assetIt = catalogById.find(assetId);
            if (assetIt == catalogById.end()) {
                continue;
            }
            jobs.push_back(ImportJob{
                assetIt->second,
                item.filePath,
                modsDir_ / modId / "versions" / "working" / "editor_sources" / "assets" / assetIt->second.folder / "1" / assetIt->second.filename,
                modsDir_ / modId / "versions" / "working" / "files" / "assets" / assetIt->second.folder / "1" / assetIt->second.filename,
            });
        }
    }
    enqueueWorkerTask([this, modId, jobs = std::move(jobs)](IWICImagingFactory* factory) {
        std::vector<EditorImportWriteResult> results;
        results.reserve(jobs.size());
        for (const auto& job : jobs) {
            auto result = writeImportedAssetToPathWithFactory(factory, job.asset, job.sourceFile, job.originalDestination);
            if (result.success) {
                fs::create_directories(job.currentDestination.parent_path());
                std::error_code copyError;
                fs::copy_file(job.originalDestination, job.currentDestination, fs::copy_options::overwrite_existing, copyError);
                if (copyError) {
                    result.success = false;
                    result.errorMessage = "Failed to copy imported asset into the project workspace.";
                } else {
                    result.destinationFile = job.currentDestination;
                }
            }
            results.push_back(std::move(result));
        }
        enqueueMainThreadTask([this, modId, results = std::move(results)]() mutable {
            exclusiveOperationInFlight_ = false;
            loadingState_.editorImport = false;
            endBlockingOverlay();

            auto modIt = mods_.find(modId);
            if (modIt == mods_.end()) {
                editorPendingImports_.clear();
                return;
            }

            std::vector<std::string> changedAssetIds;
            std::unordered_set<std::string> changedAssetSet;
            for (const auto& result : results) {
                if (!result.success) {
                    appendLog("Editor import failed for '" + result.sourceFile.filename().string() + "' -> '" + result.assetId + "': " + result.errorMessage);
                    continue;
                }

                if (!catalogById_.contains(result.assetId)) {
                    continue;
                }

                EditorAssetRecord* record = findEditorAssetRecord(modIt->second, result.assetId);
                if (record == nullptr) {
                    modIt->second.manifest.editorAssets.push_back(EditorAssetRecord{
                        result.assetId,
                        "imported",
                        "",
                        result.assetId,
                        makeRuntimeRelative(editorOriginalAssetPath(modIt->second, catalogById_.at(result.assetId))),
                        makeRuntimeRelative(result.destinationFile),
                        0.0f,
                        1.0f,
                        1.0f,
                        0,
                        timestampNow(),
                    });
                } else {
                    record->sourceKind = "imported";
                    record->sourceModId.clear();
                    record->sourceAssetId = result.assetId;
                    record->originalRelativePath = makeRuntimeRelative(editorOriginalAssetPath(modIt->second, catalogById_.at(result.assetId)));
                    record->currentRelativePath = makeRuntimeRelative(result.destinationFile);
                    record->brightness = 0.0f;
                    record->contrast = 1.0f;
                    record->saturation = 1.0f;
                    record->blurRadius = 0;
                    record->updatedAt = timestampNow();
                }

                if (changedAssetSet.insert(result.assetId).second) {
                    changedAssetIds.push_back(result.assetId);
                }
            }

            if (!changedAssetIds.empty()) {
                refreshModAfterEditorWrite(modIt->second, changedAssetIds);
                setEditorSelectionSingle(changedAssetIds.front());
            }
            editorPendingImports_.clear();
        });
    });
}

}  // namespace venge
