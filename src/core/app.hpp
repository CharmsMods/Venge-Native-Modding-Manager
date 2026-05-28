#pragma once

#include <array>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <queue>
#include <span>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "base_asset_store.hpp"
#include "types.hpp"

struct IWICImagingFactory;

namespace venge {

enum class CatalogFilter {
    All = 0,
    Base = 1,
    Mods = 2,
};

enum class MainTab {
    Mods = 0,
    EasyModding = 1,
    ModEditor = 2,
    Catalog = 3,
};

enum class EditorAssetSourceMode {
    Base = 0,
    Mod = 1,
    Color = 2,
};

enum class EditorAssetPickerViewMode {
    Grid = 0,
    List = 1,
};

struct DiffPreviewItem {
    std::string action;
    std::string deployRelativePath;
    std::string sourcePath;
    std::string message;
    bool isWarning = false;
};

struct ModLibraryItem {
    ImportManifest manifest;
    std::filesystem::path rootPath;
    std::unordered_map<std::string, std::unordered_map<std::string, ModAssetVariant>> versionVariantsById;
    std::unordered_map<std::string, ModAssetVariant> variantsByAssetId;
};

struct CatalogCard {
    int assetIndex = -1;
    std::string sourceId;
    std::string title;
    std::string subtitle;
    bool isVariantCard = false;
    bool isAudio = false;
};

struct ModGridCard {
    std::string modId;
    std::string title;
    std::string subtitle;
    std::string thumbnailAssetId;
};

struct EditorImportMappingItem {
    std::filesystem::path filePath;
    std::vector<std::string> selectedAssetIds;
    std::vector<std::string> selectedGroupIds;
    std::vector<std::string> excludedAssetIds;
    std::array<char, 256> searchBuffer{};
};

struct BuiltInAssetGroup {
    std::string id;
    std::string label;
    std::string description;
    std::vector<std::string> assetIds;
    std::vector<std::string> allowedTypes;
};

struct EasyModdingAssetNote {
    std::string assetId;
    std::string title;
    std::string description;
    std::string referenceKey;
};

struct EasyModdingEntry {
    std::string id;
    std::string title;
    std::string badge;
    std::string summary;
    std::string description;
    std::string groupId;
    bool isStandalone = false;
    std::vector<EasyModdingAssetNote> assets;
};

class VengeApp {
public:
    explicit VengeApp(std::filesystem::path executableDir);

    bool initialize();
    void render();
    void shutdown();

private:
    struct HashCacheEntry {
        std::uint64_t size = 0;
        std::int64_t lastModifiedUtc = 0;
        std::string contentHash;
    };

    struct TextureHandle {
        unsigned int textureId = 0;
        int width = 0;
        int height = 0;
    };

    struct AudioPreviewState {
        std::string assetId;
        std::string sourceId;
        std::filesystem::path filePath;
        bool isPlaying = false;
    };

    struct EditableImageData {
        int width = 0;
        int height = 0;
        std::vector<std::uint8_t> pixels;
        std::string containerType;
    };

    struct DecodedTextureData {
        int width = 0;
        int height = 0;
        std::vector<std::uint8_t> pixels;
    };

    struct EditorImportWriteResult {
        std::string assetId;
        std::filesystem::path sourceFile;
        std::filesystem::path destinationFile;
        bool success = false;
        std::string errorMessage;
    };

    struct EditorEditSettings {
        float brightness = 0.0f;
        float contrast = 1.0f;
        float saturation = 1.0f;
        int blurRadius = 0;
    };

    struct EditorEditItem {
        std::string assetId;
        std::filesystem::path filePath;
        std::filesystem::path outputPath;
        EditableImageData originalImage;
    };

    struct PreviewBuildResult {
        std::vector<DiffPreviewItem> preview;
        std::unordered_map<std::string, HashCacheEntry> hashCache;
    };

    struct ApplyProfileResult {
        bool success = false;
        std::vector<DiffPreviewItem> preview;
        DeploymentRecord deploymentRecord;
        std::unordered_map<std::string, HashCacheEntry> hashCache;
        std::vector<std::string> logs;
    };

    struct CleanResetResult {
        bool success = false;
        DeploymentRecord deploymentRecord;
        std::unordered_map<std::string, HashCacheEntry> hashCache;
        std::vector<DiffPreviewItem> preview;
        std::vector<std::string> logs;
    };

    struct CleanLoadResult {
        bool success = false;
        DeploymentRecord deploymentRecord;
        std::unordered_map<std::string, HashCacheEntry> hashCache;
        std::vector<std::string> logs;
        std::string errorMessage;
    };

    struct LoadingState {
        bool appStartup = true;
        bool deployPreview = false;
        bool catalogDetail = false;
        bool editorDetail = false;
        bool editorImport = false;
        bool editorImagePreview = false;
        bool editorImageApply = false;
        bool deployApply = false;
        bool deployReset = false;
    };

    std::filesystem::path runtimeRoot_;
    std::filesystem::path assetsBaseDir_;
    std::filesystem::path modsDir_;
    std::filesystem::path dataDir_;
    std::filesystem::path easyModdingRefsDir_;
    std::vector<std::filesystem::path> deployRoots_;
    BaseAssetStore baseAssetStore_;

    std::vector<AssetCatalogEntry> catalog_;
    std::unordered_map<std::string, AssetCatalogEntry> catalogById_;
    std::unordered_map<std::string, std::vector<ModAssetVariant>> variantsByAssetId_;
    std::unordered_map<std::string, ModLibraryItem> mods_;
    std::unordered_map<std::string, std::string> activeProfile_;
    std::unordered_map<std::string, HashCacheEntry> hashCache_;
    DeploymentRecord deploymentRecord_;
    std::vector<DiffPreviewItem> diffPreview_;
    std::vector<std::string> logLines_;
    std::unordered_map<std::string, TextureHandle> thumbnailCache_;
    std::optional<TextureHandle> detailTexture_;
    std::string detailTextureKey_;
    AudioPreviewState audioPreview_;
    IWICImagingFactory* imagingFactory_ = nullptr;

    int selectedAssetIndex_ = -1;
    std::vector<std::string> catalogSelectedAssetIds_;
    CatalogFilter activeFilter_ = CatalogFilter::All;
    std::unordered_set<std::string> filterModIds_;
    std::string selectedModId_;
    bool previewDirty_ = true;
    bool expandVariantsInAll_ = false;
    bool showJpgAssets_ = true;
    bool showPngAssets_ = true;
    bool showMp3Assets_ = true;
    bool editorShowJpgAssets_ = true;
    bool editorShowPngAssets_ = true;
    bool editorShowMp3Assets_ = true;
    std::string detailsPreviewAssetId_;
    std::string detailsPreviewSourceId_;
    bool openImportNamePopup_ = false;
    bool openRenamePopup_ = false;
    bool openCreateModPopup_ = false;
    bool openEditorAssetPickerPopup_ = false;
    bool openEditorImportMappingPopup_ = false;
    bool openEditorSavePopup_ = false;
    bool openEditorImageEditPopup_ = false;
    bool openEditorColorTexturePopup_ = false;
    bool closeEditorImageEditPopupRequested_ = false;
    bool openEditorDeleteConfirmPopup_ = false;
    bool openEditorLoadConfirmPopup_ = false;
    bool openFullCleanConfirmPopup_ = false;
    bool openGroupsAddPopup_ = false;
    bool showMoreWindow_ = false;
    std::filesystem::path pendingImportFolder_;
    MainTab requestedTab_ = MainTab::Mods;
    bool hasPendingTabSwitch_ = false;
    std::string editorOpenModId_;
    std::vector<std::string> editorSelectedAssetIds_;
    std::string editorFocusedAssetId_;
    std::string editorSelectionAnchorAssetId_;
    EditorAssetSourceMode editorAssetSourceMode_ = EditorAssetSourceMode::Base;
    EditorAssetPickerViewMode editorPickerViewMode_ = EditorAssetPickerViewMode::Grid;
    std::string editorSourceModId_;
    std::unordered_set<std::string> editorPickerSelectedAssetIds_;
    std::unordered_set<std::string> editorPickerSelectedGroupIds_;
    std::unordered_set<std::string> editorPickerExcludedAssetIds_;
    std::vector<EditorImportMappingItem> editorPendingImports_;
    std::unordered_set<std::string> editorWorkspaceFilterGroupIds_;
    std::vector<std::string> editorColorTargetAssetIds_;
    std::array<float, 4> editorColorRgba_{{1.0f, 1.0f, 1.0f, 1.0f}};
    std::string editorPendingSaveModId_;
    std::string editorPendingLoadModId_;
    std::vector<std::string> pendingEditorDeleteAssetIds_;
    bool editorLoadAfterSave_ = false;
    bool editorPendingLinkedToMod_ = false;
    std::string editorPendingLinkedParentModId_;
    EditorEditSettings editorEditSettings_;
    std::vector<EditorEditItem> editorEditItems_;
    int editorEditPreviewIndex_ = 0;
    bool editorEditPreviewDirty_ = false;
    std::optional<TextureHandle> editorPreviewTexture_;
    std::string editorPreviewTextureKey_;
    LoadingState loadingState_;
    bool blockingOverlayVisible_ = false;
    std::string blockingOverlayMessage_ = "Working...";
    bool startupLoadQueued_ = false;
    bool exclusiveOperationInFlight_ = false;
    bool deployPreviewInFlight_ = false;
    std::unordered_set<std::string> thumbnailRequestedKeys_;
    std::unordered_set<std::string> thumbnailFailedKeys_;
    std::unordered_set<std::string> detailFailedKeys_;
    std::string detailTextureRequestedKey_;
    std::string editorPreviewRequestedKey_;
    std::uint64_t detailTextureGeneration_ = 0;
    std::uint64_t editorPreviewGeneration_ = 0;
    std::uint64_t deployPreviewGeneration_ = 0;

    std::mutex workerQueueMutex_;
    std::condition_variable workerQueueCv_;
    std::queue<std::function<void(IWICImagingFactory*)>> workerQueue_;
    std::mutex mainThreadQueueMutex_;
    std::queue<std::function<void()>> mainThreadQueue_;
    std::vector<std::thread> workerThreads_;
    bool workerStopRequested_ = false;

    std::array<char, 256> searchBuffer_{};
    std::array<char, 256> renameBuffer_{};
    std::array<char, 256> importNameBuffer_{};
    std::array<char, 256> createModNameBuffer_{};
    std::array<char, 256> editorPickerSearchBuffer_{};
    std::vector<BuiltInAssetGroup> builtInAssetGroups_;
    std::vector<EasyModdingEntry> easyModdingEntries_;
    std::string selectedEasyModdingEntryId_;
    std::vector<std::string> groupsAddTargetAssetIds_;
    std::string groupsAddTargetLabel_;
    std::string groupsAddSelectedModId_;
    std::filesystem::path groupsAddImportFile_;
    std::array<char, 256> groupsAddProjectNameBuffer_{};
    int groupsAddSourceModeIndex_ = 0;
    bool groupsLightboxVisible_ = false;
    bool groupsLightboxClosing_ = false;
    float groupsLightboxAlpha_ = 0.0f;
    std::string groupsLightboxTitle_;
    std::optional<TextureHandle> groupsLightboxTexture_;

    bool loadCatalog();
    bool loadMods();
    bool loadProfile();
    bool loadHashCache();
    bool loadDeploymentRecord();
    bool saveProfile() const;
    bool saveHashCache() const;
    bool saveDeploymentRecord() const;
    bool saveManifest(const ModLibraryItem& mod) const;

    void ensureRuntimeLayout();
    void appendLog(const std::string& message);
    void flushLogsToDisk() const;
    void startWorkers();
    void stopWorkers();
    void enqueueWorkerTask(std::function<void(IWICImagingFactory*)> task);
    void enqueueMainThreadTask(std::function<void()> task);
    void drainMainThreadQueue();
    void requestStartupLoad();
    void requestDeployPreviewRefresh();
    void requestApplyActiveProfile();
    void requestFullCleanReset();
    void requestImportMappedEditorFiles();
    void requestEditorImagePreview();
    void requestApplyEditorImageEdits();
    void beginBlockingOverlay(std::string message);
    void endBlockingOverlay();
    void renderBlockingOverlay();
    bool canStartExclusiveOperation() const;

    void rebuildVariantIndex();
    void rebuildEffectiveVariantsForMod(ModLibraryItem& mod);
    void scanVersionVariants(ModLibraryItem& mod, const ModVersionManifest& version);
    void validateFixedPath();

    void renderCatalogTab();
    void renderEasyModdingTab();
    void renderModEditorTab();
    void renderModsTab();
    void renderDeployTab();
    void renderLogsTab();
    void renderMoreWindow();
    void renderCatalogGrid(const std::vector<CatalogCard>& cards);
    void renderCatalogDetails();
    void renderModImportPopup();
    void renderModRenamePopup();
    void renderCreateModPopup();
    void renderEditorAssetPickerPopup();
    void renderEditorImportMappingPopup();
    void renderEditorSavePopup();
    void renderEditorImageEditPopup();
    void renderEditorColorTexturePopup();
    void renderEditorDeleteConfirmPopup();
    void renderEditorLoadConfirmPopup();
    void renderFullCleanConfirmPopup();
    void renderGroupsAddPopup();
    void renderGroupsImageLightbox();

    std::vector<int> buildFilteredCatalogIndices() const;
    std::vector<CatalogCard> buildCatalogCards() const;
    std::vector<ModGridCard> buildModGridCards() const;
    std::vector<const AssetCatalogEntry*> buildEditorAvailableAssets() const;
    std::vector<std::string> buildEditorDisplayedAssetIds() const;
    void initializeBuiltInAssetGroups();
    void initializeEasyModdingEntries();
    const BuiltInAssetGroup* findBuiltInAssetGroup(const std::string& groupId) const;
    std::vector<const BuiltInAssetGroup*> matchingBuiltInGroupsForTypes(std::span<const std::string> allowedTypes) const;
    std::vector<std::string> eligibleEditorPickerAssetIds() const;
    std::vector<std::string> resolveEditorPickerSelectedAssetIds() const;
    std::vector<std::string> resolveImportMappingSelectedAssetIds(const EditorImportMappingItem& item) const;
    std::vector<std::string> resolveAssetIdsForGroups(
        std::span<const std::string> groupIds,
        std::span<const std::string> allowedTypes,
        std::span<const std::string> eligibleAssetIds = {}) const;
    void pruneExcludedAssetIds(
        std::vector<std::string>& excludedAssetIds,
        std::span<const std::string> selectedGroupIds,
        std::span<const std::string> allowedTypes,
        std::span<const std::string> eligibleAssetIds = {}) const;
    std::string selectedSourceForAsset(const std::string& assetId) const;
    void setSelectedSourceForAsset(const std::string& assetId, const std::string& sourceId);
    std::string sourceDisplayName(const std::string& sourceId) const;
    bool isSourceAvailable(const AssetCatalogEntry& asset, const std::string& sourceId) const;
    std::string resolvedPreviewSourceForAsset(const AssetCatalogEntry& asset) const;
    std::optional<std::filesystem::path> resolveSourcePath(const AssetCatalogEntry& asset, const std::string& sourceId) const;
    std::optional<std::string> firstPreviewAssetIdForMod(const std::string& modId) const;
    std::string detectImportType(const std::filesystem::path& folderPath) const;
    const ModVersionManifest* findVersion(const ImportManifest& manifest, const std::string& versionId) const;
    ModVersionManifest* findVersion(ImportManifest& manifest, const std::string& versionId);
    std::filesystem::path versionRootPath(const ModLibraryItem& mod, const ModVersionManifest& version) const;
    std::filesystem::path versionFilesRoot(const ModLibraryItem& mod, const ModVersionManifest& version) const;
    ModLibraryItem* editorMod();
    const ModLibraryItem* editorMod() const;
    const ModVersionManifest* editorVersion(const ModLibraryItem& mod) const;
    std::filesystem::path editorFilesRoot(const ModLibraryItem& mod) const;
    std::filesystem::path editorAssetPath(const ModLibraryItem& mod, const AssetCatalogEntry& asset) const;
    std::filesystem::path editorOriginalAssetPath(const ModLibraryItem& mod, const AssetCatalogEntry& asset) const;
    EditorAssetRecord* findEditorAssetRecord(ModLibraryItem& mod, const std::string& assetId);
    const EditorAssetRecord* findEditorAssetRecord(const ModLibraryItem& mod, const std::string& assetId) const;
    bool writeBaseAssetToPath(const AssetCatalogEntry& asset, const std::filesystem::path& destination) const;
    bool writeImportedAssetToPath(const AssetCatalogEntry& asset, const std::filesystem::path& sourcePath, const std::filesystem::path& destination) const;
    EditorImportWriteResult writeImportedAssetToPathWithFactory(
        IWICImagingFactory* factory,
        const AssetCatalogEntry& asset,
        const std::filesystem::path& sourcePath,
        const std::filesystem::path& destination) const;
    bool refreshModAfterEditorWrite(ModLibraryItem& mod, std::span<const std::string> changedAssetIds = {});
    void setCatalogSelectionSingle(const std::string& assetId, const std::string& sourceId);
    void toggleCatalogSelection(const std::string& assetId, const std::string& sourceId);
    bool isCatalogAssetSelected(const std::string& assetId) const;
    void setEditorSelectionSingle(const std::string& assetId);
    void setEditorSelectionRange(const std::vector<std::string>& orderedAssetIds, const std::string& targetAssetId);
    void toggleEditorSelection(const std::string& assetId);
    bool isEditorAssetSelected(const std::string& assetId) const;
    std::vector<std::string> selectedEditableImageAssetIds() const;

    std::optional<FingerprintRecord> fingerprintFile(const std::filesystem::path& path, const std::string& logicalPath);
    std::optional<FingerprintRecord> fingerprintFileWithCache(
        const std::filesystem::path& path,
        const std::string& logicalPath,
        std::unordered_map<std::string, HashCacheEntry>& hashCache) const;
    std::string hashFileSha256(const std::filesystem::path& path) const;
    std::optional<TextureHandle> loadTextureFromImage(const std::filesystem::path& path, int maxDimension);
    std::optional<TextureHandle> loadTextureFromMemory(std::span<const std::uint8_t> bytes, int maxDimension);
    std::optional<TextureHandle> loadTextureFromPixels(const EditableImageData& image, int maxDimension);
    std::optional<EditableImageData> loadEditableImage(const std::filesystem::path& path) const;
    std::optional<EditableImageData> loadEditableImageWithFactory(IWICImagingFactory* factory, const std::filesystem::path& path) const;
    std::optional<EditableImageData> loadEditableImageWithGdiplus(const std::filesystem::path& path) const;
    bool saveEditableImage(const std::filesystem::path& path, const EditableImageData& image) const;
    bool saveEditableImageWithFactory(IWICImagingFactory* factory, const std::filesystem::path& path, const EditableImageData& image) const;
    bool saveEditableImageWithGdiplus(const std::filesystem::path& path, const EditableImageData& image) const;
    std::optional<DecodedTextureData> decodeTextureFileWithFactory(IWICImagingFactory* factory, const std::filesystem::path& path, int maxDimension) const;
    std::optional<DecodedTextureData> decodeTextureMemoryWithFactory(IWICImagingFactory* factory, std::span<const std::uint8_t> bytes, int maxDimension) const;
    EditableImageData applyEditorImageAdjustments(const EditableImageData& source, const EditorEditSettings& settings) const;
    const TextureHandle* ensureThumbnailTexture(const AssetCatalogEntry& asset, const std::string& sourceId);
    const TextureHandle* ensureDetailTexture(const AssetCatalogEntry& asset, const std::string& sourceId);
    void releaseTexture(unsigned int textureId) const;
    void invalidatePreviewForSourcePath(const std::filesystem::path& sourcePath);
    void invalidatePreviewForAssetSource(const AssetCatalogEntry& asset, const std::string& sourceId);
    void invalidatePreviewForEditorAssets(const std::string& modId, std::span<const std::string> assetIds);
    void clearPreviewCaches();
    void clearEditorPreviewTexture();
    bool startAudioPreview(const AssetCatalogEntry& asset, const std::string& sourceId);
    void stopAudioPreview();

    bool importModFolder(const std::filesystem::path& folderPath, const std::string& displayName, const std::string& importTypeHint);
    bool importReplacementForAsset(const AssetCatalogEntry& asset, const std::filesystem::path& filePath);
    bool exportSelectedCatalogAssets();
    bool ensureWorkingCopy(const std::string& modId);
    bool createDraftMod(const std::string& displayName);
    bool openModInEditor(const std::string& modId);
    bool addAssetToEditorFromSource(const AssetCatalogEntry& asset, const std::string& sourceKind, const std::filesystem::path& sourcePath, const std::string& sourceModId, const std::string& sourceAssetId);
    bool addColorAssetToEditor(const AssetCatalogEntry& asset, const std::array<float, 4>& rgba);
    bool removeAssetFromEditor(const std::string& assetId);
    bool replaceEditorAssetFromFile(const AssetCatalogEntry& asset, const std::filesystem::path& filePath);
    bool importMappedEditorFiles();
    bool applyGroupsAddToProject();
    void openGroupsAddFlow(const std::string& label, std::vector<std::string> assetIds);
    void openEditorColorTextureFlow(std::vector<std::string> assetIds);
    void openGroupsLightboxForReference(const BaseAssetStore::EmbeddedReferenceImageEntry& imageEntry, const std::string& title);
    void openGroupsLightboxForBase(const AssetCatalogEntry& asset, const std::string& title);
    bool loadEditorModToClient();
    bool loadLibraryModToClient(const std::string& modId);
    bool loadEasyModdingWhiteProbe(const std::string& entryId);
    bool loadEasyModdingWhiteProbeAsset(const std::string& assetId, const std::string& label);
    bool finalizeEditorSave();
    bool removeMod(const std::string& modId);
    bool renameMod(const std::string& modId, const std::string& newName);

    std::vector<DiffPreviewItem> buildPreview();
    PreviewBuildResult buildPreviewWithState(
        const std::vector<AssetCatalogEntry>& catalog,
        const std::unordered_map<std::string, std::vector<ModAssetVariant>>& variantsByAssetId,
        const std::unordered_map<std::string, std::string>& activeProfile,
        const DeploymentRecord& deploymentRecord,
        std::unordered_map<std::string, HashCacheEntry> hashCache) const;
    ApplyProfileResult applyActiveProfileWithState(
        const std::vector<AssetCatalogEntry>& catalog,
        const std::unordered_map<std::string, std::vector<ModAssetVariant>>& variantsByAssetId,
        const std::unordered_map<std::string, std::string>& activeProfile,
        const DeploymentRecord& deploymentRecord,
        std::unordered_map<std::string, HashCacheEntry> hashCache,
        const std::vector<std::filesystem::path>& deployRoots) const;
    CleanLoadResult loadModCleanlyWithState(
        const ModLibraryItem& mod,
        const std::unordered_map<std::string, AssetCatalogEntry>& catalogById,
        std::unordered_map<std::string, HashCacheEntry> hashCache,
        const std::vector<std::filesystem::path>& deployRoots) const;
    CleanLoadResult loadEasyModdingWhiteProbeWithState(
        const EasyModdingEntry& entry,
        std::unordered_map<std::string, AssetCatalogEntry> catalogById,
        std::unordered_map<std::string, HashCacheEntry> hashCache,
        const std::vector<std::filesystem::path>& deployRoots,
        IWICImagingFactory* factory) const;
    CleanResetResult fullCleanResetWithState(
        const DeploymentRecord& deploymentRecord,
        std::unordered_map<std::string, HashCacheEntry> hashCache,
        const std::vector<std::filesystem::path>& deployRoots) const;
    bool applyActiveProfile();
    bool fullCleanReset();

    std::filesystem::path absolutePathFromRuntimeRelative(const std::string& relativePath) const;
    std::filesystem::path deployResourceSwapperRootFor(const std::filesystem::path& deployRoot) const;
    std::filesystem::path deployAssetsRootFor(const std::filesystem::path& deployRoot) const;
    std::string makeRuntimeRelative(const std::filesystem::path& absolutePath) const;
    std::string timestampNow() const;
    std::string makeModId(const std::string& seed) const;

    std::optional<std::pair<std::string, std::string>> parseAssetIdentityFromPath(const std::filesystem::path& path) const;
    std::optional<std::string> assetIdFromFolderAndFilename(const std::string& folder, const std::string& filename) const;
    bool writeWhiteProbeAssetToPath(const AssetCatalogEntry& asset, const std::filesystem::path& destination, IWICImagingFactory* factory) const;
    std::optional<std::filesystem::path> materializeEmbeddedBaseAudio(const AssetCatalogEntry& asset) const;
};

}  // namespace venge
