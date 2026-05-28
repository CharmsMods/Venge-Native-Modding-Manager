#include "app.hpp"

#include <Windows.h>
#include <bcrypt.h>
#include <glad/gl.h>
#include <imgui.h>
#include <mmsystem.h>
#include <wincodec.h>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <optional>
#include <queue>
#include <set>
#include <sstream>
#include <thread>

#include <nlohmann/json.hpp>

#include "platform/dialogs.hpp"

#pragma comment(lib, "bcrypt.lib")

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace venge {

namespace {

constexpr const char* kCatalogFileName = "catalog.json";
constexpr const char* kProfileFileName = "active_profile.json";
constexpr const char* kHashCacheFileName = "hash_cache.json";
constexpr const char* kDeploymentFileName = "deployment_record.json";
constexpr const char* kLogFileName = "logs.txt";
constexpr const char* kWorkspaceModId = "workspace";
constexpr wchar_t kAudioPreviewAlias[] = L"venge_preview_audio";
constexpr const char* kIconGridView = "\xEE\xA6\xB0";
constexpr const char* kIconListView = "\xEE\x89\x81";

template <typename T>
void safeRelease(T*& value) {
    if (value != nullptr) {
        value->Release();
        value = nullptr;
    }
}

std::int64_t fileTimeToUnixSeconds(const fs::file_time_type& fileTime) {
    const auto translated = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        fileTime - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
    return std::chrono::duration_cast<std::chrono::seconds>(translated.time_since_epoch()).count();
}

std::string toLowerCopy(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

bool isV1FileExtension(const fs::path& path) {
    const std::string ext = toLowerCopy(path.extension().string());
    return ext == ".png" || ext == ".jpg" || ext == ".mp3";
}

bool isSupportedImageImportExtension(const fs::path& path) {
    const std::string ext = toLowerCopy(path.extension().string());
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".webp";
}

bool isSupportedEditorImportExtension(const fs::path& path) {
    return isSupportedImageImportExtension(path) || toLowerCopy(path.extension().string()) == ".mp3";
}

bool isImageAssetType(const std::string& type) {
    return type == "png" || type == "jpg";
}

std::wstring toWide(const std::string& text) {
    if (text.empty()) {
        return {};
    }
    const int required = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    std::wstring result(static_cast<std::size_t>(required), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, result.data(), required);
    if (!result.empty() && result.back() == L'\0') {
        result.pop_back();
    }
    return result;
}

std::string truncateLabel(const std::string& text, std::size_t maxLength) {
    if (text.size() <= maxLength) {
        return text;
    }
    if (maxLength <= 3) {
        return text.substr(0, maxLength);
    }
    return text.substr(0, maxLength - 3) + "...";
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

bool saveJsonValue(const fs::path& path, const json& payload) {
    fs::create_directories(path.parent_path());
    std::ofstream stream(path);
    if (!stream.is_open()) {
        return false;
    }
    stream << payload.dump(2);
    return true;
}

std::string joinLines(const std::vector<std::string>& lines) {
    std::ostringstream stream;
    for (const auto& line : lines) {
        stream << line << '\n';
    }
    return stream.str();
}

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

std::uint8_t clampByte(float value) {
    return static_cast<std::uint8_t>(std::clamp(value, 0.0f, 255.0f));
}

void centerCursorForWidth(float width) {
    const float available = ImGui::GetContentRegionAvail().x;
    if (available > width) {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (available - width) * 0.5f);
    }
}

void renderCenteredEmptyState(const char* title, const char* body, float verticalBias = 0.28f) {
    const ImVec2 available = ImGui::GetContentRegionAvail();
    const float cardWidth = std::min(available.x - 24.0f, 520.0f);
    const float cardHeight = 152.0f;
    const float startX = ImGui::GetCursorPosX() + std::max(0.0f, (available.x - cardWidth) * 0.5f);
    const float startY = ImGui::GetCursorPosY() + std::max(12.0f, (available.y - cardHeight) * verticalBias);
    ImGui::SetCursorPos(ImVec2(startX, startY));
    ImGui::BeginChild(title, ImVec2(cardWidth, cardHeight), false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::Dummy(ImVec2(0.0f, 18.0f));
    const float titleWidth = ImGui::CalcTextSize(title).x;
    centerCursorForWidth(titleWidth);
    ImGui::TextColored(ImVec4(0.58f, 0.63f, 0.63f, 1.0f), "%s", title);
    ImGui::Dummy(ImVec2(0.0f, 6.0f));
    const float bodyWidth = std::min(cardWidth - 40.0f, 380.0f);
    centerCursorForWidth(bodyWidth);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + bodyWidth);
    ImGui::TextDisabled("%s", body);
    ImGui::PopTextWrapPos();
    ImGui::EndChild();
}

void drawSpinner(const char* label, float radius, float thickness, ImU32 color) {
    (void)label;
    const float pi = 3.14159265f;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 size((radius * 2.0f) + 8.0f, (radius * 2.0f) + 8.0f);
    ImGui::Dummy(size);
    const float time = static_cast<float>(ImGui::GetTime());
    const int numSegments = 28;
    const int start = std::abs(static_cast<int>(std::sin(time * 1.8f) * (numSegments - 5)));
    const float aMin = pi * 2.0f * static_cast<float>(start) / static_cast<float>(numSegments);
    const float aMax = pi * 2.0f * static_cast<float>(numSegments - 3) / static_cast<float>(numSegments);
    const ImVec2 center(pos.x + size.x * 0.5f, pos.y + size.y * 0.5f);
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->PathClear();
    for (int i = 0; i < numSegments; ++i) {
        const float a = aMin + (static_cast<float>(i) / static_cast<float>(numSegments)) * (aMax - aMin);
        drawList->PathLineTo(ImVec2(center.x + std::cos(a + time * 8.0f) * radius, center.y + std::sin(a + time * 8.0f) * radius));
    }
    drawList->PathStroke(color, false, thickness);
}

}  // namespace

VengeApp::VengeApp(fs::path executableDir)
    : runtimeRoot_(std::move(executableDir)),
      assetsBaseDir_(runtimeRoot_ / "assets" / "base"),
      modsDir_(runtimeRoot_ / "assets" / "mods"),
      dataDir_(runtimeRoot_ / "data"),
      easyModdingRefsDir_(runtimeRoot_.parent_path().parent_path().parent_path() / "easy_modding_refs") {
    const char* userProfile = std::getenv("USERPROFILE");
    if (userProfile != nullptr) {
        deployRoots_.push_back(fs::path(userProfile) / "Documents" / "Venge Client");
        const fs::path oneDriveRoot = fs::path(userProfile) / "OneDrive" / "Documents" / "Venge Client";
        if (oneDriveRoot != deployRoots_.front()) {
            deployRoots_.push_back(oneDriveRoot);
        }
    } else {
        deployRoots_.push_back(fs::current_path() / "Venge Client");
    }
}

bool VengeApp::initialize() {
    ensureRuntimeLayout();
    validateFixedPath();
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&imagingFactory_)))) {
        appendLog("Failed to initialize Windows Imaging Component.");
    }
    std::string baseStoreError;
    if (!baseAssetStore_.initialize(GetModuleHandleW(nullptr), assetsBaseDir_, &baseStoreError)) {
        appendLog(baseStoreError.empty() ? "Failed to initialize embedded base asset store." : baseStoreError);
    } else {
        appendLog("Embedded base texture store initialized.");
    }
    startWorkers();
    requestStartupLoad();
    return true;
}

void VengeApp::shutdown() {
    stopWorkers();
    stopAudioPreview();
    clearPreviewCaches();
    safeRelease(imagingFactory_);
    saveProfile();
    saveHashCache();
    saveDeploymentRecord();
    flushLogsToDisk();
}

void VengeApp::ensureRuntimeLayout() {
    fs::create_directories(assetsBaseDir_);
    fs::create_directories(modsDir_);
    fs::create_directories(dataDir_);
    fs::create_directories(easyModdingRefsDir_);
    const fs::path readmePath = easyModdingRefsDir_ / "README.txt";
    if (!fs::exists(readmePath)) {
        std::ofstream stream(readmePath);
        if (stream.is_open()) {
            stream << "Drop curated Easy Modding gameplay reference PNG screenshots here.\n";
            stream << "These files are intended to be embedded in a future build pass so the Easy Modding tab can show them for everyone.\n";
        }
    }
}

void VengeApp::validateFixedPath() {
    std::vector<fs::path> uniqueRoots;
    for (const auto& root : deployRoots_) {
        if (std::find(uniqueRoots.begin(), uniqueRoots.end(), root) == uniqueRoots.end()) {
            uniqueRoots.push_back(root);
        }
    }
    deployRoots_ = std::move(uniqueRoots);
    if (deployRoots_.empty()) {
        deployRoots_.push_back(fs::current_path() / "Venge Client");
    }
}

bool VengeApp::loadCatalog() {
    catalog_.clear();
    catalogById_.clear();

    const fs::path catalogPath = dataDir_ / kCatalogFileName;
    if (!loadJsonFile(catalogPath, catalog_)) {
        const auto embeddedCatalog = baseAssetStore_.embeddedCatalogBytes();
        if (!embeddedCatalog.has_value()) {
            appendLog("Failed to load catalog.json.");
            return false;
        }
        try {
            catalog_ = json::parse(std::string(reinterpret_cast<const char*>(embeddedCatalog->data()), embeddedCatalog->size())).get<std::vector<AssetCatalogEntry>>();
            appendLog("Loaded embedded catalog from the EXE.");
        } catch (const std::exception& ex) {
            appendLog(std::string("Failed to parse embedded catalog: ") + ex.what());
            return false;
        }
    }

    for (std::size_t index = 0; index < catalog_.size(); ++index) {
        const auto& entry = catalog_[index];
        catalogById_[entry.id] = entry;
    }

    initializeBuiltInAssetGroups();
    initializeEasyModdingEntries();

    if (!catalog_.empty() && selectedAssetIndex_ < 0) {
        setCatalogSelectionSingle(catalog_.front().id, "base");
    }

    appendLog("Loaded catalog entries: " + std::to_string(catalog_.size()));
    return true;
}

bool VengeApp::loadMods() {
    mods_.clear();
    variantsByAssetId_.clear();

    if (!fs::exists(modsDir_)) {
        return true;
    }

    for (const auto& modEntry : fs::directory_iterator(modsDir_)) {
        if (!modEntry.is_directory()) {
            continue;
        }

        const fs::path modRoot = modEntry.path();
        const fs::path manifestPath = modRoot / "manifest.json";
        ImportManifest manifest{};
        if (fs::exists(manifestPath)) {
            loadJsonFile(manifestPath, manifest);
        } else {
            manifest.modId = modRoot.filename().string();
            manifest.displayName = manifest.modId;
            manifest.originalImportType = "unknown";
            manifest.importedAt = timestampNow();
            manifest.rootImportId = manifest.modId;
            manifest.effectiveVersionId = "original";
            manifest.versions.push_back(ModVersionManifest{
                "original",
                "",
                "original",
                true,
                manifest.importedAt,
                ".",
                {},
            });
        }

        ModLibraryItem mod{};
        mod.manifest = manifest;
        mod.rootPath = modRoot;

        for (const auto& version : mod.manifest.versions) {
            scanVersionVariants(mod, version);
        }
        rebuildEffectiveVariantsForMod(mod);
        saveManifest(mod);
        mods_[manifest.modId] = mod;
    }

    rebuildVariantIndex();
    appendLog("Loaded mods: " + std::to_string(mods_.size()));
    return true;
}

bool VengeApp::loadProfile() {
    activeProfile_.clear();
    std::vector<ActiveProfileEntry> entries;
    if (!loadJsonFile(dataDir_ / kProfileFileName, entries)) {
        appendLog("No active profile file found; starting with base selections.");
        return false;
    }

    for (const auto& entry : entries) {
        activeProfile_[entry.assetId] = entry.selectedSource;
    }
    appendLog("Loaded active profile entries: " + std::to_string(activeProfile_.size()));
    return true;
}

bool VengeApp::loadHashCache() {
    hashCache_.clear();
    json payload;
    const fs::path path = dataDir_ / kHashCacheFileName;
    if (!fs::exists(path)) {
        appendLog("No hash cache found yet.");
        return false;
    }

    std::ifstream stream(path);
    if (!stream.is_open()) {
        appendLog("Failed to open hash cache.");
        return false;
    }
    stream >> payload;
    if (!payload.is_array()) {
        return false;
    }

    for (const auto& item : payload) {
        const std::string key = item.value("path", "");
        if (key.empty()) {
            continue;
        }
        hashCache_[key] = HashCacheEntry{
            item.value("size", 0ULL),
            item.value("lastModifiedUtc", 0LL),
            item.value("contentHash", std::string{}),
        };
        hashCache_[key].contentHash = item.value("contentHash", "");
    }
    appendLog("Loaded hash cache entries: " + std::to_string(hashCache_.size()));
    return true;
}

bool VengeApp::loadDeploymentRecord() {
    const bool loaded = loadJsonFile(dataDir_ / kDeploymentFileName, deploymentRecord_);
    if (!loaded) {
        deploymentRecord_ = {};
        appendLog("No deployment record found yet.");
        return false;
    }
    appendLog("Loaded deployment record items: " + std::to_string(deploymentRecord_.files.size()));
    return true;
}

bool VengeApp::saveProfile() const {
    std::vector<ActiveProfileEntry> entries;
    entries.reserve(activeProfile_.size());
    for (const auto& [assetId, selectedSource] : activeProfile_) {
        entries.push_back(ActiveProfileEntry{assetId, selectedSource});
    }
    std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) { return a.assetId < b.assetId; });
    return saveJsonFile(dataDir_ / kProfileFileName, entries);
}

bool VengeApp::saveHashCache() const {
    json payload = json::array();
    for (const auto& [path, entry] : hashCache_) {
        payload.push_back(
            {
                {"path", path},
                {"size", entry.size},
                {"lastModifiedUtc", entry.lastModifiedUtc},
                {"contentHash", entry.contentHash},
            });
    }
    return saveJsonValue(dataDir_ / kHashCacheFileName, payload);
}

bool VengeApp::saveDeploymentRecord() const {
    return saveJsonFile(dataDir_ / kDeploymentFileName, deploymentRecord_);
}

bool VengeApp::saveManifest(const ModLibraryItem& mod) const {
    return saveJsonFile(mod.rootPath / "manifest.json", mod.manifest);
}

void VengeApp::appendLog(const std::string& message) {
    logLines_.push_back("[" + timestampNow() + "] " + message);
}

void VengeApp::startWorkers() {
    workerStopRequested_ = false;
    const unsigned int requestedWorkers = std::max(2u, std::thread::hardware_concurrency() > 2 ? 2u : 1u);
    for (unsigned int index = 0; index < requestedWorkers; ++index) {
        workerThreads_.emplace_back([this]() {
            CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            IWICImagingFactory* workerFactory = nullptr;
            CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&workerFactory));

            while (true) {
                std::function<void(IWICImagingFactory*)> task;
                {
                    std::unique_lock lock(workerQueueMutex_);
                    workerQueueCv_.wait(lock, [this]() { return workerStopRequested_ || !workerQueue_.empty(); });
                    if (workerStopRequested_ && workerQueue_.empty()) {
                        break;
                    }
                    task = std::move(workerQueue_.front());
                    workerQueue_.pop();
                }
                if (task) {
                    task(workerFactory);
                }
            }

            safeRelease(workerFactory);
            CoUninitialize();
        });
    }
}

void VengeApp::stopWorkers() {
    {
        std::scoped_lock lock(workerQueueMutex_);
        workerStopRequested_ = true;
    }
    workerQueueCv_.notify_all();
    for (auto& worker : workerThreads_) {
        if (worker.joinable()) {
            worker.join();
        }
    }
    workerThreads_.clear();
    {
        std::scoped_lock lock(workerQueueMutex_);
        while (!workerQueue_.empty()) {
            workerQueue_.pop();
        }
    }
    {
        std::scoped_lock lock(mainThreadQueueMutex_);
        while (!mainThreadQueue_.empty()) {
            mainThreadQueue_.pop();
        }
    }
}

void VengeApp::enqueueWorkerTask(std::function<void(IWICImagingFactory*)> task) {
    {
        std::scoped_lock lock(workerQueueMutex_);
        workerQueue_.push(std::move(task));
    }
    workerQueueCv_.notify_one();
}

void VengeApp::enqueueMainThreadTask(std::function<void()> task) {
    std::scoped_lock lock(mainThreadQueueMutex_);
    mainThreadQueue_.push(std::move(task));
}

void VengeApp::drainMainThreadQueue() {
    for (;;) {
        std::function<void()> task;
        {
            std::scoped_lock lock(mainThreadQueueMutex_);
            if (mainThreadQueue_.empty()) {
                break;
            }
            task = std::move(mainThreadQueue_.front());
            mainThreadQueue_.pop();
        }
        if (task) {
            task();
        }
    }
}

void VengeApp::requestStartupLoad() {
    if (startupLoadQueued_) {
        return;
    }
    startupLoadQueued_ = true;
    loadingState_.appStartup = true;
    beginBlockingOverlay("Loading catalog and mod library...");
    enqueueWorkerTask([this](IWICImagingFactory*) {
        const bool ok = loadCatalog() & loadMods() & loadProfile() & loadHashCache() & loadDeploymentRecord();
        enqueueMainThreadTask([this, ok]() {
            startupLoadQueued_ = false;
            loadingState_.appStartup = false;
            previewDirty_ = true;
            endBlockingOverlay();
            if (!ok) {
                appendLog("One or more runtime files were missing or needed regeneration.");
            }
        });
    });
}

void VengeApp::beginBlockingOverlay(std::string message) {
    blockingOverlayMessage_ = std::move(message);
    blockingOverlayVisible_ = true;
}

void VengeApp::endBlockingOverlay() {
    blockingOverlayVisible_ = false;
    blockingOverlayMessage_.clear();
}

bool VengeApp::canStartExclusiveOperation() const {
    return !exclusiveOperationInFlight_ && !loadingState_.appStartup;
}

void VengeApp::requestDeployPreviewRefresh() {
    if (deployPreviewInFlight_) {
        return;
    }
    deployPreviewInFlight_ = true;
    loadingState_.deployPreview = true;
    const std::uint64_t generation = ++deployPreviewGeneration_;
    const auto catalog = catalog_;
    const auto variantsByAssetId = variantsByAssetId_;
    const auto activeProfile = activeProfile_;
    const auto deploymentRecord = deploymentRecord_;
    const auto hashCache = hashCache_;
    enqueueWorkerTask([this, generation, catalog, variantsByAssetId, activeProfile, deploymentRecord, hashCache](IWICImagingFactory*) mutable {
        auto result = buildPreviewWithState(catalog, variantsByAssetId, activeProfile, deploymentRecord, std::move(hashCache));
        enqueueMainThreadTask([this, generation, result = std::move(result)]() mutable {
            if (generation != deployPreviewGeneration_) {
                return;
            }
            diffPreview_ = std::move(result.preview);
            hashCache_ = std::move(result.hashCache);
            deployPreviewInFlight_ = false;
            loadingState_.deployPreview = false;
            previewDirty_ = false;
        });
    });
}

void VengeApp::requestEditorImagePreview() {
    if (editorEditItems_.empty()) {
        return;
    }
    editorEditPreviewIndex_ = std::clamp(editorEditPreviewIndex_, 0, static_cast<int>(editorEditItems_.size()) - 1);
    const auto& previewItem = editorEditItems_[static_cast<std::size_t>(editorEditPreviewIndex_)];
    const std::string requestKey = previewItem.assetId + "|" + std::to_string(editorEditPreviewIndex_) + "|" +
        std::to_string(editorEditSettings_.brightness) + "|" + std::to_string(editorEditSettings_.contrast) + "|" +
        std::to_string(editorEditSettings_.saturation) + "|" + std::to_string(editorEditSettings_.blurRadius);
    if (editorPreviewRequestedKey_ == requestKey) {
        return;
    }
    editorPreviewRequestedKey_ = requestKey;
    loadingState_.editorImagePreview = true;
    const std::uint64_t generation = ++editorPreviewGeneration_;
    enqueueWorkerTask([this, generation, requestKey, original = previewItem.originalImage, settings = editorEditSettings_](IWICImagingFactory*) {
        const auto processed = applyEditorImageAdjustments(original, settings);
        enqueueMainThreadTask([this, generation, requestKey, processed]() {
            if (generation != editorPreviewGeneration_) {
                return;
            }
            editorPreviewRequestedKey_ = requestKey;
            loadingState_.editorImagePreview = false;
            clearEditorPreviewTexture();
            if (const auto texture = loadTextureFromPixels(processed, 720)) {
                editorPreviewTexture_ = *texture;
                editorPreviewTextureKey_ = requestKey;
            }
            editorEditPreviewDirty_ = false;
        });
    });
}

void VengeApp::requestApplyEditorImageEdits() {
    if (!canStartExclusiveOperation() || editorEditItems_.empty()) {
        return;
    }
    ModLibraryItem* mod = editorMod();
    if (mod == nullptr) {
        return;
    }
    exclusiveOperationInFlight_ = true;
    loadingState_.editorImageApply = true;
    beginBlockingOverlay("Applying image edits...");
    const std::string modId = mod->manifest.modId;
    const auto items = editorEditItems_;
    const auto settings = editorEditSettings_;
    enqueueWorkerTask([this, modId, items, settings](IWICImagingFactory* factory) {
        bool ok = true;
        for (const auto& item : items) {
            const auto edited = applyEditorImageAdjustments(item.originalImage, settings);
            if (!saveEditableImageWithFactory(factory, item.outputPath, edited)) {
                ok = false;
            }
        }
        enqueueMainThreadTask([this, modId, items, ok, settings]() {
            exclusiveOperationInFlight_ = false;
            loadingState_.editorImageApply = false;
            endBlockingOverlay();
            auto modIt = mods_.find(modId);
            if (modIt != mods_.end()) {
                std::vector<std::string> changedAssetIds;
                changedAssetIds.reserve(items.size());
                for (const auto& item : items) {
                    if (EditorAssetRecord* record = findEditorAssetRecord(modIt->second, item.assetId)) {
                        record->brightness = settings.brightness;
                        record->contrast = settings.contrast;
                        record->saturation = settings.saturation;
                        record->blurRadius = settings.blurRadius;
                        record->updatedAt = timestampNow();
                    }
                    changedAssetIds.push_back(item.assetId);
                }
                refreshModAfterEditorWrite(modIt->second, changedAssetIds);
            }
            if (!ok) {
                appendLog("One or more image edits failed to save.");
                return;
            }
            closeEditorImageEditPopupRequested_ = true;
        });
    });
}

void VengeApp::renderBlockingOverlay() {
    if (!blockingOverlayVisible_) {
        return;
    }
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->Pos);
    ImGui::SetNextWindowSize(viewport->Size);
    ImGui::SetNextWindowBgAlpha(0.35f);
    constexpr ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings;
    if (ImGui::Begin("##BlockingOverlay", nullptr, flags)) {
        const ImVec2 center(viewport->Pos.x + viewport->Size.x * 0.5f, viewport->Pos.y + viewport->Size.y * 0.5f);
        const ImVec2 boxSize(320.0f, 120.0f);
        const ImVec2 boxMin(center.x - boxSize.x * 0.5f, center.y - boxSize.y * 0.5f);
        const ImVec2 boxMax(center.x + boxSize.x * 0.5f, center.y + boxSize.y * 0.5f);
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        drawList->AddRectFilled(boxMin, boxMax, IM_COL32(14, 16, 22, 235), 14.0f);
        drawList->AddRect(boxMin, boxMax, IM_COL32(62, 112, 184, 255), 14.0f, 0, 1.5f);
        ImGui::SetCursorScreenPos(ImVec2(boxMin.x + 26.0f, boxMin.y + 26.0f));
        drawSpinner("##BlockingSpinner", 16.0f, 4.0f, IM_COL32(132, 185, 255, 255));
        ImGui::SetCursorScreenPos(ImVec2(boxMin.x + 70.0f, boxMin.y + 28.0f));
        ImGui::TextWrapped("%s", blockingOverlayMessage_.c_str());
    }
    ImGui::End();
}

void VengeApp::flushLogsToDisk() const {
    std::ofstream stream(dataDir_ / kLogFileName, std::ios::out | std::ios::trunc);
    if (!stream.is_open()) {
        return;
    }
    for (const auto& line : logLines_) {
        stream << line << '\n';
    }
}

void VengeApp::rebuildVariantIndex() {
    variantsByAssetId_.clear();
    for (const auto& [modId, mod] : mods_) {
        for (const auto& [assetId, variant] : mod.variantsByAssetId) {
            variantsByAssetId_[assetId].push_back(variant);
        }
    }
    for (auto& [assetId, variants] : variantsByAssetId_) {
        std::sort(variants.begin(), variants.end(), [](const auto& a, const auto& b) { return a.modId < b.modId; });
    }
}

void VengeApp::scanVersionVariants(ModLibraryItem& mod, const ModVersionManifest& version) {
    auto& versionVariants = mod.versionVariantsById[version.versionId];
    versionVariants.clear();

    const fs::path filesRoot = versionFilesRoot(mod, version);
    if (!fs::exists(filesRoot)) {
        return;
    }

    for (const auto& fileEntry : fs::recursive_directory_iterator(filesRoot)) {
        if (!fileEntry.is_regular_file() || !isV1FileExtension(fileEntry.path())) {
            continue;
        }

        const auto parsed = parseAssetIdentityFromPath(fileEntry.path());
        if (!parsed.has_value()) {
            continue;
        }
        const auto [folder, filename] = *parsed;
        const auto assetId = assetIdFromFolderAndFilename(folder, filename);
        if (!assetId.has_value()) {
            continue;
        }

        ModAssetVariant variant{};
        variant.assetId = *assetId;
        variant.modId = mod.manifest.modId;
        variant.sourcePath = makeRuntimeRelative(fileEntry.path());
        variant.importedAt = version.createdAt.empty() ? mod.manifest.importedAt : version.createdAt;
        if (const auto fingerprint = fingerprintFile(fileEntry.path(), catalogById_.at(*assetId).deployRelativePath)) {
            variant.fingerprint = *fingerprint;
        }
        versionVariants[*assetId] = variant;
    }
}

void VengeApp::rebuildEffectiveVariantsForMod(ModLibraryItem& mod) {
    mod.variantsByAssetId.clear();
    const ModVersionManifest* effectiveVersion = findVersion(mod.manifest, mod.manifest.effectiveVersionId);
    if (effectiveVersion == nullptr && !mod.manifest.versions.empty()) {
        effectiveVersion = &mod.manifest.versions.front();
        mod.manifest.effectiveVersionId = effectiveVersion->versionId;
    }
    if (effectiveVersion == nullptr) {
        mod.manifest.assetIds.clear();
        return;
    }

    const auto versionIt = mod.versionVariantsById.find(effectiveVersion->versionId);
    if (versionIt != mod.versionVariantsById.end()) {
        mod.variantsByAssetId = versionIt->second;
    }

    mod.manifest.assetIds.clear();
    for (const auto& [assetId, _] : mod.variantsByAssetId) {
        mod.manifest.assetIds.push_back(assetId);
    }
    std::sort(mod.manifest.assetIds.begin(), mod.manifest.assetIds.end());

    for (auto& version : mod.manifest.versions) {
        const auto versionAssetsIt = mod.versionVariantsById.find(version.versionId);
        version.assetIds.clear();
        if (versionAssetsIt != mod.versionVariantsById.end()) {
            for (const auto& [assetId, _] : versionAssetsIt->second) {
                version.assetIds.push_back(assetId);
            }
            std::sort(version.assetIds.begin(), version.assetIds.end());
        }
    }
}

std::filesystem::path VengeApp::absolutePathFromRuntimeRelative(const std::string& relativePath) const {
    return runtimeRoot_ / fs::path(relativePath);
}

std::filesystem::path VengeApp::deployAssetsRootFor(const fs::path& deployRoot) const {
    return deployRoot / "Resource Swapper" / "files" / "assets";
}

std::string VengeApp::makeRuntimeRelative(const fs::path& absolutePath) const {
    std::error_code ec;
    const fs::path relative = fs::relative(absolutePath, runtimeRoot_, ec);
    if (ec) {
        return absolutePath.generic_string();
    }
    return relative.generic_string();
}

std::string VengeApp::timestampNow() const {
    const auto now = std::chrono::system_clock::now();
    const std::time_t nowTime = std::chrono::system_clock::to_time_t(now);
    std::tm timeInfo{};
    gmtime_s(&timeInfo, &nowTime);
    std::ostringstream stream;
    stream << std::put_time(&timeInfo, "%Y-%m-%dT%H:%M:%SZ");
    return stream.str();
}

std::string VengeApp::makeModId(const std::string& seed) const {
    std::string sanitized;
    sanitized.reserve(seed.size());
    for (unsigned char c : seed) {
        if (std::isalnum(c)) {
            sanitized.push_back(static_cast<char>(std::tolower(c)));
        } else if (c == ' ' || c == '-' || c == '_') {
            sanitized.push_back('_');
        }
    }
    if (sanitized.empty()) {
        sanitized = "mod";
    }
    return sanitized + "_" + std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
}

std::optional<std::pair<std::string, std::string>> VengeApp::parseAssetIdentityFromPath(const fs::path& path) const {
    std::vector<std::string> parts;
    for (const auto& part : path) {
        parts.push_back(part.string());
    }

    if (parts.size() < 5) {
        return std::nullopt;
    }

    for (std::size_t index = 0; index + 4 < parts.size(); ++index) {
        if (toLowerCopy(parts[index]) == "files" && toLowerCopy(parts[index + 1]) == "assets" && parts[index + 3] == "1") {
            return std::make_pair(parts[index + 2], parts[index + 4]);
        }
    }
    return std::nullopt;
}

std::optional<std::string> VengeApp::assetIdFromFolderAndFilename(const std::string& folder, const std::string& filename) const {
    const std::string extension = toLowerCopy(fs::path(filename).extension().string());
    std::string type;
    if (extension == ".png") {
        type = "png";
    } else if (extension == ".jpg") {
        type = "jpg";
    } else if (extension == ".mp3") {
        type = "mp3";
    } else {
        return std::nullopt;
    }

    const std::string assetId = type + "_" + folder + "_" + filename;
    if (!catalogById_.contains(assetId)) {
        return std::nullopt;
    }
    return assetId;
}

std::string VengeApp::selectedSourceForAsset(const std::string& assetId) const {
    const auto it = activeProfile_.find(assetId);
    return it == activeProfile_.end() ? "base" : it->second;
}

void VengeApp::setSelectedSourceForAsset(const std::string& assetId, const std::string& sourceId) {
    activeProfile_[assetId] = sourceId;
    detailsPreviewAssetId_ = assetId;
    detailsPreviewSourceId_ = sourceId;
    previewDirty_ = true;
    saveProfile();
}

std::string VengeApp::sourceDisplayName(const std::string& sourceId) const {
    if (sourceId == "base") {
        return "Base";
    }

    if (const auto modIt = mods_.find(sourceId); modIt != mods_.end()) {
        return modIt->second.manifest.displayName;
    }
    return sourceId;
}

bool VengeApp::isSourceAvailable(const AssetCatalogEntry& asset, const std::string& sourceId) const {
    if (sourceId == "base") {
        if (asset.type == "mp3") {
            return baseAssetStore_.hasEmbeddedAudio(asset.id) || baseAssetStore_.externalBasePath(asset).has_value();
        }
        return baseAssetStore_.hasEmbeddedTexture(asset.id);
    }
    return resolveSourcePath(asset, sourceId).has_value();
}

std::optional<std::filesystem::path> VengeApp::resolveSourcePath(const AssetCatalogEntry& asset, const std::string& sourceId) const {
    if (sourceId == "base") {
        if (asset.type == "mp3") {
            if (const auto embedded = materializeEmbeddedBaseAudio(asset); embedded.has_value()) {
                return embedded;
            }
        }
        return baseAssetStore_.externalBasePath(asset);
    }

    const auto variantsIt = variantsByAssetId_.find(asset.id);
    if (variantsIt == variantsByAssetId_.end()) {
        return std::nullopt;
    }

    const auto found = std::find_if(variantsIt->second.begin(), variantsIt->second.end(), [&](const ModAssetVariant& variant) {
        return variant.modId == sourceId;
    });
    if (found == variantsIt->second.end()) {
        return std::nullopt;
    }
    return absolutePathFromRuntimeRelative(found->sourcePath);
}

std::optional<std::filesystem::path> VengeApp::materializeEmbeddedBaseAudio(const AssetCatalogEntry& asset) const {
    if (asset.type != "mp3") {
        return std::nullopt;
    }
    const auto bytes = baseAssetStore_.embeddedAudioBytes(asset.id);
    if (!bytes.has_value()) {
        return std::nullopt;
    }

    const fs::path cachePath = dataDir_ / "temp_audio" / asset.baseSourcePath;
    fs::create_directories(cachePath.parent_path());
    if (!fs::exists(cachePath) || fs::file_size(cachePath) != bytes->size()) {
        std::ofstream stream(cachePath, std::ios::binary | std::ios::trunc);
        if (!stream.is_open()) {
            return std::nullopt;
        }
        stream.write(reinterpret_cast<const char*>(bytes->data()), static_cast<std::streamsize>(bytes->size()));
        if (!stream.good()) {
            return std::nullopt;
        }
    }
    return cachePath;
}

std::string VengeApp::resolvedPreviewSourceForAsset(const AssetCatalogEntry& asset) const {
    if (detailsPreviewAssetId_ == asset.id && !detailsPreviewSourceId_.empty()) {
        if (isSourceAvailable(asset, detailsPreviewSourceId_)) {
            return detailsPreviewSourceId_;
        }
    }

    const std::string currentSource = selectedSourceForAsset(asset.id);
    if (isSourceAvailable(asset, currentSource)) {
        return currentSource;
    }
    return "base";
}

std::optional<std::string> VengeApp::firstPreviewAssetIdForMod(const std::string& modId) const {
    const auto modIt = mods_.find(modId);
    if (modIt == mods_.end()) {
        return std::nullopt;
    }

    const auto preferImage = [&](const auto& entry) {
        const auto catalogIt = catalogById_.find(entry.first);
        return catalogIt != catalogById_.end() && catalogIt->second.type != "mp3";
    };

    const auto imageIt = std::find_if(modIt->second.variantsByAssetId.begin(), modIt->second.variantsByAssetId.end(), preferImage);
    if (imageIt != modIt->second.variantsByAssetId.end()) {
        return imageIt->first;
    }

    if (!modIt->second.variantsByAssetId.empty()) {
        return modIt->second.variantsByAssetId.begin()->first;
    }
    return std::nullopt;
}

std::string VengeApp::detectImportType(const fs::path& folderPath) const {
    const std::string lowerPath = toLowerCopy(folderPath.generic_string());
    if (lowerPath.find("venge client") != std::string::npos || lowerPath.find("resource swapper") != std::string::npos) {
        return "mod-folder";
    }

    for (const auto& part : folderPath) {
        if (toLowerCopy(part.string()) == "assets") {
            return "asset-tree";
        }
    }

    return "smart-import";
}

const ModVersionManifest* VengeApp::findVersion(const ImportManifest& manifest, const std::string& versionId) const {
    const auto found = std::find_if(manifest.versions.begin(), manifest.versions.end(), [&](const ModVersionManifest& version) {
        return version.versionId == versionId;
    });
    return found == manifest.versions.end() ? nullptr : &(*found);
}

ModVersionManifest* VengeApp::findVersion(ImportManifest& manifest, const std::string& versionId) {
    const auto found = std::find_if(manifest.versions.begin(), manifest.versions.end(), [&](const ModVersionManifest& version) {
        return version.versionId == versionId;
    });
    return found == manifest.versions.end() ? nullptr : &(*found);
}

fs::path VengeApp::versionRootPath(const ModLibraryItem& mod, const ModVersionManifest& version) const {
    if (version.rootRelativePath.empty() || version.rootRelativePath == ".") {
        return mod.rootPath;
    }
    return mod.rootPath / fs::path(version.rootRelativePath);
}

fs::path VengeApp::versionFilesRoot(const ModLibraryItem& mod, const ModVersionManifest& version) const {
    return versionRootPath(mod, version) / "files";
}

ModLibraryItem* VengeApp::editorMod() {
    const auto it = mods_.find(editorOpenModId_);
    return it == mods_.end() ? nullptr : &it->second;
}

const ModLibraryItem* VengeApp::editorMod() const {
    const auto it = mods_.find(editorOpenModId_);
    return it == mods_.end() ? nullptr : &it->second;
}

const ModVersionManifest* VengeApp::editorVersion(const ModLibraryItem& mod) const {
    return findVersion(mod.manifest, mod.manifest.effectiveVersionId);
}

fs::path VengeApp::editorFilesRoot(const ModLibraryItem& mod) const {
    const ModVersionManifest* version = editorVersion(mod);
    if (version == nullptr) {
        return mod.rootPath / "files";
    }
    return versionFilesRoot(mod, *version);
}

fs::path VengeApp::editorAssetPath(const ModLibraryItem& mod, const AssetCatalogEntry& asset) const {
    return editorFilesRoot(mod) / "assets" / asset.folder / "1" / asset.filename;
}

fs::path VengeApp::editorOriginalAssetPath(const ModLibraryItem& mod, const AssetCatalogEntry& asset) const {
    const ModVersionManifest* version = editorVersion(mod);
    const fs::path versionRoot = version == nullptr ? mod.rootPath : versionRootPath(mod, *version);
    return versionRoot / "editor_sources" / "assets" / asset.folder / "1" / asset.filename;
}

EditorAssetRecord* VengeApp::findEditorAssetRecord(ModLibraryItem& mod, const std::string& assetId) {
    const auto found = std::find_if(mod.manifest.editorAssets.begin(), mod.manifest.editorAssets.end(), [&](const EditorAssetRecord& record) {
        return record.assetId == assetId;
    });
    return found == mod.manifest.editorAssets.end() ? nullptr : &(*found);
}

const EditorAssetRecord* VengeApp::findEditorAssetRecord(const ModLibraryItem& mod, const std::string& assetId) const {
    const auto found = std::find_if(mod.manifest.editorAssets.begin(), mod.manifest.editorAssets.end(), [&](const EditorAssetRecord& record) {
        return record.assetId == assetId;
    });
    return found == mod.manifest.editorAssets.end() ? nullptr : &(*found);
}

void VengeApp::setCatalogSelectionSingle(const std::string& assetId, const std::string& sourceId) {
    catalogSelectedAssetIds_.clear();
    if (assetId.empty()) {
        selectedAssetIndex_ = -1;
        detailsPreviewAssetId_.clear();
        detailsPreviewSourceId_.clear();
        return;
    }

    catalogSelectedAssetIds_.push_back(assetId);
    detailsPreviewAssetId_ = assetId;
    detailsPreviewSourceId_ = sourceId;
    selectedAssetIndex_ = -1;
    for (std::size_t index = 0; index < catalog_.size(); ++index) {
        if (catalog_[index].id == assetId) {
            selectedAssetIndex_ = static_cast<int>(index);
            break;
        }
    }
}

void VengeApp::toggleCatalogSelection(const std::string& assetId, const std::string& sourceId) {
    if (assetId.empty()) {
        return;
    }

    const auto found = std::find(catalogSelectedAssetIds_.begin(), catalogSelectedAssetIds_.end(), assetId);
    if (found == catalogSelectedAssetIds_.end()) {
        catalogSelectedAssetIds_.push_back(assetId);
        detailsPreviewAssetId_ = assetId;
        detailsPreviewSourceId_ = sourceId;
    } else {
        catalogSelectedAssetIds_.erase(found);
        if (detailsPreviewAssetId_ == assetId) {
            if (catalogSelectedAssetIds_.empty()) {
                detailsPreviewAssetId_.clear();
                detailsPreviewSourceId_.clear();
                selectedAssetIndex_ = -1;
                return;
            }
            detailsPreviewAssetId_ = catalogSelectedAssetIds_.front();
            const auto catalogIt = catalogById_.find(detailsPreviewAssetId_);
            detailsPreviewSourceId_ = catalogIt == catalogById_.end() ? "base" : selectedSourceForAsset(catalogIt->second.id);
        }
    }

    selectedAssetIndex_ = -1;
    for (std::size_t index = 0; index < catalog_.size(); ++index) {
        if (catalog_[index].id == detailsPreviewAssetId_) {
            selectedAssetIndex_ = static_cast<int>(index);
            break;
        }
    }
}

bool VengeApp::isCatalogAssetSelected(const std::string& assetId) const {
    return std::find(catalogSelectedAssetIds_.begin(), catalogSelectedAssetIds_.end(), assetId) != catalogSelectedAssetIds_.end();
}

void VengeApp::setEditorSelectionSingle(const std::string& assetId) {
    editorSelectedAssetIds_.clear();
    if (!assetId.empty()) {
        editorSelectedAssetIds_.push_back(assetId);
        editorFocusedAssetId_ = assetId;
        editorSelectionAnchorAssetId_ = assetId;
    } else {
        editorFocusedAssetId_.clear();
        editorSelectionAnchorAssetId_.clear();
    }
}

void VengeApp::setEditorSelectionRange(const std::vector<std::string>& orderedAssetIds, const std::string& targetAssetId) {
    if (orderedAssetIds.empty() || targetAssetId.empty()) {
        return;
    }
    if (editorSelectionAnchorAssetId_.empty()) {
        setEditorSelectionSingle(targetAssetId);
        return;
    }

    const auto anchorIt = std::find(orderedAssetIds.begin(), orderedAssetIds.end(), editorSelectionAnchorAssetId_);
    const auto targetIt = std::find(orderedAssetIds.begin(), orderedAssetIds.end(), targetAssetId);
    if (anchorIt == orderedAssetIds.end() || targetIt == orderedAssetIds.end()) {
        setEditorSelectionSingle(targetAssetId);
        return;
    }

    const auto [firstIt, lastIt] = anchorIt <= targetIt
        ? std::pair(anchorIt, targetIt)
        : std::pair(targetIt, anchorIt);
    editorSelectedAssetIds_.assign(firstIt, lastIt + 1);
    editorFocusedAssetId_ = targetAssetId;
}

void VengeApp::toggleEditorSelection(const std::string& assetId) {
    const auto found = std::find(editorSelectedAssetIds_.begin(), editorSelectedAssetIds_.end(), assetId);
    if (found == editorSelectedAssetIds_.end()) {
        editorSelectedAssetIds_.push_back(assetId);
        editorSelectionAnchorAssetId_ = assetId;
        if (editorFocusedAssetId_.empty()) {
            editorFocusedAssetId_ = assetId;
        }
    } else {
        editorSelectedAssetIds_.erase(found);
        if (editorFocusedAssetId_ == assetId) {
            editorFocusedAssetId_ = editorSelectedAssetIds_.empty() ? std::string{} : editorSelectedAssetIds_.front();
        }
        if (editorSelectionAnchorAssetId_ == assetId) {
            editorSelectionAnchorAssetId_ = editorSelectedAssetIds_.empty() ? std::string{} : editorSelectedAssetIds_.front();
        }
    }
}

bool VengeApp::isEditorAssetSelected(const std::string& assetId) const {
    return std::find(editorSelectedAssetIds_.begin(), editorSelectedAssetIds_.end(), assetId) != editorSelectedAssetIds_.end();
}

std::vector<std::string> VengeApp::selectedEditableImageAssetIds() const {
    std::vector<std::string> results;
    const ModLibraryItem* mod = editorMod();
    if (mod == nullptr) {
        return results;
    }

    for (const auto& assetId : editorSelectedAssetIds_) {
        const auto catalogIt = catalogById_.find(assetId);
        if (catalogIt == catalogById_.end()) {
            continue;
        }
        if (catalogIt->second.type == "mp3") {
            continue;
        }
        if (!mod->variantsByAssetId.contains(assetId)) {
            continue;
        }
        results.push_back(assetId);
    }
    return results;
}

std::optional<FingerprintRecord> VengeApp::fingerprintFile(const fs::path& path, const std::string& logicalPath) {
    return fingerprintFileWithCache(path, logicalPath, hashCache_);
}

std::optional<FingerprintRecord> VengeApp::fingerprintFileWithCache(
    const fs::path& path,
    const std::string& logicalPath,
    std::unordered_map<std::string, HashCacheEntry>& hashCache) const {
    if (!fs::exists(path) || !fs::is_regular_file(path)) {
        return std::nullopt;
    }

    const std::string cacheKey = path.lexically_normal().string();
    const std::uint64_t size = fs::file_size(path);
    const std::int64_t modified = fileTimeToUnixSeconds(fs::last_write_time(path));

    std::string hash;
    if (const auto it = hashCache.find(cacheKey); it != hashCache.end() && it->second.size == size && it->second.lastModifiedUtc == modified) {
        hash = it->second.contentHash;
    } else {
        hash = hashFileSha256(path);
        hashCache[cacheKey] = HashCacheEntry{size, modified, hash};
    }

    return FingerprintRecord{logicalPath, size, modified, hash};
}

std::string VengeApp::hashFileSha256(const fs::path& path) const {
    std::ifstream stream(path, std::ios::binary);
    if (!stream.is_open()) {
        return {};
    }

    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hashHandle = nullptr;
    DWORD hashObjectSize = 0;
    DWORD dataLength = 0;
    DWORD hashLength = 0;

    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
        return {};
    }
    BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&hashObjectSize), sizeof(hashObjectSize), &dataLength, 0);
    BCryptGetProperty(algorithm, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hashLength), sizeof(hashLength), &dataLength, 0);

    std::vector<unsigned char> hashObject(hashObjectSize);
    std::vector<unsigned char> hash(hashLength);

    if (BCryptCreateHash(algorithm, &hashHandle, hashObject.data(), static_cast<ULONG>(hashObject.size()), nullptr, 0, 0) != 0) {
        BCryptCloseAlgorithmProvider(algorithm, 0);
        return {};
    }

    std::array<char, 64 * 1024> buffer{};
    while (stream.good()) {
        stream.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const std::streamsize bytesRead = stream.gcount();
        if (bytesRead > 0) {
            BCryptHashData(hashHandle, reinterpret_cast<PUCHAR>(buffer.data()), static_cast<ULONG>(bytesRead), 0);
        }
    }

    BCryptFinishHash(hashHandle, hash.data(), static_cast<ULONG>(hash.size()), 0);
    BCryptDestroyHash(hashHandle);
    BCryptCloseAlgorithmProvider(algorithm, 0);

    std::ostringstream streamHex;
    streamHex << std::hex << std::setfill('0');
    for (const unsigned char byte : hash) {
        streamHex << std::setw(2) << static_cast<int>(byte);
    }
    return streamHex.str();
}

std::vector<int> VengeApp::buildFilteredCatalogIndices() const {
    std::vector<int> indices;
    const std::string search = toLowerCopy(std::string(searchBuffer_.data()));

    for (int index = 0; index < static_cast<int>(catalog_.size()); ++index) {
        const auto& asset = catalog_[static_cast<std::size_t>(index)];

        const bool typeVisible =
            (asset.type == "jpg" && showJpgAssets_) ||
            (asset.type == "png" && showPngAssets_) ||
            (asset.type == "mp3" && showMp3Assets_);
        if (!typeVisible) {
            continue;
        }

        bool include = true;
        if (activeFilter_ == CatalogFilter::Base) {
            include = true;
        } else if (activeFilter_ == CatalogFilter::Mods) {
            const auto variantIt = variantsByAssetId_.find(asset.id);
            if (variantIt == variantsByAssetId_.end()) {
                include = false;
            } else if (!filterModIds_.empty()) {
                include = false;
                for (const auto& variant : variantIt->second) {
                    if (filterModIds_.contains(variant.modId)) {
                        include = true;
                        break;
                    }
                }
            }
        }

        if (!search.empty()) {
            const std::string haystack = toLowerCopy(asset.filename + " " + asset.folder + " " + asset.type);
            include = include && (haystack.find(search) != std::string::npos);
        }

        if (include) {
            indices.push_back(index);
        }
    }
    return indices;
}

std::vector<CatalogCard> VengeApp::buildCatalogCards() const {
    std::vector<CatalogCard> cards;
    const auto filteredIndices = buildFilteredCatalogIndices();

    for (const int index : filteredIndices) {
        const auto& asset = catalog_[static_cast<std::size_t>(index)];
        const auto variantsIt = variantsByAssetId_.find(asset.id);
        const bool hasVariants = variantsIt != variantsByAssetId_.end() && !variantsIt->second.empty();

        if (activeFilter_ == CatalogFilter::All && expandVariantsInAll_) {
            cards.push_back(CatalogCard{
                index,
                "base",
                asset.filename,
                "Base",
                false,
                asset.type == "mp3",
            });
            if (hasVariants) {
                for (const auto& variant : variantsIt->second) {
                    cards.push_back(CatalogCard{
                        index,
                        variant.modId,
                        asset.filename,
                        sourceDisplayName(variant.modId),
                        true,
                        asset.type == "mp3",
                    });
                }
            }
            continue;
        }

        std::string representativeSource = "base";
        std::string subtitle = "Base";
        if (activeFilter_ == CatalogFilter::Mods && hasVariants) {
            const auto& variants = variantsIt->second;
            const auto selectedSource = selectedSourceForAsset(asset.id);
            const auto matchesFilter = [&](const ModAssetVariant& variant) {
                return filterModIds_.empty() || filterModIds_.contains(variant.modId);
            };

            const auto activeIt = std::find_if(variants.begin(), variants.end(), [&](const ModAssetVariant& variant) {
                return variant.modId == selectedSource && matchesFilter(variant);
            });

            if (activeIt != variants.end()) {
                representativeSource = activeIt->modId;
            } else {
                const auto visibleIt = std::find_if(variants.begin(), variants.end(), matchesFilter);
                if (visibleIt != variants.end()) {
                    representativeSource = visibleIt->modId;
                }
            }
            subtitle = "Mod: " + sourceDisplayName(representativeSource);
        } else if (activeFilter_ == CatalogFilter::Base) {
            representativeSource = "base";
            subtitle = "Base";
        } else {
            representativeSource = selectedSourceForAsset(asset.id);
            subtitle = representativeSource == "base" ? "Base" : "Mod: " + sourceDisplayName(representativeSource);
        }

        cards.push_back(CatalogCard{
            index,
            representativeSource,
            asset.filename,
            subtitle,
            false,
            asset.type == "mp3",
        });
    }

    return cards;
}

std::vector<ModGridCard> VengeApp::buildModGridCards() const {
    std::vector<ModGridCard> cards;
    cards.reserve(mods_.size());

    for (const auto& [modId, mod] : mods_) {
        cards.push_back(ModGridCard{
            modId,
            mod.manifest.displayName,
            std::to_string(mod.manifest.assetIds.size()) + " assets",
            firstPreviewAssetIdForMod(modId).value_or(""),
        });
    }

    std::sort(cards.begin(), cards.end(), [](const auto& a, const auto& b) {
        return toLowerCopy(a.title) < toLowerCopy(b.title);
    });
    return cards;
}

void VengeApp::initializeBuiltInAssetGroups() {
    builtInAssetGroups_.clear();

    const auto registerGroup = [&](std::string id, std::string label, std::string description, std::vector<std::string> assetIds, std::vector<std::string> allowedTypes) {
        std::vector<std::string> verifiedAssetIds;
        verifiedAssetIds.reserve(assetIds.size());
        for (const auto& assetId : assetIds) {
            if (catalogById_.contains(assetId)) {
                verifiedAssetIds.push_back(assetId);
            } else {
                appendLog("Skipped missing built-in asset-group member: " + assetId + " for group " + label);
            }
        }
        builtInAssetGroups_.push_back(BuiltInAssetGroup{
            std::move(id),
            std::move(label),
            std::move(description),
            std::move(verifiedAssetIds),
            std::move(allowedTypes),
        });
    };

    registerGroup(
        "sierra_ground",
        "Sierra Ground",
        "Primary Sierra ground textures including sand, road, grass, and sand corner edges.",
        {
            "png_30479676_Ground-Sand.png",
            "jpg_30867280_Sierra-Road.jpg",
            "jpg_30867252_Sierra-Grass.jpg",
            "jpg_30867233_Sand-Corner.jpg",
        },
        {"jpg", "png"});

    registerGroup(
        "sierra_walls",
        "Sierra Walls",
        "Main Sierra wall textures for common wall surfaces.",
        {
            "jpg_30409946_Wall-Texture.jpg",
            "jpg_50533048_Wall-Texture-v1.jpg",
            "jpg_81679790_Wall-Texture-dirty.jpg",
            "jpg_40062797_Wall-Texture-Snow.jpg",
        },
        {"jpg", "png"});

    registerGroup(
        "sierra_pillars",
        "Sierra Pillars",
        "Sierra pillar textures including the snake pillar variant.",
        {
            "jpg_30844157_Pillar-Texture.jpg",
            "jpg_34206388_Snake-Pillar.jpg",
        },
        {"jpg", "png"});

    registerGroup(
        "sierra_temple_archways",
        "Sierra Temple / Archways",
        "Temple ceiling and archway brick textures used on Sierra.",
        {
            "jpg_30929124_Hallway-Texture.jpg",
        },
        {"jpg", "png"});

    registerGroup(
        "sierra_building_colors",
        "Sierra Building Colors",
        "Desert building and temple palette textures used across Sierra structures, ladders, windows, props, and arches.",
        {
            "jpg_29699559_desert_building_set.jpg",
            "jpg_30015879_desert_temple_texture.jpg",
            "jpg_65013192_desert_temple_texture_new.jpg",
            "png_80935359_desert_town_tex.png",
            "jpg_81423815_new_2_desert_temple_texture_new.jpg",
        },
        {"jpg", "png"});

    registerGroup(
        "skyboxes",
        "Skyboxes",
        "All FattySky and FattySkybox environment textures.",
        {
            "png_31129088_FattySky00_Cloudy_01.png",
            "png_31129091_FattySky00_Cloudy_02.png",
            "png_31129089_FattySky00_Cloudy_03.png",
            "png_31129092_FattySky00_Cloudy_04.png",
            "png_31129090_FattySky00_Cloudy_05.png",
            "png_31129087_FattySky00_Cloudy_06.png",
            "png_29307648_FattySky00_Night_01.png",
            "png_29307652_FattySky00_Night_02.png",
            "png_29307651_FattySky00_Night_03.png",
            "png_29307649_FattySky00_Night_04.png",
            "png_29307650_FattySky00_Night_05.png",
            "png_29307647_FattySky00_Night_06.png",
            "png_186601620_FattySky00_Sunny_01.png",
            "png_53158307_FattySky00_Sunny_01.png",
            "png_53158301_FattySky00_Sunny_02.png",
            "png_53158308_FattySky00_Sunny_03.png",
            "png_53158304_FattySky00_Sunny_04.png",
            "png_53158305_FattySky00_Sunny_05.png",
            "png_53158300_FattySky00_Sunny_06.png",
            "png_29533639_FattySky00_Sunset_01.png",
            "png_29533636_FattySky00_Sunset_02.png",
            "png_29533638_FattySky00_Sunset_03.png",
            "png_29533640_FattySky00_Sunset_04.png",
            "png_29533641_FattySky00_Sunset_05.png",
            "png_29533637_FattySky00_Sunset_06.png",
            "png_40416518_FattySkybox03_Cloudy_01.png",
            "png_40416519_FattySkybox03_Cloudy_02.png",
            "png_40416521_FattySkybox03_Cloudy_03.png",
            "png_40416520_FattySkybox03_Cloudy_04.png",
            "png_40416523_FattySkybox03_Cloudy_05.png",
            "png_40416522_FattySkybox03_Cloudy_06.png",
            "png_42532750_FattySkybox03_Night_01.png",
            "png_42532745_FattySkybox03_Night_02.png",
            "png_42532746_FattySkybox03_Night_03.png",
            "png_42532747_FattySkybox03_Night_04.png",
            "png_42532749_FattySkybox03_Night_05.png",
            "png_42532744_FattySkybox03_Night_06.png",
            "png_53158311_FattySkybox03_Sunny_01.png",
            "png_53158303_FattySkybox03_Sunny_02.png",
            "png_53158310_FattySkybox03_Sunny_03.png",
            "png_53158312_FattySkybox03_Sunny_04.png",
            "png_53158302_FattySkybox03_Sunny_05.png",
            "png_53158306_FattySkybox03_Sunny_06.png",
            "png_45443824_FattySkybox03_Sunset_01.png",
            "png_45443825_FattySkybox03_Sunset_02.png",
            "png_45443826_FattySkybox03_Sunset_03.png",
            "png_45443823_FattySkybox03_Sunset_04.png",
            "png_45443828_FattySkybox03_Sunset_05.png",
            "png_45443827_FattySkybox03_Sunset_06.png",
        },
        {"png"});
}

void VengeApp::initializeEasyModdingEntries() {
    easyModdingEntries_.clear();

    const auto registerEntry = [&](EasyModdingEntry entry) {
        for (auto& assetNote : entry.assets) {
            const auto catalogIt = catalogById_.find(assetNote.assetId);
            if (catalogIt != catalogById_.end() && assetNote.title.empty()) {
                assetNote.title = catalogIt->second.filename;
            }
        }
        easyModdingEntries_.push_back(std::move(entry));
    };

    registerEntry(EasyModdingEntry{
        "sierra_ground_guide",
        "Sierra Ground",
        "Group",
        "The main Sierra floor palette, road strips, grass patches, and rocky sand corners.",
        "Use this when you want Sierra's floor language to change quickly without manually hunting through several overlapping ground textures.",
        "sierra_ground",
        false,
        {
            {"png_30479676_Ground-Sand.png", "Ground-Sand.png", "The dominant sand floor across the map.", "ground_sand"},
            {"jpg_30867280_Sierra-Road.jpg", "Sierra-Road.jpg", "The broad road-like overlays that cut through the sand.", "sierra_road"},
            {"jpg_30867252_Sierra-Grass.jpg", "Sierra-Grass.jpg", "Small grass patches used in a few Sierra locations.", "sierra_grass"},
            {"jpg_30867233_Sand-Corner.jpg", "Sand-Corner.jpg", "Orange rocky edge pieces along some wall and ground transitions.", ""},
        }});

    registerEntry(EasyModdingEntry{
        "sierra_walls_guide",
        "Sierra Walls",
        "Group",
        "The common wall surfaces used on Sierra's long perimeter walls and repeated masonry pieces.",
        "This is the fastest wall recolor preset for Sierra. The files cover slightly different wall variants, so keeping them together makes broad palette changes easier.",
        "sierra_walls",
        false,
        {
            {"jpg_30409946_Wall-Texture.jpg", "Wall-Texture.jpg", "A major Sierra wall texture used on repeated wall spans.", "wall_texture_jpg"},
            {"jpg_50533048_Wall-Texture-v1.jpg", "Wall-Texture-v1.jpg", "A common alternate Sierra wall surface.", "wall_texture_v1"},
            {"jpg_81679790_Wall-Texture-dirty.jpg", "Wall-Texture-dirty.jpg", "A weathered and dirtier wall variation.", ""},
            {"jpg_40062797_Wall-Texture-Snow.jpg", "Wall-Texture-Snow.jpg", "Another wall variant that still appears on Sierra despite the name.", ""},
        }});

    registerEntry(EasyModdingEntry{
        "sierra_pillars_guide",
        "Sierra Pillars",
        "Group",
        "The pillar family for Sierra, including the snake pillar variant.",
        "Helpful for quickly recoloring the tall vertical landmark props without touching the rest of the map architecture.",
        "sierra_pillars",
        false,
        {
            {"jpg_30844157_Pillar-Texture.jpg", "Pillar-Texture.jpg", "The main Sierra pillar surface.", "pillar_texture"},
            {"jpg_34206388_Snake-Pillar.jpg", "Snake-Pillar.jpg", "The snake-themed pillar variation used around Sierra.", ""},
        }});

    registerEntry(EasyModdingEntry{
        "sierra_archways_guide",
        "Sierra Temple / Archways",
        "Group",
        "The yellow brick treatment wrapped around temple entrances, hallways, and archway sections.",
        "A small but high-impact preset for changing how Sierra's temple entrances and interior-adjacent structure edges read from a distance.",
        "sierra_temple_archways",
        false,
        {
            {"jpg_30929124_Hallway-Texture.jpg", "Hallway-Texture.jpg", "The yellow brick texture used on temple ceilings, archways, and hallway entrances.", "hallway_texture"},
        }});

    registerEntry(EasyModdingEntry{
        "sierra_building_colors_guide",
        "Sierra Building Colors",
        "Preset",
        "A curated Sierra building-color preset for major background structures, arches, windows, ladders, crates, the well, and smaller props.",
        "This is the easiest place to start broad Sierra color mods. Each texture below influences a different slice of the map's buildings and prop palette, so you can treat this as a batch preset or use it as a guide for more targeted work.",
        "sierra_building_colors",
        false,
        {
            {"jpg_29699559_desert_building_set.jpg", "desert_building_set.jpg", "Controls the color of the scattered crate boxes players can jump on, and also the well.", "desert_building_set"},
            {"jpg_30015879_desert_temple_texture.jpg", "desert_temple_texture.jpg", "Changes the buildings at the back of Sierra and the higher top-side building areas.", "desert_temple_texture"},
            {"jpg_65013192_desert_temple_texture_new.jpg", "desert_temple_texture_new.jpg", "Changes lower building colors and also the large arches across the map.", "desert_temple_texture_new"},
            {"png_80935359_desert_town_tex.png", "desert_town_tex.png", "Changes ladder colors plus smaller attached details like nailed-up boards, wood boards, and a few miscellaneous props.", "desert_town_tex"},
            {"jpg_81423815_new_2_desert_temple_texture_new.jpg", "new_2_desert_temple_texture_new.jpg", "Changes big background-building windows, wall lanterns, some large towers, unreachable platforms, wall-to-ground brick lining, some totems, plant planters, and a tall planter-like pillar model.", "new_2_desert_temple_texture_new"},
        }});

    registerEntry(EasyModdingEntry{
        "desert_building_set_texture",
        "desert_building_set.jpg",
        "Texture",
        "A focused note for the Sierra crate-and-well texture.",
        "Use this when you want to isolate the jumpable crate boxes and the well without affecting the rest of the Sierra building-color preset.",
        "",
        true,
        {
            {"jpg_29699559_desert_building_set.jpg", "desert_building_set.jpg", "Controls the color of the scattered crate boxes players can jump on, and also the well.", "desert_building_set"},
        }});

    registerEntry(EasyModdingEntry{
        "desert_temple_texture_texture",
        "desert_temple_texture.jpg",
        "Texture",
        "A focused note for the back-of-map and upper-building color texture on Sierra.",
        "Use this when you only want to push the big background buildings and upper map architecture without touching arches, ladders, or lower building areas.",
        "",
        true,
        {
            {"jpg_30015879_desert_temple_texture.jpg", "desert_temple_texture.jpg", "Changes the buildings at the back of Sierra and the higher top-side building areas.", "desert_temple_texture"},
        }});

    registerEntry(EasyModdingEntry{
        "desert_temple_texture_new_texture",
        "desert_temple_texture_new.jpg",
        "Texture",
        "A focused note for lower Sierra building colors and the large arches.",
        "Use this when you want a clearer before-and-after on the lower buildings and big arches without the other Sierra palette textures mixed in.",
        "",
        true,
        {
            {"jpg_65013192_desert_temple_texture_new.jpg", "desert_temple_texture_new.jpg", "Changes lower building colors and also the large arches across the map.", "desert_temple_texture_new"},
        }});

    registerEntry(EasyModdingEntry{
        "desert_town_tex_texture",
        "desert_town_tex.png",
        "Texture",
        "A focused note for Sierra ladders and smaller board/prop accents.",
        "Use this when you want to isolate the ladders, nailed-up boards, wood boards, and a few smaller supporting props without changing the larger building palette.",
        "",
        true,
        {
            {"png_80935359_desert_town_tex.png", "desert_town_tex.png", "Changes ladder colors plus smaller attached details like nailed-up boards, wood boards, and a few miscellaneous props.", "desert_town_tex"},
        }});

    registerEntry(EasyModdingEntry{
        "new_2_desert_temple_texture_new_texture",
        "new_2_desert_temple_texture_new.jpg",
        "Texture",
        "A focused note for Sierra windows, towers, lanterns, and several medium-detail background props.",
        "Use this when you want to isolate the window-heavy background set, lanterns, some towers, and the extra supporting props tied to that texture family.",
        "",
        true,
        {
            {"jpg_81423815_new_2_desert_temple_texture_new.jpg", "new_2_desert_temple_texture_new.jpg", "Changes big background-building windows, wall lanterns, some large towers, unreachable platforms, wall-to-ground brick lining, some totems, plant planters, and a tall planter-like pillar model.", "new_2_desert_temple_texture_new"},
        }});

    registerEntry(EasyModdingEntry{
        "new_desert_temple_texture_note",
        "new_desert_temple_texture.jpg",
        "Texture",
        "Kept separate for now because you did not find a visible in-game change tied to it yet.",
        "This asset stays out of the Sierra building-color preset until it has a confirmed use. Once you find one, it can either get documented here or folded into a more specific future preset.",
        "",
        true,
        {
            {"jpg_81419467_new_desert_temple_texture.jpg", "new_desert_temple_texture.jpg", "No confirmed visible Sierra map change found yet.", ""},
        }});

    registerEntry(EasyModdingEntry{
        "skyboxes_guide",
        "Skyboxes",
        "Group",
        "All FattySky and FattySkybox environment textures for fast global sky mood swaps.",
        "Use this when you want a map-wide atmosphere change rather than a geometry-specific recolor. The built-in Skyboxes group in Mod Editor is the quick batch control for these assets.",
        "skyboxes",
        false,
        {
            {"png_31129088_FattySky00_Cloudy_01.png", "FattySky / FattySkybox textures", "Covers the game's skybox families. The group is ideal for batch swaps and broad atmosphere experiments.", ""},
        }});

    if (selectedEasyModdingEntryId_.empty() && !easyModdingEntries_.empty()) {
        selectedEasyModdingEntryId_ = easyModdingEntries_.front().id;
    } else if (!selectedEasyModdingEntryId_.empty()) {
        const bool exists = std::any_of(easyModdingEntries_.begin(), easyModdingEntries_.end(), [&](const EasyModdingEntry& entry) {
            return entry.id == selectedEasyModdingEntryId_;
        });
        if (!exists && !easyModdingEntries_.empty()) {
            selectedEasyModdingEntryId_ = easyModdingEntries_.front().id;
        }
    }
}

const BuiltInAssetGroup* VengeApp::findBuiltInAssetGroup(const std::string& groupId) const {
    const auto found = std::find_if(builtInAssetGroups_.begin(), builtInAssetGroups_.end(), [&](const BuiltInAssetGroup& group) {
        return group.id == groupId;
    });
    return found == builtInAssetGroups_.end() ? nullptr : &(*found);
}

std::vector<const BuiltInAssetGroup*> VengeApp::matchingBuiltInGroupsForTypes(std::span<const std::string> allowedTypes) const {
    std::unordered_set<std::string> allowed(allowedTypes.begin(), allowedTypes.end());
    std::vector<const BuiltInAssetGroup*> results;
    for (const auto& group : builtInAssetGroups_) {
        const bool matches = std::any_of(group.allowedTypes.begin(), group.allowedTypes.end(), [&](const std::string& type) {
            return allowed.contains(type);
        });
        if (matches) {
            results.push_back(&group);
        }
    }
    return results;
}

std::vector<std::string> VengeApp::eligibleEditorPickerAssetIds() const {
    std::vector<std::string> results;
    const auto typeVisible = [&](const AssetCatalogEntry& asset) {
        return (asset.type == "jpg" && editorShowJpgAssets_) ||
            (asset.type == "png" && editorShowPngAssets_) ||
            (asset.type == "mp3" && editorShowMp3Assets_);
    };

    if (editorAssetSourceMode_ == EditorAssetSourceMode::Base || editorAssetSourceMode_ == EditorAssetSourceMode::Color) {
        results.reserve(catalog_.size());
        for (const auto& asset : catalog_) {
            if (typeVisible(asset)) {
                results.push_back(asset.id);
            }
        }
        return results;
    }

    if (editorSourceModId_.empty()) {
        return results;
    }
    const auto modIt = mods_.find(editorSourceModId_);
    if (modIt == mods_.end()) {
        return results;
    }
    for (const auto& assetId : modIt->second.manifest.assetIds) {
        const auto catalogIt = catalogById_.find(assetId);
        if (catalogIt != catalogById_.end() && typeVisible(catalogIt->second)) {
            results.push_back(assetId);
        }
    }
    return results;
}

std::vector<std::string> VengeApp::resolveAssetIdsForGroups(
    std::span<const std::string> groupIds,
    std::span<const std::string> allowedTypes,
    std::span<const std::string> eligibleAssetIds) const {
    std::unordered_set<std::string> allowed(allowedTypes.begin(), allowedTypes.end());
    std::unordered_set<std::string> eligible;
    if (!eligibleAssetIds.empty()) {
        eligible.insert(eligibleAssetIds.begin(), eligibleAssetIds.end());
    }

    std::vector<std::string> results;
    std::unordered_set<std::string> seen;
    for (const auto& groupId : groupIds) {
        const BuiltInAssetGroup* group = findBuiltInAssetGroup(groupId);
        if (group == nullptr) {
            continue;
        }
        for (const auto& assetId : group->assetIds) {
            const auto catalogIt = catalogById_.find(assetId);
            if (catalogIt == catalogById_.end()) {
                continue;
            }
            if (!allowed.empty() && !allowed.contains(catalogIt->second.type)) {
                continue;
            }
            if (!eligible.empty() && !eligible.contains(assetId)) {
                continue;
            }
            if (seen.insert(assetId).second) {
                results.push_back(assetId);
            }
        }
    }
    return results;
}

void VengeApp::pruneExcludedAssetIds(
    std::vector<std::string>& excludedAssetIds,
    std::span<const std::string> selectedGroupIds,
    std::span<const std::string> allowedTypes,
    std::span<const std::string> eligibleAssetIds) const {
    const auto groupResolvedAssetIds = resolveAssetIdsForGroups(selectedGroupIds, allowedTypes, eligibleAssetIds);
    const std::unordered_set<std::string> validExclusions(groupResolvedAssetIds.begin(), groupResolvedAssetIds.end());
    excludedAssetIds.erase(
        std::remove_if(excludedAssetIds.begin(), excludedAssetIds.end(), [&](const std::string& assetId) {
            return !validExclusions.contains(assetId);
        }),
        excludedAssetIds.end());
}

std::vector<std::string> VengeApp::resolveEditorPickerSelectedAssetIds() const {
    const auto eligibleAssetIds = eligibleEditorPickerAssetIds();
    std::vector<std::string> groupIds(editorPickerSelectedGroupIds_.begin(), editorPickerSelectedGroupIds_.end());
    const std::array<std::string, 3> allowedTypes = {"jpg", "png", "mp3"};
    auto resolved = resolveAssetIdsForGroups(groupIds, allowedTypes, eligibleAssetIds);
    std::unordered_set<std::string> excluded(editorPickerExcludedAssetIds_.begin(), editorPickerExcludedAssetIds_.end());
    resolved.erase(
        std::remove_if(resolved.begin(), resolved.end(), [&](const std::string& assetId) {
            return excluded.contains(assetId);
        }),
        resolved.end());

    for (const auto& assetId : editorPickerSelectedAssetIds_) {
        if (std::find(resolved.begin(), resolved.end(), assetId) == resolved.end()) {
            resolved.push_back(assetId);
        }
    }
    return resolved;
}

std::vector<std::string> VengeApp::resolveImportMappingSelectedAssetIds(const EditorImportMappingItem& item) const {
    const std::string ext = toLowerCopy(item.filePath.extension().string());
    const std::vector<std::string> allowedTypes = ext == ".mp3" ? std::vector<std::string>{"mp3"} : std::vector<std::string>{"jpg", "png"};
    const std::vector<std::string> noEligibleFilter;
    auto resolved = resolveAssetIdsForGroups(item.selectedGroupIds, allowedTypes, noEligibleFilter);
    const std::unordered_set<std::string> excluded(item.excludedAssetIds.begin(), item.excludedAssetIds.end());
    resolved.erase(
        std::remove_if(resolved.begin(), resolved.end(), [&](const std::string& assetId) {
            return excluded.contains(assetId);
        }),
        resolved.end());

    for (const auto& assetId : item.selectedAssetIds) {
        const auto catalogIt = catalogById_.find(assetId);
        if (catalogIt == catalogById_.end()) {
            continue;
        }
        if (std::find(allowedTypes.begin(), allowedTypes.end(), catalogIt->second.type) == allowedTypes.end()) {
            continue;
        }
        if (std::find(resolved.begin(), resolved.end(), assetId) == resolved.end()) {
            resolved.push_back(assetId);
        }
    }
    return resolved;
}

std::vector<const AssetCatalogEntry*> VengeApp::buildEditorAvailableAssets() const {
    std::vector<const AssetCatalogEntry*> results;
    const std::string search = toLowerCopy(std::string(editorPickerSearchBuffer_.data()));
    const auto typeVisible = [&](const AssetCatalogEntry& asset) {
        return (asset.type == "jpg" && editorShowJpgAssets_) ||
            (asset.type == "png" && editorShowPngAssets_) ||
            (asset.type == "mp3" && editorShowMp3Assets_);
    };

    if (editorAssetSourceMode_ == EditorAssetSourceMode::Base) {
        for (const auto& asset : catalog_) {
            if (!typeVisible(asset)) {
                continue;
            }
            if (!search.empty()) {
                const std::string haystack = toLowerCopy(asset.filename + " " + asset.folder + " " + asset.type);
                if (haystack.find(search) == std::string::npos) {
                    continue;
                }
            }
            results.push_back(&asset);
        }
        return results;
    }

    if (editorSourceModId_.empty()) {
        return results;
    }
    const auto modIt = mods_.find(editorSourceModId_);
    if (modIt == mods_.end()) {
        return results;
    }

    for (const auto& assetId : modIt->second.manifest.assetIds) {
        const auto catalogIt = catalogById_.find(assetId);
        if (catalogIt == catalogById_.end()) {
            continue;
        }
        const auto& asset = catalogIt->second;
        if (!typeVisible(asset)) {
            continue;
        }
        if (!search.empty()) {
            const std::string haystack = toLowerCopy(asset.filename + " " + asset.folder + " " + asset.type + " " + modIt->second.manifest.displayName);
            if (haystack.find(search) == std::string::npos) {
                continue;
            }
        }
        results.push_back(&asset);
    }

    std::sort(results.begin(), results.end(), [](const AssetCatalogEntry* a, const AssetCatalogEntry* b) {
        return toLowerCopy(a->filename) < toLowerCopy(b->filename);
    });
    return results;
}

std::vector<std::string> VengeApp::buildEditorDisplayedAssetIds() const {
    std::vector<std::string> assetIds;
    const ModLibraryItem* mod = editorMod();
    if (mod == nullptr) {
        return assetIds;
    }
    for (const auto& assetId : mod->manifest.assetIds) {
        const auto assetIt = catalogById_.find(assetId);
        if (assetIt == catalogById_.end()) {
            continue;
        }
        const auto& asset = assetIt->second;
        const bool visible =
            (asset.type == "jpg" && editorShowJpgAssets_) ||
            (asset.type == "png" && editorShowPngAssets_) ||
            (asset.type == "mp3" && editorShowMp3Assets_);
        bool groupVisible = true;
        if (!editorWorkspaceFilterGroupIds_.empty()) {
            groupVisible = false;
            for (const auto& groupId : editorWorkspaceFilterGroupIds_) {
                const BuiltInAssetGroup* group = findBuiltInAssetGroup(groupId);
                if (group != nullptr && std::find(group->assetIds.begin(), group->assetIds.end(), assetId) != group->assetIds.end()) {
                    groupVisible = true;
                    break;
                }
            }
        }
        if (visible && groupVisible) {
            assetIds.push_back(assetId);
        }
    }
    std::sort(assetIds.begin(), assetIds.end(), [&](const std::string& a, const std::string& b) {
        const auto aIt = catalogById_.find(a);
        const auto bIt = catalogById_.find(b);
        const std::string aName = aIt == catalogById_.end() ? a : aIt->second.filename;
        const std::string bName = bIt == catalogById_.end() ? b : bIt->second.filename;
        return toLowerCopy(aName) < toLowerCopy(bName);
    });
    return assetIds;
}

bool VengeApp::startAudioPreview(const AssetCatalogEntry& asset, const std::string& sourceId) {
    if (asset.type != "mp3") {
        return false;
    }

    const auto sourcePath = resolveSourcePath(asset, sourceId);
    if (!sourcePath.has_value()) {
        appendLog("Audio preview failed: source path unavailable.");
        return false;
    }

    stopAudioPreview();

    const std::wstring openCommand = L"open \"" + sourcePath->wstring() + L"\" type mpegvideo alias " + std::wstring(kAudioPreviewAlias);
    if (mciSendStringW(openCommand.c_str(), nullptr, 0, nullptr) != 0) {
        appendLog("Audio preview failed to open: " + sourcePath->string());
        return false;
    }

    const std::wstring playCommand = L"play " + std::wstring(kAudioPreviewAlias);
    if (mciSendStringW(playCommand.c_str(), nullptr, 0, nullptr) != 0) {
        mciSendStringW((L"close " + std::wstring(kAudioPreviewAlias)).c_str(), nullptr, 0, nullptr);
        appendLog("Audio preview failed to play: " + sourcePath->string());
        return false;
    }

    audioPreview_.assetId = asset.id;
    audioPreview_.sourceId = sourceId;
    audioPreview_.filePath = *sourcePath;
    audioPreview_.isPlaying = true;
    appendLog("Playing audio preview: " + asset.filename + " from " + sourceDisplayName(sourceId));
    return true;
}

void VengeApp::stopAudioPreview() {
    if (!audioPreview_.isPlaying && audioPreview_.filePath.empty()) {
        return;
    }

    mciSendStringW((L"stop " + std::wstring(kAudioPreviewAlias)).c_str(), nullptr, 0, nullptr);
    mciSendStringW((L"close " + std::wstring(kAudioPreviewAlias)).c_str(), nullptr, 0, nullptr);
    audioPreview_ = {};
}

bool VengeApp::importModFolder(const fs::path& folderPath, const std::string& displayName, const std::string& importTypeHint) {
    if (!fs::exists(folderPath) || !fs::is_directory(folderPath)) {
        appendLog("Import failed: folder not found.");
        return false;
    }

    const std::string modId = makeModId(folderPath.filename().string());
    const fs::path destinationRoot = modsDir_ / modId;
    fs::create_directories(destinationRoot);

    ModLibraryItem mod{};
    mod.rootPath = destinationRoot;
    mod.manifest.modId = modId;
    mod.manifest.displayName = displayName.empty() ? folderPath.filename().string() : displayName;
    mod.manifest.originalImportType = importTypeHint;
    mod.manifest.importedAt = timestampNow();
    mod.manifest.rootImportId = modId;
    mod.manifest.effectiveVersionId = "original";

    ModVersionManifest originalVersion{};
    originalVersion.versionId = "original";
    originalVersion.parentVersionId.clear();
    originalVersion.kind = "original";
    originalVersion.immutable = true;
    originalVersion.createdAt = mod.manifest.importedAt;
    originalVersion.rootRelativePath = "versions/original";
    mod.manifest.versions.push_back(originalVersion);

    for (const auto& fileEntry : fs::recursive_directory_iterator(folderPath)) {
        if (!fileEntry.is_regular_file()) {
            continue;
        }

        if (!isV1FileExtension(fileEntry.path())) {
            mod.manifest.warnings.push_back("Skipped non-v1 file: " + fileEntry.path().filename().string());
            continue;
        }

        const auto parsed = parseAssetIdentityFromPath(fileEntry.path());
        if (!parsed.has_value()) {
            mod.manifest.warnings.push_back("Skipped unrecognized path: " + fileEntry.path().string());
            continue;
        }

        const auto [folder, filename] = *parsed;
        const auto assetId = assetIdFromFolderAndFilename(folder, filename);
        if (!assetId.has_value()) {
            mod.manifest.warnings.push_back("Skipped unknown asset entry: " + folder + "/" + filename);
            continue;
        }

        const fs::path destination = destinationRoot / "versions" / "original" / "files" / "assets" / folder / "1" / filename;
        fs::create_directories(destination.parent_path());
        fs::copy_file(fileEntry.path(), destination, fs::copy_options::overwrite_existing);
    }

    scanVersionVariants(mod, mod.manifest.versions.front());
    rebuildEffectiveVariantsForMod(mod);

    if (mod.variantsByAssetId.empty()) {
        appendLog("Import did not find any valid V1 assets.");
        fs::remove_all(destinationRoot);
        return false;
    }

    mods_[modId] = mod;
    saveManifest(mods_.at(modId));
    rebuildVariantIndex();
    previewDirty_ = true;
    appendLog("Imported mod '" + mod.manifest.displayName + "' with assets: " + std::to_string(mod.manifest.assetIds.size()));
    return true;
}

bool VengeApp::exportSelectedCatalogAssets() {
    std::vector<std::string> assetIds = catalogSelectedAssetIds_;
    if (assetIds.empty() && selectedAssetIndex_ >= 0 && selectedAssetIndex_ < static_cast<int>(catalog_.size())) {
        assetIds.push_back(catalog_[static_cast<std::size_t>(selectedAssetIndex_)].id);
    }
    if (assetIds.empty()) {
        appendLog("Asset export skipped: nothing selected.");
        return false;
    }

    const auto destinationRoot = platform::pickFolder();
    if (!destinationRoot.has_value()) {
        return false;
    }

    fs::create_directories(*destinationRoot);
    std::vector<std::string> exportedPaths;
    int exportedCount = 0;

    for (const auto& assetId : assetIds) {
        const auto catalogIt = catalogById_.find(assetId);
        if (catalogIt == catalogById_.end()) {
            continue;
        }

        const auto& asset = catalogIt->second;
        const std::string sourceId = asset.id == detailsPreviewAssetId_ && !detailsPreviewSourceId_.empty()
            ? detailsPreviewSourceId_
            : selectedSourceForAsset(asset.id);
        const fs::path exportPath = *destinationRoot / "Venge Client" / fs::path(asset.deployRelativePath);

        bool success = false;
        if (sourceId == "base") {
            success = writeBaseAssetToPath(asset, exportPath);
        } else if (const auto sourcePath = resolveSourcePath(asset, sourceId); sourcePath.has_value()) {
            success = writeImportedAssetToPath(asset, *sourcePath, exportPath);
        }

        if (!success) {
            appendLog("Failed to export asset: " + asset.filename);
            continue;
        }

        exportedPaths.push_back("Source: " + sourceDisplayName(sourceId));
        exportedPaths.push_back("Target: Venge Client\\" + asset.deployRelativePath);
        exportedPaths.push_back("");
        ++exportedCount;
    }

    const fs::path infoPath = *destinationRoot / "venge_client_paths.txt";
    std::ofstream infoStream(infoPath, std::ios::trunc);
    if (infoStream.is_open()) {
        infoStream << "Exported Venge asset targets\n";
        infoStream << "---------------------------\n\n";
        for (const auto& line : exportedPaths) {
            infoStream << line << '\n';
        }
    }

    if (exportedCount == 0) {
        appendLog("Asset export failed: no selected assets could be written.");
        return false;
    }

    appendLog("Exported " + std::to_string(exportedCount) + " asset(s) to " + destinationRoot->string());
    return true;
}

bool VengeApp::ensureWorkingCopy(const std::string& modId) {
    const auto it = mods_.find(modId);
    if (it == mods_.end() || modId == kWorkspaceModId) {
        return false;
    }

    ModLibraryItem& mod = it->second;
    if (findVersion(mod.manifest, "working") != nullptr) {
        mod.manifest.effectiveVersionId = "working";
        rebuildEffectiveVariantsForMod(mod);
        saveManifest(mod);
        rebuildVariantIndex();
        return true;
    }

    const ModVersionManifest* originalVersion = findVersion(mod.manifest, "original");
    if (originalVersion == nullptr) {
        return false;
    }

    const fs::path sourceRoot = versionRootPath(mod, *originalVersion);
    const fs::path destinationRoot = mod.rootPath / "versions" / "working";
    if (fs::exists(destinationRoot)) {
        fs::remove_all(destinationRoot);
    }
    fs::create_directories(destinationRoot);
    if (fs::exists(sourceRoot / "files")) {
        fs::copy(sourceRoot / "files", destinationRoot / "files", fs::copy_options::recursive | fs::copy_options::overwrite_existing);
    }

    ModVersionManifest workingVersion{};
    workingVersion.versionId = "working";
    workingVersion.parentVersionId = originalVersion->versionId;
    workingVersion.kind = "working";
    workingVersion.immutable = false;
    workingVersion.createdAt = timestampNow();
    workingVersion.rootRelativePath = "versions/working";
    workingVersion.assetIds = originalVersion->assetIds;
    mod.manifest.versions.push_back(workingVersion);
    mod.manifest.effectiveVersionId = "working";

    scanVersionVariants(mod, mod.manifest.versions.back());
    rebuildEffectiveVariantsForMod(mod);
    saveManifest(mod);
    rebuildVariantIndex();
    appendLog("Created working copy for mod: " + mod.manifest.displayName);
    return true;
}

bool VengeApp::finalizeEditorSave() {
    ModLibraryItem* mod = editorMod();
    if (mod == nullptr) {
        return false;
    }
    mod->manifest.linkPromptCompleted = true;
    mod->manifest.linkedParentModId = editorPendingLinkedToMod_ ? editorPendingLinkedParentModId_ : "";
    mod->manifest.isDraft = false;
    saveManifest(*mod);
    appendLog("Saved editor mod metadata for: " + mod->manifest.displayName);
    if (editorLoadAfterSave_) {
        editorLoadAfterSave_ = false;
        if (!editorPendingLoadModId_.empty()) {
            loadLibraryModToClient(editorPendingLoadModId_);
            editorPendingLoadModId_.clear();
        }
    }
    return true;
}

bool VengeApp::removeMod(const std::string& modId) {
    const auto it = mods_.find(modId);
    if (it == mods_.end()) {
        return false;
    }

    fs::remove_all(it->second.rootPath);
    mods_.erase(it);

    for (auto profileIt = activeProfile_.begin(); profileIt != activeProfile_.end();) {
        if (profileIt->second == modId) {
            profileIt = activeProfile_.erase(profileIt);
        } else {
            ++profileIt;
        }
    }

    filterModIds_.erase(modId);
    if (selectedModId_ == modId) {
        selectedModId_.clear();
    }
    if (editorOpenModId_ == modId) {
        editorOpenModId_.clear();
        editorSelectedAssetIds_.clear();
        editorFocusedAssetId_.clear();
        clearEditorPreviewTexture();
        editorEditItems_.clear();
    }

    rebuildVariantIndex();
    previewDirty_ = true;
    saveProfile();
    appendLog("Removed mod: " + modId);
    return true;
}

bool VengeApp::renameMod(const std::string& modId, const std::string& newName) {
    const auto it = mods_.find(modId);
    if (it == mods_.end() || newName.empty()) {
        return false;
    }

    it->second.manifest.displayName = newName;
    saveManifest(it->second);
    appendLog("Renamed mod '" + modId + "' to '" + newName + "'");
    return true;
}

void VengeApp::render() {
    drainMainThreadQueue();
    if (previewDirty_ && !loadingState_.appStartup) {
        requestDeployPreviewRefresh();
    }

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::SetNextWindowViewport(viewport->ID);

    constexpr ImGuiWindowFlags windowFlags =
        ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_MenuBar |
        ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoBringToFrontOnFocus |
        ImGuiWindowFlags_NoNavFocus;

    ImGui::Begin("Venge Mod Manager", nullptr, windowFlags);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14.0f, 10.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(12.0f, 12.0f));

    if (ImGui::BeginMenuBar()) {
        if (ImGui::BeginMenu("More")) {
            if (ImGui::MenuItem("Open More Panel")) {
                showMoreWindow_ = true;
                previewDirty_ = true;
            }
            ImGui::EndMenu();
        }
        ImGui::EndMenuBar();
    }

    if (exclusiveOperationInFlight_ || loadingState_.deployApply || loadingState_.deployReset) {
        ImGui::BeginDisabled();
    }
    const float resetWidth = ImGui::CalcTextSize("Full Clean / Reset").x + ImGui::GetStyle().FramePadding.x * 2.0f + 8.0f;
    const float rightAlignedX = std::max(ImGui::GetCursorPosX(), ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - resetWidth);
    ImGui::SetCursorPosX(rightAlignedX);
    if (ImGui::Button("Full Clean / Reset")) {
        openFullCleanConfirmPopup_ = true;
    }
    if (exclusiveOperationInFlight_ || loadingState_.deployApply || loadingState_.deployReset) {
        ImGui::EndDisabled();
    }
    ImGui::Dummy(ImVec2(0.0f, 4.0f));

    if (!loadingState_.appStartup) {
        if (ImGui::BeginTabBar("MainTabs", ImGuiTabBarFlags_FittingPolicyResizeDown | ImGuiTabBarFlags_NoCloseWithMiddleMouseButton)) {
            const bool forceTabSelect = hasPendingTabSwitch_;
            if (ImGui::BeginTabItem("Mods", nullptr, forceTabSelect && requestedTab_ == MainTab::Mods ? ImGuiTabItemFlags_SetSelected : 0)) {
                ImGui::BeginChild("ModsTabBody", ImVec2(0.0f, 0.0f), false);
                renderModsTab();
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Groups", nullptr, forceTabSelect && requestedTab_ == MainTab::EasyModding ? ImGuiTabItemFlags_SetSelected : 0)) {
                ImGui::BeginChild("EasyModdingTabBody", ImVec2(0.0f, 0.0f), false);
                renderEasyModdingTab();
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Mod Editor", nullptr, forceTabSelect && requestedTab_ == MainTab::ModEditor ? ImGuiTabItemFlags_SetSelected : 0)) {
                ImGui::BeginChild("ModEditorTabBody", ImVec2(0.0f, 0.0f), false);
                renderModEditorTab();
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Asset Viewer", nullptr, forceTabSelect && requestedTab_ == MainTab::Catalog ? ImGuiTabItemFlags_SetSelected : 0)) {
                ImGui::BeginChild("CatalogTabBody", ImVec2(0.0f, 0.0f), false);
                renderCatalogTab();
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
            if (forceTabSelect) {
                hasPendingTabSwitch_ = false;
            }
        }
    } else {
        ImGui::Dummy(ImVec2(0.0f, 24.0f));
    }

    renderCreateModPopup();
    renderEditorAssetPickerPopup();
    renderEditorImportMappingPopup();
    renderEditorSavePopup();
    renderEditorImageEditPopup();
    renderEditorColorTexturePopup();
    renderEditorDeleteConfirmPopup();
    renderEditorLoadConfirmPopup();
    renderFullCleanConfirmPopup();
    renderGroupsAddPopup();
    renderMoreWindow();

    ImGui::PopStyleVar(2);
    ImGui::End();
    renderGroupsImageLightbox();
    renderBlockingOverlay();
}

void VengeApp::renderEasyModdingTab() {
    if (easyModdingEntries_.empty()) {
        renderCenteredEmptyState("Groups", "Curated presets and texture notes will appear here once the catalog is loaded.");
        return;
    }

    std::vector<const EasyModdingEntry*> visibleEntries;
    visibleEntries.reserve(easyModdingEntries_.size());
    for (const auto& entry : easyModdingEntries_) {
        if (!entry.isStandalone) {
            visibleEntries.push_back(&entry);
        }
    }
    if (visibleEntries.empty()) {
        renderCenteredEmptyState("Groups", "No curated groups are available yet.");
        return;
    }

    ImGui::TextColored(ImVec4(0.93f, 0.90f, 0.80f, 1.0f), "Groups");
    ImGui::TextDisabled("Select a group on the left, then review each texture with its in-game screenshot and base texture side by side.");
    ImGui::Dummy(ImVec2(0.0f, 10.0f));
    const EasyModdingEntry* selectedEntry = nullptr;
    for (const EasyModdingEntry* entry : visibleEntries) {
        if (entry->id == selectedEasyModdingEntryId_) {
            selectedEntry = entry;
            break;
        }
    }
    if (selectedEntry == nullptr) {
        selectedEntry = visibleEntries.front();
        selectedEasyModdingEntryId_ = selectedEntry->id;
    }

    float longestLabelWidth = 0.0f;
    for (const EasyModdingEntry* entry : visibleEntries) {
        longestLabelWidth = std::max(longestLabelWidth, ImGui::CalcTextSize(entry->title.c_str()).x);
    }
    const float listWidth = std::clamp(longestLabelWidth + 120.0f, 300.0f, 420.0f);
    const float fullHeight = std::max(260.0f, ImGui::GetContentRegionAvail().y - 4.0f);

    if (!ImGui::BeginTable("GroupsLayout", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoBordersInBody)) {
        return;
    }
    ImGui::TableSetupColumn("Selector", ImGuiTableColumnFlags_WidthFixed, listWidth);
    ImGui::TableSetupColumn("Details", ImGuiTableColumnFlags_WidthStretch, 0.0f);

    ImGui::TableNextColumn();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.04f, 0.20f, 0.25f, 0.84f));
    ImGui::BeginChild("EasyGroupsPanel", ImVec2(0.0f, fullHeight), false, ImGuiWindowFlags_AlwaysVerticalScrollbar);
    ImGui::TextDisabled("Groups");
    ImGui::Dummy(ImVec2(0.0f, 6.0f));
    if (ImGui::BeginTable("GroupsSelectorRows", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoBordersInBody)) {
        ImGui::TableSetupColumn("GroupName", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("GroupAdd", ImGuiTableColumnFlags_WidthFixed, 52.0f);
        for (const EasyModdingEntry* entry : visibleEntries) {
            ImGui::PushID(entry->id.c_str());
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            const bool isSelected = selectedEntry->id == entry->id;
            if (ImGui::Selectable(entry->title.c_str(), isSelected, 0, ImVec2(0.0f, 30.0f))) {
                selectedEasyModdingEntryId_ = entry->id;
                selectedEntry = entry;
            }
            ImGui::TableNextColumn();
            if (ImGui::SmallButton("Add")) {
                std::vector<std::string> assetIds;
                assetIds.reserve(entry->assets.size());
                for (const auto& note : entry->assets) {
                    assetIds.push_back(note.assetId);
                }
                openGroupsAddFlow(entry->title, std::move(assetIds));
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::TableNextColumn();
    ImGui::BeginChild("EasyDetailsPanel", ImVec2(0.0f, fullHeight), false, ImGuiWindowFlags_AlwaysVerticalScrollbar);
    ImGui::TextColored(ImVec4(0.93f, 0.90f, 0.80f, 1.0f), "%s", selectedEntry->title.c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("[%s]", selectedEntry->badge.c_str());
    ImGui::SameLine();
    if (ImGui::SmallButton("Add Group To Project")) {
        std::vector<std::string> assetIds;
        assetIds.reserve(selectedEntry->assets.size());
        for (const auto& note : selectedEntry->assets) {
            assetIds.push_back(note.assetId);
        }
        openGroupsAddFlow(selectedEntry->title, std::move(assetIds));
    }
    ImGui::TextDisabled("%s", selectedEntry->summary.c_str());
    ImGui::Dummy(ImVec2(0.0f, 12.0f));

    const float rowGap = 18.0f;
    const float imageGap = 14.0f;
    const float detailsWidth = std::max(720.0f, ImGui::GetContentRegionAvail().x - 8.0f);
    const float screenshotColumnWidth = std::clamp((detailsWidth - imageGap) * 0.63f, 420.0f, 980.0f);
    const float baseColumnWidth = std::max(340.0f, detailsWidth - screenshotColumnWidth - imageGap);
    const float screenshotHeightCap = 220.0f;
    const float baseHeightCap = 230.0f;

    for (const auto& note : selectedEntry->assets) {
        const auto catalogIt = catalogById_.find(note.assetId);
        const std::string fileLabel = catalogIt == catalogById_.end() ? note.title : catalogIt->second.filename;
        const std::string folderText = catalogIt == catalogById_.end() ? std::string() : ("Folder " + catalogIt->second.folder);
        const auto referenceImages = note.referenceKey.empty() ? std::vector<BaseAssetStore::EmbeddedReferenceImageEntry>{} : baseAssetStore_.embeddedReferenceImages(note.referenceKey);
        const bool allowSingleProbe = note.assetId.find("FattySky") == std::string::npos && note.assetId.find("FattySkybox") == std::string::npos;

        ImGui::PushID(note.assetId.c_str());
        ImGui::TextColored(ImVec4(0.80f, 0.88f, 0.88f, 1.0f), "%s", fileLabel.c_str());
        if (!folderText.empty()) {
            ImGui::SameLine();
            ImGui::TextDisabled("%s", folderText.c_str());
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Add to Project")) {
            openGroupsAddFlow(fileLabel, {note.assetId});
        }
        ImGui::Dummy(ImVec2(0.0f, 6.0f));

        const ImVec2 rowStart = ImGui::GetCursorScreenPos();
        const ImVec2 screenshotStart(rowStart.x, rowStart.y);

        float screenshotBottom = screenshotStart.y;
        if (!referenceImages.empty()) {
            float currentY = screenshotStart.y;
            for (const auto& imageEntry : referenceImages) {
                const std::string cacheKey = "easy_ref:" + imageEntry.name;
                const TextureHandle* texture = nullptr;
                if (const auto cacheIt = thumbnailCache_.find(cacheKey); cacheIt != thumbnailCache_.end()) {
                    texture = &cacheIt->second;
                } else if (const auto bytes = baseAssetStore_.embeddedReferenceImageBytes(imageEntry); bytes.has_value()) {
                    if (const auto loaded = loadTextureFromMemory(*bytes, 720)) {
                        thumbnailCache_[cacheKey] = *loaded;
                        texture = &thumbnailCache_[cacheKey];
                    }
                }
                if (texture != nullptr) {
                    const float scale = std::min(screenshotColumnWidth / static_cast<float>(texture->width), screenshotHeightCap / static_cast<float>(texture->height));
                    const float drawWidth = static_cast<float>(texture->width) * scale;
                    const float drawHeight = static_cast<float>(texture->height) * scale;
                    ImGui::SetCursorScreenPos(ImVec2(screenshotStart.x, currentY));
                    ImGui::Image((ImTextureID)(intptr_t)texture->textureId, ImVec2(drawWidth, drawHeight));
                    if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                        openGroupsLightboxForReference(imageEntry, fileLabel + " Reference");
                    }
                    if (allowSingleProbe && ImGui::IsItemHovered() && ImGui::GetIO().KeyCtrl && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
                        loadEasyModdingWhiteProbeAsset(note.assetId, fileLabel);
                    }
                    currentY += drawHeight + 10.0f;
                    screenshotBottom = currentY - 10.0f;
                }
            }
        } else {
            ImGui::SetCursorScreenPos(ImVec2(screenshotStart.x, screenshotStart.y + 12.0f));
            ImGui::TextDisabled("No embedded screenshot yet");
            screenshotBottom = screenshotStart.y + 36.0f;
        }

        float baseBottom = screenshotStart.y;
        if (catalogIt != catalogById_.end()) {
            if (const TextureHandle* baseTexture = ensureThumbnailTexture(catalogIt->second, "base")) {
                const float scale = std::min(baseColumnWidth / static_cast<float>(baseTexture->width), baseHeightCap / static_cast<float>(baseTexture->height));
                const float drawWidth = static_cast<float>(baseTexture->width) * scale;
                const float drawHeight = static_cast<float>(baseTexture->height) * scale;
                ImGui::SetCursorScreenPos(ImVec2(rowStart.x + screenshotColumnWidth + imageGap, screenshotStart.y));
                ImGui::Image((ImTextureID)(intptr_t)baseTexture->textureId, ImVec2(drawWidth, drawHeight));
                if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                    openGroupsLightboxForBase(catalogIt->second, fileLabel + " Base Texture");
                }
                if (allowSingleProbe && ImGui::IsItemHovered() && ImGui::GetIO().KeyCtrl && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
                    loadEasyModdingWhiteProbeAsset(note.assetId, fileLabel);
                }
                baseBottom = screenshotStart.y + drawHeight;
            }
        }

        if (!allowSingleProbe) {
            ImGui::SetCursorScreenPos(ImVec2(rowStart.x + screenshotColumnWidth + imageGap, std::max(baseBottom + 6.0f, screenshotStart.y + 18.0f)));
            ImGui::TextDisabled("Skyboxes excluded");
            baseBottom = ImGui::GetCursorScreenPos().y + ImGui::GetTextLineHeight();
        }

        const float rowBottom = std::max(screenshotBottom, baseBottom);
        ImGui::SetCursorScreenPos(ImVec2(rowStart.x, rowBottom + rowGap));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        ImGui::PopID();
    }

    ImGui::TextDisabled("Ctrl + Right Click a screenshot or base texture to instantly load a white probe for that texture.");
    ImGui::TextDisabled("Reference PNG source folder: %s", easyModdingRefsDir_.string().c_str());
    ImGui::EndChild();
    ImGui::EndTable();
}

void VengeApp::renderCatalogTab() {
    const char* filterNames[] = {"All", "Base", "Mod(s)"};
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Filter");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(150.0f);
    int filterIndex = static_cast<int>(activeFilter_);
    if (ImGui::Combo("##catalog_filter", &filterIndex, filterNames, IM_ARRAYSIZE(filterNames))) {
        activeFilter_ = static_cast<CatalogFilter>(filterIndex);
    }
    ImGui::SameLine();
    ImGui::Checkbox("JPEG", &showJpgAssets_);
    ImGui::SameLine();
    ImGui::Checkbox("PNG", &showPngAssets_);
    ImGui::SameLine();
    ImGui::Checkbox("MP3", &showMp3Assets_);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(320.0f);
    ImGui::InputTextWithHint("##catalog_search", "Search filename, folder, type", searchBuffer_.data(), searchBuffer_.size());
    if (activeFilter_ == CatalogFilter::All) {
        ImGui::SameLine();
        ImGui::Checkbox("Expand Variants", &expandVariantsInAll_);
    }

    if (activeFilter_ == CatalogFilter::Mods) {
        if (ImGui::TreeNode("Selected library mods")) {
            for (auto& [modId, mod] : mods_) {
                bool enabled = filterModIds_.contains(modId);
                if (ImGui::Checkbox(mod.manifest.displayName.c_str(), &enabled)) {
                    if (enabled) {
                        filterModIds_.insert(modId);
                    } else {
                        filterModIds_.erase(modId);
                    }
                }
            }
            ImGui::TreePop();
        }
    }

    const auto cards = buildCatalogCards();
    ImGui::Dummy(ImVec2(0.0f, 4.0f));
    if (ImGui::BeginTable("CatalogLayout", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Browser", ImGuiTableColumnFlags_WidthStretch, 0.68f);
        ImGui::TableSetupColumn("Details", ImGuiTableColumnFlags_WidthStretch, 0.32f);

        ImGui::TableNextColumn();
        ImGui::BeginChild("CatalogBrowserPanel", ImVec2(0.0f, 0.0f), false);
        renderCatalogGrid(cards);
        ImGui::EndChild();

        ImGui::TableNextColumn();
        ImGui::BeginChild("CatalogDetailsPanel", ImVec2(0.0f, 0.0f), false);
        renderCatalogDetails();
        ImGui::EndChild();

        ImGui::EndTable();
    }
}

void VengeApp::renderModEditorTab() {
    ModLibraryItem* mod = editorMod();
    if (mod == nullptr) {
        renderCenteredEmptyState("Mod Editor", "Open an existing mod or create a new draft to start building a mod.");
        centerCursorForWidth(260.0f);
        if (ImGui::Button("Create Mod", ImVec2(120.0f, 0.0f))) {
            std::snprintf(createModNameBuffer_.data(), createModNameBuffer_.size(), "%s", "New Mod");
            openCreateModPopup_ = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Load a Mod", ImVec2(120.0f, 0.0f))) {
            requestedTab_ = MainTab::Mods;
            hasPendingTabSwitch_ = true;
        }
        return;
    }

    auto beginImageEditSession = [&]() {
        editorEditItems_.clear();
        editorEditPreviewIndex_ = 0;
        editorEditSettings_ = {};
        clearEditorPreviewTexture();
        bool loadedSettingsFromRecord = false;

        for (const auto& assetId : selectedEditableImageAssetIds()) {
            const auto catalogIt = catalogById_.find(assetId);
            if (catalogIt == catalogById_.end()) {
                continue;
            }
            const auto currentPath = resolveSourcePath(catalogIt->second, mod->manifest.modId);
            const EditorAssetRecord* record = findEditorAssetRecord(*mod, assetId);
            std::optional<fs::path> sourcePath;
            if (record != nullptr && !record->originalRelativePath.empty()) {
                sourcePath = absolutePathFromRuntimeRelative(record->originalRelativePath);
            }
            if (!sourcePath.has_value() || !fs::exists(*sourcePath)) {
                sourcePath = resolveSourcePath(catalogIt->second, mod->manifest.modId);
            }
            if (!sourcePath.has_value()) {
                continue;
            }
            const auto originalImage = loadEditableImage(*sourcePath);
            if (!originalImage.has_value()) {
                continue;
            }
            if (!loadedSettingsFromRecord && record != nullptr) {
                editorEditSettings_.brightness = record->brightness;
                editorEditSettings_.contrast = record->contrast;
                editorEditSettings_.saturation = record->saturation;
                editorEditSettings_.blurRadius = record->blurRadius;
                loadedSettingsFromRecord = true;
            }
            editorEditItems_.push_back(EditorEditItem{assetId, *sourcePath, currentPath.value_or(*sourcePath), *originalImage});
        }

        if (!editorEditItems_.empty()) {
            editorEditPreviewDirty_ = true;
            openEditorImageEditPopup_ = true;
        }
    };

    const bool hasWorkingVersion = findVersion(mod->manifest, "working") != nullptr;
    ImGui::TextWrapped("%s", mod->manifest.displayName.c_str());
    if (!mod->manifest.isDraft) {
        ImGui::TextDisabled("Editing: %s", hasWorkingVersion ? "Working Copy" : "Original");
    }
    ImGui::Dummy(ImVec2(0.0f, 2.0f));

    if (ImGui::Button("Add From Base")) {
        editorAssetSourceMode_ = EditorAssetSourceMode::Base;
        editorPickerViewMode_ = EditorAssetPickerViewMode::Grid;
        editorPickerSelectedAssetIds_.clear();
        editorPickerSelectedGroupIds_.clear();
        editorPickerExcludedAssetIds_.clear();
        editorPickerSearchBuffer_.fill('\0');
        openEditorAssetPickerPopup_ = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Add From Mod")) {
        editorAssetSourceMode_ = EditorAssetSourceMode::Mod;
        editorPickerViewMode_ = EditorAssetPickerViewMode::Grid;
        editorPickerSelectedAssetIds_.clear();
        editorPickerSelectedGroupIds_.clear();
        editorPickerExcludedAssetIds_.clear();
        editorPickerSearchBuffer_.fill('\0');
        if (editorSourceModId_.empty() || editorSourceModId_ == mod->manifest.modId) {
            for (const auto& [modId, other] : mods_) {
                if (modId != mod->manifest.modId) {
                    editorSourceModId_ = modId;
                    break;
                }
            }
        }
        openEditorAssetPickerPopup_ = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Import Files")) {
        editorPendingImports_.clear();
        for (const auto& file : platform::pickFiles()) {
            if (!isSupportedEditorImportExtension(file)) {
                appendLog("Skipped invalid editor import file: " + file.filename().string());
                continue;
            }
            EditorImportMappingItem item{};
            item.filePath = file;
            editorPendingImports_.push_back(item);
        }
        if (!editorPendingImports_.empty()) {
            openEditorImportMappingPopup_ = true;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Add Color Texture")) {
        editorAssetSourceMode_ = EditorAssetSourceMode::Color;
        editorPickerViewMode_ = EditorAssetPickerViewMode::Grid;
        editorPickerSelectedAssetIds_.clear();
        editorPickerSelectedGroupIds_.clear();
        editorPickerExcludedAssetIds_.clear();
        editorPickerSearchBuffer_.fill('\0');
        openEditorAssetPickerPopup_ = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Load Mod")) {
        loadEditorModToClient();
    }
    ImGui::SameLine();
    if (ImGui::Button("Save")) {
        if (mod->manifest.linkPromptCompleted) {
            finalizeEditorSave();
        } else {
            editorPendingSaveModId_ = mod->manifest.modId;
            editorPendingLinkedToMod_ = !mod->manifest.linkedParentModId.empty();
            editorPendingLinkedParentModId_ = mod->manifest.linkedParentModId;
            openEditorSavePopup_ = true;
        }
    }
    ImGui::SameLine();
    ImGui::Checkbox("JPEG", &editorShowJpgAssets_);
    ImGui::SameLine();
    ImGui::Checkbox("PNG", &editorShowPngAssets_);
    ImGui::SameLine();
    ImGui::Checkbox("MP3", &editorShowMp3Assets_);
    const std::array<std::string, 3> workspaceAllowedTypes = {"jpg", "png", "mp3"};
    const auto workspaceGroups = matchingBuiltInGroupsForTypes(workspaceAllowedTypes);
    if (!workspaceGroups.empty()) {
        ImGui::Dummy(ImVec2(0.0f, 6.0f));
        ImGui::TextDisabled("Quick Groups");
        for (std::size_t index = 0; index < workspaceGroups.size(); ++index) {
            if (index > 0) {
                ImGui::SameLine();
            }
            bool enabled = editorWorkspaceFilterGroupIds_.contains(workspaceGroups[index]->id);
            if (ImGui::Checkbox((workspaceGroups[index]->label + "##workspace_group").c_str(), &enabled)) {
                if (enabled) {
                    editorWorkspaceFilterGroupIds_.insert(workspaceGroups[index]->id);
                } else {
                    editorWorkspaceFilterGroupIds_.erase(workspaceGroups[index]->id);
                }
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", workspaceGroups[index]->description.c_str());
            }
        }
    }

    if (ImGui::BeginTable("ModEditorLayout", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Workspace", ImGuiTableColumnFlags_WidthStretch, 0.62f);
        ImGui::TableSetupColumn("Inspector", ImGuiTableColumnFlags_WidthStretch, 0.38f);

        ImGui::TableNextColumn();
        ImGui::BeginChild("EditorWorkspaceGrid", ImVec2(0.0f, 0.0f), false);
        const auto assetIds = buildEditorDisplayedAssetIds();
        if (!editorSelectedAssetIds_.empty() && !ImGui::IsPopupOpen("Confirm Editor Asset Delete") &&
            !ImGui::IsPopupOpen("Image Editor") && ImGui::IsKeyPressed(ImGuiKey_Delete, false) && !ImGui::GetIO().WantTextInput) {
            pendingEditorDeleteAssetIds_ = editorSelectedAssetIds_;
            openEditorDeleteConfirmPopup_ = true;
        }
        if (assetIds.empty()) {
            renderCenteredEmptyState("Empty Workspace", "Add assets from the base game, another mod, or your own files to start building this mod.", 0.22f);
        } else {
            const float cardWidth = 168.0f;
            const float cardHeight = 204.0f;
            const float spacing = 12.0f;
            const int columns = std::max(1, static_cast<int>((ImGui::GetContentRegionAvail().x + spacing) / (cardWidth + spacing)));
            if (ImGui::BeginTable("EditorAssetGrid", columns, ImGuiTableFlags_SizingFixedFit)) {
                for (const auto& assetId : assetIds) {
                    const auto& asset = catalogById_.at(assetId);
                    ImGui::TableNextColumn();
                    ImGui::PushID(assetId.c_str());
                    const ImVec2 start = ImGui::GetCursorScreenPos();
                    ImGui::InvisibleButton("EditorAssetCard", ImVec2(cardWidth, cardHeight));
                    const bool hovered = ImGui::IsItemHovered();
                    if (ImGui::IsItemClicked()) {
                        if (ImGui::GetIO().KeyShift) {
                            setEditorSelectionRange(assetIds, assetId);
                        } else if (ImGui::GetIO().KeyCtrl) {
                            toggleEditorSelection(assetId);
                        } else {
                            setEditorSelectionSingle(assetId);
                        }
                    }
                    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) {
                        setEditorSelectionSingle(assetId);
                        if (asset.type != "mp3") {
                            beginImageEditSession();
                        }
                    }

                    ImDrawList* drawList = ImGui::GetWindowDrawList();
                    const bool selected = isEditorAssetSelected(assetId);
                    ImU32 background = hovered ? IM_COL32(12, 67, 80, 230) : IM_COL32(7, 54, 66, 210);
                    ImU32 border = selected ? IM_COL32(42, 161, 152, 255) : IM_COL32(25, 87, 102, 150);
                    drawList->AddRectFilled(start, ImVec2(start.x + cardWidth, start.y + cardHeight), background, 10.0f);
                    drawList->AddRect(start, ImVec2(start.x + cardWidth, start.y + cardHeight), border, 10.0f, 0, selected ? 2.2f : 1.2f);
                    drawList->AddRectFilled(ImVec2(start.x + 14.0f, start.y + 14.0f), ImVec2(start.x + cardWidth - 14.0f, start.y + 140.0f), IM_COL32(0, 43, 54, 255), 8.0f);
                    if (asset.type != "mp3") {
                        if (const auto* texture = ensureThumbnailTexture(asset, mod->manifest.modId)) {
                            const float areaWidth = cardWidth - 28.0f;
                            const float areaHeight = 126.0f;
                            const float scale = std::min(areaWidth / static_cast<float>(texture->width), areaHeight / static_cast<float>(texture->height));
                            const float drawWidth = static_cast<float>(texture->width) * scale;
                            const float drawHeight = static_cast<float>(texture->height) * scale;
                            const ImVec2 min(start.x + 14.0f + (areaWidth - drawWidth) * 0.5f, start.y + 14.0f + (areaHeight - drawHeight) * 0.5f);
                            const ImVec2 max(min.x + drawWidth, min.y + drawHeight);
                            drawList->AddImage((ImTextureID)(intptr_t)texture->textureId, min, max);
                        } else {
                            drawList->AddText(ImVec2(start.x + 28.0f, start.y + 62.0f), IM_COL32(131, 148, 150, 255), "Preview unavailable");
                        }
                    } else {
                        drawList->AddText(ImVec2(start.x + 36.0f, start.y + 62.0f), IM_COL32(147, 161, 161, 255), "MP3");
                    }
                    drawList->AddText(ImVec2(start.x + 14.0f, start.y + 152.0f), IM_COL32(238, 232, 213, 255), truncateLabel(asset.filename, 22).c_str());
                    drawList->AddText(ImVec2(start.x + 14.0f, start.y + 176.0f), IM_COL32(131, 148, 150, 255), ("Folder " + asset.folder).c_str());
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
        }
        ImGui::EndChild();

        ImGui::TableNextColumn();
        ImGui::BeginChild("EditorInspectorPanel", ImVec2(0.0f, 0.0f), false);
        const auto editableSelected = selectedEditableImageAssetIds();
        if (!editorSelectedAssetIds_.empty()) {
            ImGui::Text("Selected: %d", static_cast<int>(editorSelectedAssetIds_.size()));
            if (!editableSelected.empty()) {
                if (ImGui::Button(editorSelectedAssetIds_.size() > 1 ? "Edit Selected Images" : "Edit Image")) {
                    beginImageEditSession();
                }
                ImGui::SameLine();
                if (ImGui::Button(editorSelectedAssetIds_.size() > 1 ? "Generate Color Textures" : "Generate Color Texture")) {
                    openEditorColorTextureFlow(editableSelected);
                }
                ImGui::SameLine();
            }
            if (ImGui::Button(editorSelectedAssetIds_.size() > 1 ? "Remove Selected" : "Remove Asset")) {
                pendingEditorDeleteAssetIds_ = editorSelectedAssetIds_;
                openEditorDeleteConfirmPopup_ = true;
            }
        }

        if (!editorFocusedAssetId_.empty() && catalogById_.contains(editorFocusedAssetId_)) {
            const auto& asset = catalogById_.at(editorFocusedAssetId_);
            const EditorAssetRecord* record = findEditorAssetRecord(*mod, asset.id);
            ImGui::SeparatorText("Details");
            ImGui::TextWrapped("%s", asset.filename.c_str());
            ImGui::Text("Type: %s", asset.type.c_str());
            ImGui::Text("Folder: %s", asset.folder.c_str());
            if (record != nullptr) {
                ImGui::Text("Added From: %s", record->sourceKind.c_str());
                if (!record->sourceModId.empty() && mods_.contains(record->sourceModId)) {
                    ImGui::TextWrapped("Source Mod: %s", mods_.at(record->sourceModId).manifest.displayName.c_str());
                }
            }
            if (asset.type != "mp3") {
                if (const auto* texture = ensureDetailTexture(asset, mod->manifest.modId)) {
                    const float availableWidth = ImGui::GetContentRegionAvail().x;
                    const float maxHeight = 220.0f;
                    const float scale = std::min(availableWidth / static_cast<float>(texture->width), maxHeight / static_cast<float>(texture->height));
                    ImGui::Image((ImTextureID)(intptr_t)texture->textureId, ImVec2(texture->width * scale, texture->height * scale));
                } else if (loadingState_.editorDetail) {
                    drawSpinner("##EditorDetailSpinner", 12.0f, 3.0f, IM_COL32(132, 185, 255, 255));
                    ImGui::SameLine();
                    ImGui::TextDisabled("Generating preview...");
                } else {
                    ImGui::TextDisabled("Preview unavailable");
                }
            } else {
                ImGui::BeginChild("EditorAudioPreview", ImVec2(0.0f, 96.0f), true);
                if (audioPreview_.isPlaying && audioPreview_.assetId == asset.id && audioPreview_.sourceId == mod->manifest.modId) {
                    ImGui::TextColored(ImVec4(0.52f, 0.82f, 0.58f, 1.0f), "Currently playing");
                } else {
                    ImGui::TextDisabled("Stopped");
                }
                if (ImGui::Button("Play")) {
                    startAudioPreview(asset, mod->manifest.modId);
                }
                ImGui::SameLine();
                if (ImGui::Button("Stop")) {
                    stopAudioPreview();
                }
                ImGui::EndChild();
            }

            if (editorSelectedAssetIds_.size() == 1) {
                if (ImGui::Button("Replace From File...")) {
                    if (const auto file = platform::pickFile()) {
                        replaceEditorAssetFromFile(asset, *file);
                    }
                }
                if (asset.type != "mp3") {
                    ImGui::SameLine();
                    if (ImGui::Button("Generate Color Texture")) {
                        openEditorColorTextureFlow({asset.id});
                    }
                }
            }
        } else {
            ImGui::SeparatorText("Details");
            ImGui::TextDisabled("Select an asset in the workspace to inspect or edit it.");
        }
        ImGui::EndChild();
        ImGui::EndTable();
    }
}

void VengeApp::renderCreateModPopup() {
    if (openCreateModPopup_) {
        ImGui::OpenPopup("Create Mod");
        openCreateModPopup_ = false;
    }
    if (ImGui::BeginPopupModal("Create Mod", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextWrapped("Create a new draft mod and open it in the Mod Editor.");
        ImGui::InputText("Mod Name", createModNameBuffer_.data(), createModNameBuffer_.size());
        if (ImGui::Button("Create", ImVec2(120.0f, 0.0f))) {
            createDraftMod(createModNameBuffer_.data());
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120.0f, 0.0f))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void VengeApp::renderGroupsAddPopup() {
    if (openGroupsAddPopup_) {
        ImGui::OpenPopup("Add To Project");
        openGroupsAddPopup_ = false;
    }

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 modalMargin(96.0f, 76.0f);
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + modalMargin.x, viewport->Pos.y + modalMargin.y), ImGuiCond_Appearing);
    ImGui::SetNextWindowSize(ImVec2(viewport->Size.x - modalMargin.x * 2.0f, viewport->Size.y - modalMargin.y * 2.0f), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("Add To Project", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
        return;
    }

    ImGui::TextWrapped("Add \"%s\" into the current Mod Editor project, or create a new project first.", groupsAddTargetLabel_.c_str());
    ImGui::TextDisabled("Assets selected: %d", static_cast<int>(groupsAddTargetAssetIds_.size()));
    if (editorMod() == nullptr) {
        ImGui::Dummy(ImVec2(0.0f, 4.0f));
        ImGui::TextUnformatted("New Project Name");
        ImGui::SetNextItemWidth(360.0f);
        ImGui::InputText("##groups_project_name", groupsAddProjectNameBuffer_.data(), groupsAddProjectNameBuffer_.size());
    } else {
        ImGui::TextDisabled("Current project: %s", editorMod()->manifest.displayName.c_str());
    }

    ImGui::Dummy(ImVec2(0.0f, 8.0f));
    ImGui::TextUnformatted("Source");
    ImGui::RadioButton("Base texture", &groupsAddSourceModeIndex_, 0);
    ImGui::RadioButton("Edited version from library mod", &groupsAddSourceModeIndex_, 1);
    ImGui::RadioButton("Import file", &groupsAddSourceModeIndex_, 2);

    if (groupsAddSourceModeIndex_ == 1) {
        std::string preview = groupsAddSelectedModId_.empty() ? "Select a mod" : sourceDisplayName(groupsAddSelectedModId_);
        if (ImGui::BeginCombo("Library Mod", preview.c_str())) {
            for (const auto& [modId, mod] : mods_) {
                if (editorMod() != nullptr && modId == editorMod()->manifest.modId) {
                    continue;
                }
                const bool selected = groupsAddSelectedModId_ == modId;
                if (ImGui::Selectable(mod.manifest.displayName.c_str(), selected)) {
                    groupsAddSelectedModId_ = modId;
                }
            }
            ImGui::EndCombo();
        }
    } else if (groupsAddSourceModeIndex_ == 2) {
        if (ImGui::Button("Choose File...", ImVec2(140.0f, 0.0f))) {
            if (const auto file = platform::pickFile()) {
                groupsAddImportFile_ = *file;
            }
        }
        ImGui::SameLine();
        ImGui::TextDisabled("%s", groupsAddImportFile_.empty() ? "No file selected" : groupsAddImportFile_.filename().string().c_str());
    }

    const bool hasProjectName = editorMod() != nullptr || std::string(groupsAddProjectNameBuffer_.data()).size() > 0;
    const bool sourceReady =
        groupsAddSourceModeIndex_ == 0 ||
        (groupsAddSourceModeIndex_ == 1 && !groupsAddSelectedModId_.empty()) ||
        (groupsAddSourceModeIndex_ == 2 && !groupsAddImportFile_.empty());
    if (!(hasProjectName && sourceReady)) {
        ImGui::BeginDisabled();
    }
    if (ImGui::Button("Add To Project", ImVec2(160.0f, 0.0f))) {
        if (applyGroupsAddToProject()) {
            ImGui::CloseCurrentPopup();
        }
    }
    if (!(hasProjectName && sourceReady)) {
        ImGui::EndDisabled();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(120.0f, 0.0f))) {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void VengeApp::renderGroupsImageLightbox() {
    if (!groupsLightboxVisible_ && !groupsLightboxClosing_) {
        return;
    }

    const float delta = ImGui::GetIO().DeltaTime * 6.0f;
    if (groupsLightboxClosing_) {
        groupsLightboxAlpha_ = std::max(0.0f, groupsLightboxAlpha_ - delta);
        if (groupsLightboxAlpha_ <= 0.0f) {
            groupsLightboxClosing_ = false;
            groupsLightboxVisible_ = false;
            groupsLightboxTitle_.clear();
            if (groupsLightboxTexture_.has_value()) {
                releaseTexture(groupsLightboxTexture_->textureId);
                groupsLightboxTexture_.reset();
            }
            return;
        }
    } else {
        groupsLightboxAlpha_ = std::min(1.0f, groupsLightboxAlpha_ + delta);
    }

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 overlayPos = viewport->Pos;
    const ImVec2 overlaySize = viewport->Size;

    ImGui::SetNextWindowPos(overlayPos);
    ImGui::SetNextWindowSize(overlaySize);
    ImGui::SetNextWindowBgAlpha(0.80f * groupsLightboxAlpha_);
    constexpr ImGuiWindowFlags overlayFlags =
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings;
    ImGui::Begin("##GroupsLightboxOverlay", nullptr, overlayFlags);
    if (groupsLightboxAlpha_ > 0.92f && ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        groupsLightboxClosing_ = true;
    }

    if (groupsLightboxTexture_.has_value()) {
        const float padding = 56.0f;
        const float availableWidth = overlaySize.x - padding * 2.0f;
        const float availableHeight = overlaySize.y - padding * 2.0f - 42.0f;
        const float scale = std::min(availableWidth / static_cast<float>(groupsLightboxTexture_->width), availableHeight / static_cast<float>(groupsLightboxTexture_->height));
        const ImVec2 drawSize(groupsLightboxTexture_->width * scale, groupsLightboxTexture_->height * scale);
        ImGui::SetCursorPos(ImVec2((overlaySize.x - drawSize.x) * 0.5f, 18.0f));
        ImGui::TextColored(ImVec4(0.93f, 0.90f, 0.80f, groupsLightboxAlpha_), "%s", groupsLightboxTitle_.c_str());
        ImGui::SetCursorPos(ImVec2((overlaySize.x - drawSize.x) * 0.5f, (overlaySize.y - drawSize.y) * 0.5f));
        ImGui::Image((ImTextureID)(intptr_t)groupsLightboxTexture_->textureId, drawSize);
    }
    ImGui::End();
}

void VengeApp::openGroupsLightboxForReference(const BaseAssetStore::EmbeddedReferenceImageEntry& imageEntry, const std::string& title) {
    if (groupsLightboxTexture_.has_value()) {
        releaseTexture(groupsLightboxTexture_->textureId);
        groupsLightboxTexture_.reset();
    }
    if (const auto bytes = baseAssetStore_.embeddedReferenceImageBytes(imageEntry); bytes.has_value()) {
        groupsLightboxTexture_ = loadTextureFromMemory(*bytes, 2048);
    }
    if (!groupsLightboxTexture_.has_value()) {
        return;
    }
    groupsLightboxTitle_ = title;
    groupsLightboxVisible_ = true;
    groupsLightboxClosing_ = false;
    groupsLightboxAlpha_ = 0.0f;
}

void VengeApp::openGroupsLightboxForBase(const AssetCatalogEntry& asset, const std::string& title) {
    if (groupsLightboxTexture_.has_value()) {
        releaseTexture(groupsLightboxTexture_->textureId);
        groupsLightboxTexture_.reset();
    }
    if (asset.type == "mp3") {
        return;
    }
    if (const auto bytes = baseAssetStore_.embeddedTextureBytes(asset.id); bytes.has_value()) {
        groupsLightboxTexture_ = loadTextureFromMemory(*bytes, 2048);
    } else if (const auto path = baseAssetStore_.externalBasePath(asset); path.has_value()) {
        groupsLightboxTexture_ = loadTextureFromImage(*path, 2048);
    }
    if (!groupsLightboxTexture_.has_value()) {
        return;
    }
    groupsLightboxTitle_ = title;
    groupsLightboxVisible_ = true;
    groupsLightboxClosing_ = false;
    groupsLightboxAlpha_ = 0.0f;
}

void VengeApp::renderEditorAssetPickerPopup() {
    if (openEditorAssetPickerPopup_) {
        const char* openName =
            editorAssetSourceMode_ == EditorAssetSourceMode::Base ? "Add Assets From Base" :
            editorAssetSourceMode_ == EditorAssetSourceMode::Mod ? "Add Assets From Mod" :
            "Add Color Texture";
        ImGui::OpenPopup(openName);
        openEditorAssetPickerPopup_ = false;
    }

    const char* popupName =
        editorAssetSourceMode_ == EditorAssetSourceMode::Base ? "Add Assets From Base" :
        editorAssetSourceMode_ == EditorAssetSourceMode::Mod ? "Add Assets From Mod" :
        "Add Color Texture";
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 modalMargin(72.0f, 56.0f);
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + modalMargin.x, viewport->Pos.y + modalMargin.y), ImGuiCond_Appearing);
    ImGui::SetNextWindowSize(ImVec2(viewport->Size.x - modalMargin.x * 2.0f, viewport->Size.y - modalMargin.y * 2.0f), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal(popupName, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
        return;
    }

    if (editorAssetSourceMode_ == EditorAssetSourceMode::Mod) {
        if (ImGui::BeginCombo("Source Mod", editorSourceModId_.empty() ? "Select a mod" : sourceDisplayName(editorSourceModId_).c_str())) {
            for (const auto& [modId, mod] : mods_) {
                if (editorMod() != nullptr && modId == editorMod()->manifest.modId) {
                    continue;
                }
                const bool selected = editorSourceModId_ == modId;
                if (ImGui::Selectable(mod.manifest.displayName.c_str(), selected)) {
                    editorSourceModId_ = modId;
                }
            }
            ImGui::EndCombo();
        }
    }

    const std::string gridToggleLabel = std::string(kIconGridView) + "##picker_grid";
    const std::string listToggleLabel = std::string(kIconListView) + "##picker_list";
    if (editorPickerViewMode_ == EditorAssetPickerViewMode::Grid) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.55f, 0.82f, 0.78f));
    }
    if (ImGui::Button(gridToggleLabel.c_str(), ImVec2(42.0f, 0.0f))) {
        editorPickerViewMode_ = EditorAssetPickerViewMode::Grid;
    }
    if (editorPickerViewMode_ == EditorAssetPickerViewMode::Grid) {
        ImGui::PopStyleColor();
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Grid view");
    }
    ImGui::SameLine();
    if (editorPickerViewMode_ == EditorAssetPickerViewMode::List) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.55f, 0.82f, 0.78f));
    }
    if (ImGui::Button(listToggleLabel.c_str(), ImVec2(42.0f, 0.0f))) {
        editorPickerViewMode_ = EditorAssetPickerViewMode::List;
    }
    if (editorPickerViewMode_ == EditorAssetPickerViewMode::List) {
        ImGui::PopStyleColor();
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("List view");
    }
    ImGui::SameLine();
    ImGui::InputTextWithHint("Search", "Search asset name or folder", editorPickerSearchBuffer_.data(), editorPickerSearchBuffer_.size());
    const auto availableAssets = buildEditorAvailableAssets();
    const std::string sourceId = editorAssetSourceMode_ == EditorAssetSourceMode::Mod ? editorSourceModId_ : "base";
    const auto eligibleAssetIds = eligibleEditorPickerAssetIds();
    auto resolvedPickerAssetIds = resolveEditorPickerSelectedAssetIds();
    std::unordered_set<std::string> resolvedPickerAssetSet(resolvedPickerAssetIds.begin(), resolvedPickerAssetIds.end());
    const std::array<std::string, 3> pickerAllowedTypes = {"jpg", "png", "mp3"};
    const auto pickerGroups = matchingBuiltInGroupsForTypes(pickerAllowedTypes);

    if (!pickerGroups.empty()) {
        ImGui::SeparatorText("Built-In Groups");
        for (std::size_t index = 0; index < pickerGroups.size(); ++index) {
            if (index > 0) {
                ImGui::SameLine();
            }
            bool enabled = editorPickerSelectedGroupIds_.contains(pickerGroups[index]->id);
            if (ImGui::Checkbox((pickerGroups[index]->label + "##picker_group").c_str(), &enabled)) {
                if (enabled) {
                    editorPickerSelectedGroupIds_.insert(pickerGroups[index]->id);
                } else {
                    editorPickerSelectedGroupIds_.erase(pickerGroups[index]->id);
                }
                std::vector<std::string> selectedGroupIds(editorPickerSelectedGroupIds_.begin(), editorPickerSelectedGroupIds_.end());
                std::vector<std::string> excludedAssetIds(editorPickerExcludedAssetIds_.begin(), editorPickerExcludedAssetIds_.end());
                pruneExcludedAssetIds(excludedAssetIds, selectedGroupIds, pickerAllowedTypes, eligibleAssetIds);
                editorPickerExcludedAssetIds_.clear();
                editorPickerExcludedAssetIds_.insert(excludedAssetIds.begin(), excludedAssetIds.end());
                resolvedPickerAssetIds = resolveEditorPickerSelectedAssetIds();
                resolvedPickerAssetSet = std::unordered_set<std::string>(resolvedPickerAssetIds.begin(), resolvedPickerAssetIds.end());
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", pickerGroups[index]->description.c_str());
            }
        }
        ImGui::TextDisabled("Selected groups: %zu | Resolved assets: %zu", editorPickerSelectedGroupIds_.size(), resolvedPickerAssetIds.size());
    }

    ImGui::BeginChild("EditorAssetPickerList", ImVec2(0.0f, -60.0f), true);
    if (availableAssets.empty()) {
        ImGui::Dummy(ImVec2(0.0f, 6.0f));
        renderCenteredEmptyState("No Matching Assets", "Try a different search or source mod to find assets you can add here.", 0.18f);
    } else if (editorPickerViewMode_ == EditorAssetPickerViewMode::List) {
        for (const AssetCatalogEntry* asset : availableAssets) {
            const bool selected = resolvedPickerAssetSet.contains(asset->id);
            if (ImGui::Selectable((asset->filename + "##pick_" + asset->id).c_str(), selected)) {
                if (editorPickerSelectedAssetIds_.contains(asset->id)) {
                    editorPickerSelectedAssetIds_.erase(asset->id);
                } else if (editorPickerExcludedAssetIds_.contains(asset->id)) {
                    editorPickerExcludedAssetIds_.erase(asset->id);
                } else if (selected) {
                    editorPickerExcludedAssetIds_.insert(asset->id);
                } else {
                    editorPickerSelectedAssetIds_.insert(asset->id);
                }
                resolvedPickerAssetIds = resolveEditorPickerSelectedAssetIds();
                resolvedPickerAssetSet = std::unordered_set<std::string>(resolvedPickerAssetIds.begin(), resolvedPickerAssetIds.end());
            }
            ImGui::SameLine(420.0f);
            ImGui::TextDisabled("%s | %s", asset->folder.c_str(), asset->type.c_str());
        }
    } else {
        const float cardWidth = 164.0f;
        const float cardHeight = 200.0f;
        const float spacing = 12.0f;
        const int columns = std::max(1, static_cast<int>((ImGui::GetContentRegionAvail().x + spacing) / (cardWidth + spacing)));
        if (ImGui::BeginTable("EditorPickerGrid", columns, ImGuiTableFlags_SizingFixedFit)) {
            for (const AssetCatalogEntry* asset : availableAssets) {
                ImGui::TableNextColumn();
                ImGui::PushID(asset->id.c_str());

                const ImVec2 start = ImGui::GetCursorScreenPos();
                ImGui::InvisibleButton("EditorPickerCard", ImVec2(cardWidth, cardHeight));
                const bool hovered = ImGui::IsItemHovered();
                const bool selected = resolvedPickerAssetSet.contains(asset->id);
                if (ImGui::IsItemClicked()) {
                    if (editorPickerSelectedAssetIds_.contains(asset->id)) {
                        editorPickerSelectedAssetIds_.erase(asset->id);
                    } else if (editorPickerExcludedAssetIds_.contains(asset->id)) {
                        editorPickerExcludedAssetIds_.erase(asset->id);
                    } else if (selected) {
                        editorPickerExcludedAssetIds_.insert(asset->id);
                    } else {
                        editorPickerSelectedAssetIds_.insert(asset->id);
                    }
                    resolvedPickerAssetIds = resolveEditorPickerSelectedAssetIds();
                    resolvedPickerAssetSet = std::unordered_set<std::string>(resolvedPickerAssetIds.begin(), resolvedPickerAssetIds.end());
                }

                ImDrawList* drawList = ImGui::GetWindowDrawList();
                const ImU32 background = hovered ? IM_COL32(12, 67, 80, 230) : IM_COL32(7, 54, 66, 210);
                const ImU32 border = selected ? IM_COL32(42, 161, 152, 255) : IM_COL32(25, 87, 102, 150);
                drawList->AddRectFilled(start, ImVec2(start.x + cardWidth, start.y + cardHeight), background, 10.0f);
                drawList->AddRect(start, ImVec2(start.x + cardWidth, start.y + cardHeight), border, 10.0f, 0, selected ? 2.2f : 1.2f);

                const ImVec2 previewMin(start.x + 14.0f, start.y + 14.0f);
                const ImVec2 previewMax(start.x + cardWidth - 14.0f, start.y + 140.0f);
                drawList->AddRectFilled(previewMin, previewMax, IM_COL32(0, 43, 54, 255), 8.0f);

                if (asset->type != "mp3") {
                    if (const auto* texture = ensureThumbnailTexture(*asset, sourceId)) {
                        const float areaWidth = previewMax.x - previewMin.x;
                        const float areaHeight = previewMax.y - previewMin.y;
                        const float scale = std::min(areaWidth / static_cast<float>(texture->width), areaHeight / static_cast<float>(texture->height));
                        const float drawWidth = static_cast<float>(texture->width) * scale;
                        const float drawHeight = static_cast<float>(texture->height) * scale;
                        const ImVec2 imageMin(previewMin.x + (areaWidth - drawWidth) * 0.5f, previewMin.y + (areaHeight - drawHeight) * 0.5f);
                        const ImVec2 imageMax(imageMin.x + drawWidth, imageMin.y + drawHeight);
                        drawList->AddImage((ImTextureID)(intptr_t)texture->textureId, imageMin, imageMax);
                    } else {
                        drawList->AddText(ImVec2(previewMin.x + 18.0f, previewMin.y + 44.0f), IM_COL32(131, 148, 150, 255), "Loading preview...");
                    }
                } else {
                    drawList->AddText(ImVec2(previewMin.x + 42.0f, previewMin.y + 46.0f), IM_COL32(147, 161, 161, 255), "MP3");
                }

                drawList->AddText(ImVec2(start.x + 14.0f, start.y + 152.0f), IM_COL32(238, 232, 213, 255), truncateLabel(asset->filename, 21).c_str());
                drawList->AddText(ImVec2(start.x + 14.0f, start.y + 176.0f), IM_COL32(131, 148, 150, 255), truncateLabel(asset->folder + " | " + asset->type, 22).c_str());
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }
    ImGui::EndChild();

    ImGui::TextDisabled("Selected: %d", static_cast<int>(resolvedPickerAssetIds.size()));

    const bool canAdd = !resolvedPickerAssetIds.empty() && (editorAssetSourceMode_ != EditorAssetSourceMode::Mod || !editorSourceModId_.empty());
    if (!canAdd) {
        ImGui::BeginDisabled();
    }
    if (ImGui::Button("Add Selected", ImVec2(140.0f, 0.0f))) {
        std::vector<std::string> added = resolvedPickerAssetIds;
        bool importedAny = false;
        if (editorAssetSourceMode_ == EditorAssetSourceMode::Color) {
            openEditorColorTextureFlow(added);
            editorPickerSelectedAssetIds_.clear();
            editorPickerSelectedGroupIds_.clear();
            editorPickerExcludedAssetIds_.clear();
            ImGui::CloseCurrentPopup();
        } else {
            for (const auto& assetId : added) {
                const auto catalogIt = catalogById_.find(assetId);
                if (catalogIt == catalogById_.end()) {
                    continue;
                }
                const auto& asset = catalogIt->second;
                if (editorAssetSourceMode_ == EditorAssetSourceMode::Base) {
                    importedAny |= addAssetToEditorFromSource(asset, "base", {}, "", asset.id);
                } else if (const auto path = resolveSourcePath(asset, editorSourceModId_); path.has_value()) {
                    importedAny |= addAssetToEditorFromSource(asset, "mod", *path, editorSourceModId_, asset.id);
                }
            }
            if (importedAny && !added.empty()) {
                appendLog("Added " + std::to_string(added.size()) + " asset(s) to editor.");
            }
            editorPickerSelectedAssetIds_.clear();
            editorPickerSelectedGroupIds_.clear();
            editorPickerExcludedAssetIds_.clear();
            ImGui::CloseCurrentPopup();
        }
    }
    if (!canAdd) {
        ImGui::EndDisabled();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(120.0f, 0.0f))) {
        editorPickerSelectedAssetIds_.clear();
        editorPickerSelectedGroupIds_.clear();
        editorPickerExcludedAssetIds_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void VengeApp::renderEditorImportMappingPopup() {
    if (openEditorImportMappingPopup_) {
        ImGui::OpenPopup("Map Imported Files");
        openEditorImportMappingPopup_ = false;
    }
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 modalMargin(72.0f, 56.0f);
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + modalMargin.x, viewport->Pos.y + modalMargin.y), ImGuiCond_Appearing);
    ImGui::SetNextWindowSize(ImVec2(viewport->Size.x - modalMargin.x * 2.0f, viewport->Size.y - modalMargin.y * 2.0f), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("Map Imported Files", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
        return;
    }

    ImGui::TextWrapped("Choose the correct Venge asset identity for each imported file.");
    ImGui::BeginChild("ImportMappingRows", ImVec2(0.0f, -52.0f), true);
    for (std::size_t index = 0; index < editorPendingImports_.size(); ++index) {
        auto& item = editorPendingImports_[index];
        ImGui::PushID(static_cast<int>(index));
        ImGui::SeparatorText(item.filePath.filename().string().c_str());
        ImGui::InputTextWithHint("Search", "Search matching asset name", item.searchBuffer.data(), item.searchBuffer.size());
        const std::string search = toLowerCopy(std::string(item.searchBuffer.data()));
        const std::string ext = toLowerCopy(item.filePath.extension().string());
        const bool sourceIsAudio = ext == ".mp3";
        const std::vector<std::string> allowedTypes = sourceIsAudio ? std::vector<std::string>{"mp3"} : std::vector<std::string>{"jpg", "png"};
        const auto importGroups = matchingBuiltInGroupsForTypes(allowedTypes);
        std::vector<const AssetCatalogEntry*> matchingAssets;
        matchingAssets.reserve(catalog_.size());
        for (const auto& asset : catalog_) {
            if (sourceIsAudio) {
                if (asset.type != "mp3") {
                    continue;
                }
            } else if (!isImageAssetType(asset.type)) {
                continue;
            }
            if (!search.empty()) {
                const std::string haystack = toLowerCopy(asset.filename + " " + asset.folder);
                if (haystack.find(search) == std::string::npos) {
                    continue;
                }
            }
            matchingAssets.push_back(&asset);
        }
        auto resolvedImportAssetIds = resolveImportMappingSelectedAssetIds(item);
        std::unordered_set<std::string> resolvedImportAssetSet(resolvedImportAssetIds.begin(), resolvedImportAssetIds.end());

        if (!importGroups.empty()) {
            for (std::size_t groupIndex = 0; groupIndex < importGroups.size(); ++groupIndex) {
                if (groupIndex > 0) {
                    ImGui::SameLine();
                }
                bool enabled = std::find(item.selectedGroupIds.begin(), item.selectedGroupIds.end(), importGroups[groupIndex]->id) != item.selectedGroupIds.end();
                if (ImGui::Checkbox((importGroups[groupIndex]->label + "##import_group").c_str(), &enabled)) {
                    if (enabled) {
                        item.selectedGroupIds.push_back(importGroups[groupIndex]->id);
                    } else {
                        item.selectedGroupIds.erase(
                            std::remove(item.selectedGroupIds.begin(), item.selectedGroupIds.end(), importGroups[groupIndex]->id),
                            item.selectedGroupIds.end());
                    }
                    const std::vector<std::string> noEligibleFilter;
                    pruneExcludedAssetIds(item.excludedAssetIds, item.selectedGroupIds, allowedTypes, noEligibleFilter);
                    resolvedImportAssetIds = resolveImportMappingSelectedAssetIds(item);
                    resolvedImportAssetSet = std::unordered_set<std::string>(resolvedImportAssetIds.begin(), resolvedImportAssetIds.end());
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", importGroups[groupIndex]->description.c_str());
                }
            }
            ImGui::TextDisabled("Selected groups: %zu | Resolved targets: %zu", item.selectedGroupIds.size(), resolvedImportAssetIds.size());
        }

        const float availableGridHeight = std::max(320.0f, ImGui::GetContentRegionAvail().y - 44.0f);
        ImGui::BeginChild("ImportMappingGrid", ImVec2(0.0f, availableGridHeight), true);
        if (matchingAssets.empty()) {
            ImGui::TextDisabled("No matching assets for this file yet.");
        } else {
            const float cardWidth = 164.0f;
            const float cardHeight = 200.0f;
            const float spacing = 12.0f;
            const int columns = std::max(1, static_cast<int>((ImGui::GetContentRegionAvail().x + spacing) / (cardWidth + spacing)));
            if (ImGui::BeginTable("ImportMappingAssetGrid", columns, ImGuiTableFlags_SizingFixedFit)) {
                for (const AssetCatalogEntry* asset : matchingAssets) {
                    ImGui::TableNextColumn();
                    ImGui::PushID(asset->id.c_str());

                    const ImVec2 start = ImGui::GetCursorScreenPos();
                    ImGui::InvisibleButton("ImportMappingCard", ImVec2(cardWidth, cardHeight));
                    const bool hovered = ImGui::IsItemHovered();
                    const bool selected = resolvedImportAssetSet.contains(asset->id);
                    if (ImGui::IsItemClicked()) {
                        if (std::find(item.selectedAssetIds.begin(), item.selectedAssetIds.end(), asset->id) != item.selectedAssetIds.end()) {
                            item.selectedAssetIds.erase(
                                std::remove(item.selectedAssetIds.begin(), item.selectedAssetIds.end(), asset->id),
                                item.selectedAssetIds.end());
                        } else if (std::find(item.excludedAssetIds.begin(), item.excludedAssetIds.end(), asset->id) != item.excludedAssetIds.end()) {
                            item.excludedAssetIds.erase(
                                std::remove(item.excludedAssetIds.begin(), item.excludedAssetIds.end(), asset->id),
                                item.excludedAssetIds.end());
                        } else if (selected) {
                            item.excludedAssetIds.push_back(asset->id);
                        } else {
                            item.selectedAssetIds.push_back(asset->id);
                        }
                        resolvedImportAssetIds = resolveImportMappingSelectedAssetIds(item);
                        resolvedImportAssetSet = std::unordered_set<std::string>(resolvedImportAssetIds.begin(), resolvedImportAssetIds.end());
                    }

                    ImDrawList* drawList = ImGui::GetWindowDrawList();
                    const ImU32 background = hovered ? IM_COL32(12, 67, 80, 230) : IM_COL32(7, 54, 66, 210);
                    const ImU32 border = selected ? IM_COL32(42, 161, 152, 255) : IM_COL32(25, 87, 102, 150);
                    drawList->AddRectFilled(start, ImVec2(start.x + cardWidth, start.y + cardHeight), background, 10.0f);
                    drawList->AddRect(start, ImVec2(start.x + cardWidth, start.y + cardHeight), border, 10.0f, 0, selected ? 2.2f : 1.2f);

                    const ImVec2 previewMin(start.x + 14.0f, start.y + 14.0f);
                    const ImVec2 previewMax(start.x + cardWidth - 14.0f, start.y + 140.0f);
                    drawList->AddRectFilled(previewMin, previewMax, IM_COL32(0, 43, 54, 255), 8.0f);

                    if (asset->type != "mp3") {
                        if (const auto* texture = ensureThumbnailTexture(*asset, "base")) {
                            const float areaWidth = previewMax.x - previewMin.x;
                            const float areaHeight = previewMax.y - previewMin.y;
                            const float scale = std::min(areaWidth / static_cast<float>(texture->width), areaHeight / static_cast<float>(texture->height));
                            const float drawWidth = static_cast<float>(texture->width) * scale;
                            const float drawHeight = static_cast<float>(texture->height) * scale;
                            const ImVec2 imageMin(previewMin.x + (areaWidth - drawWidth) * 0.5f, previewMin.y + (areaHeight - drawHeight) * 0.5f);
                            const ImVec2 imageMax(imageMin.x + drawWidth, imageMin.y + drawHeight);
                            drawList->AddImage((ImTextureID)(intptr_t)texture->textureId, imageMin, imageMax);
                        } else {
                            drawList->AddText(ImVec2(previewMin.x + 18.0f, previewMin.y + 44.0f), IM_COL32(131, 148, 150, 255), "Loading preview...");
                        }
                    } else {
                        drawList->AddText(ImVec2(previewMin.x + 42.0f, previewMin.y + 46.0f), IM_COL32(147, 161, 161, 255), "MP3");
                    }

                    drawList->AddText(ImVec2(start.x + 14.0f, start.y + 152.0f), IM_COL32(238, 232, 213, 255), truncateLabel(asset->filename, 21).c_str());
                    drawList->AddText(ImVec2(start.x + 14.0f, start.y + 176.0f), IM_COL32(131, 148, 150, 255), truncateLabel(asset->folder + " | " + asset->type, 22).c_str());
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
        }
        ImGui::EndChild();
        if (!resolvedImportAssetIds.empty()) {
            if (!item.selectedGroupIds.empty()) {
                std::vector<std::string> groupLabels;
                for (const auto& groupId : item.selectedGroupIds) {
                    if (const auto* group = findBuiltInAssetGroup(groupId)) {
                        groupLabels.push_back(group->label);
                    }
                }
                if (!groupLabels.empty()) {
                    ImGui::TextWrapped("Groups: %s", joinInline(groupLabels).c_str());
                }
            }
            if (!item.selectedAssetIds.empty()) {
                std::vector<std::string> manualLabels;
                for (const auto& assetId : item.selectedAssetIds) {
                    const auto catalogIt = catalogById_.find(assetId);
                    if (catalogIt != catalogById_.end()) {
                        manualLabels.push_back(catalogIt->second.filename + " (" + catalogIt->second.folder + ")");
                    }
                }
                if (!manualLabels.empty()) {
                    ImGui::TextWrapped("Manual: %s", joinInline(manualLabels).c_str());
                }
            }
            ImGui::TextDisabled("Resolved targets: %d", static_cast<int>(resolvedImportAssetIds.size()));
        }
        ImGui::Dummy(ImVec2(0.0f, 8.0f));
        ImGui::PopID();
    }
    ImGui::EndChild();

    const bool ready = std::all_of(editorPendingImports_.begin(), editorPendingImports_.end(), [&](const EditorImportMappingItem& item) {
        return !resolveImportMappingSelectedAssetIds(item).empty();
    });

    if (!ready) {
        ImGui::BeginDisabled();
    }
    if (ImGui::Button("Import", ImVec2(120.0f, 0.0f))) {
        ImGui::CloseCurrentPopup();
        requestImportMappedEditorFiles();
    }
    if (!ready) {
        ImGui::EndDisabled();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(120.0f, 0.0f))) {
        editorPendingImports_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void VengeApp::renderEditorColorTexturePopup() {
    if (openEditorColorTexturePopup_) {
        ImGui::OpenPopup("Generate Color Texture");
        openEditorColorTexturePopup_ = false;
    }

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 modalMargin(120.0f, 88.0f);
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + modalMargin.x, viewport->Pos.y + modalMargin.y), ImGuiCond_Appearing);
    ImGui::SetNextWindowSize(ImVec2(std::min(560.0f, viewport->Size.x - modalMargin.x * 2.0f), 300.0f), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("Generate Color Texture", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
        return;
    }

    ImGui::TextWrapped("Generate a 2x2 solid-color texture and apply it to the selected project asset targets.");
    ImGui::TextDisabled("Targets: %d", static_cast<int>(editorColorTargetAssetIds_.size()));
    ImGui::Dummy(ImVec2(0.0f, 8.0f));
    ImGui::ColorEdit4("Color", editorColorRgba_.data(), ImGuiColorEditFlags_DisplayRGB | ImGuiColorEditFlags_Float);

    bool appliedAny = false;
    if (ImGui::Button("Apply", ImVec2(140.0f, 0.0f))) {
        for (const auto& assetId : editorColorTargetAssetIds_) {
            const auto catalogIt = catalogById_.find(assetId);
            if (catalogIt == catalogById_.end()) {
                continue;
            }
            appliedAny = addColorAssetToEditor(catalogIt->second, editorColorRgba_) || appliedAny;
        }
        if (appliedAny) {
            appendLog("Generated color textures for " + std::to_string(editorColorTargetAssetIds_.size()) + " asset(s).");
            editorColorTargetAssetIds_.clear();
            requestedTab_ = MainTab::ModEditor;
            hasPendingTabSwitch_ = true;
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(120.0f, 0.0f))) {
        editorColorTargetAssetIds_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void VengeApp::renderEditorSavePopup() {
    if (openEditorSavePopup_) {
        ImGui::OpenPopup("Finalize Mod Save");
        openEditorSavePopup_ = false;
    }
    if (!ImGui::BeginPopupModal("Finalize Mod Save", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }

    ImGui::TextWrapped("Does this mod come from or stay linked to another mod in your library?");
    ImGui::Checkbox("Linked to another mod", &editorPendingLinkedToMod_);
    if (editorPendingLinkedToMod_) {
        const char* preview = editorPendingLinkedParentModId_.empty() || !mods_.contains(editorPendingLinkedParentModId_)
            ? "Select source mod"
            : mods_.at(editorPendingLinkedParentModId_).manifest.displayName.c_str();
        if (ImGui::BeginCombo("Source Mod", preview)) {
            for (const auto& [modId, mod] : mods_) {
                if (modId == editorPendingSaveModId_) {
                    continue;
                }
                const bool selected = editorPendingLinkedParentModId_ == modId;
                if (ImGui::Selectable(mod.manifest.displayName.c_str(), selected)) {
                    editorPendingLinkedParentModId_ = modId;
                }
            }
            ImGui::EndCombo();
        }
    }

    const bool canSave = !editorPendingLinkedToMod_ || !editorPendingLinkedParentModId_.empty();
    if (!canSave) {
        ImGui::BeginDisabled();
    }
    if (ImGui::Button("Save", ImVec2(120.0f, 0.0f))) {
        finalizeEditorSave();
        ImGui::CloseCurrentPopup();
    }
    if (!canSave) {
        ImGui::EndDisabled();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(120.0f, 0.0f))) {
        editorLoadAfterSave_ = false;
        editorPendingLoadModId_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void VengeApp::renderEditorImageEditPopup() {
    if (openEditorImageEditPopup_) {
        ImGui::OpenPopup("Image Editor");
        openEditorImageEditPopup_ = false;
        closeEditorImageEditPopupRequested_ = false;
    }
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 modalMargin(72.0f, 56.0f);
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + modalMargin.x, viewport->Pos.y + modalMargin.y), ImGuiCond_Appearing);
    ImGui::SetNextWindowSize(ImVec2(viewport->Size.x - modalMargin.x * 2.0f, viewport->Size.y - modalMargin.y * 2.0f), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("Image Editor", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
        return;
    }

    if (closeEditorImageEditPopupRequested_) {
        closeEditorImageEditPopupRequested_ = false;
        editorEditItems_.clear();
        clearEditorPreviewTexture();
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }

    if (editorEditItems_.empty()) {
        ImGui::TextDisabled("No editable images selected.");
        if (ImGui::Button("Close")) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
        return;
    }

    editorEditPreviewIndex_ = std::clamp(editorEditPreviewIndex_, 0, static_cast<int>(editorEditItems_.size()) - 1);
    const auto& previewItem = editorEditItems_[static_cast<std::size_t>(editorEditPreviewIndex_)];
    if (!ImGui::GetIO().WantTextInput && editorEditItems_.size() > 1) {
        if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, false)) {
            editorEditPreviewIndex_ = (editorEditPreviewIndex_ - 1 + static_cast<int>(editorEditItems_.size())) % static_cast<int>(editorEditItems_.size());
            editorEditPreviewDirty_ = true;
            clearEditorPreviewTexture();
        } else if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, false)) {
            editorEditPreviewIndex_ = (editorEditPreviewIndex_ + 1) % static_cast<int>(editorEditItems_.size());
            editorEditPreviewDirty_ = true;
            clearEditorPreviewTexture();
        }
    }
    if (editorEditPreviewDirty_ || !editorPreviewTexture_.has_value()) {
        requestEditorImagePreview();
    }

    const ImVec2 popupMin = ImGui::GetWindowPos();
    const ImVec2 popupMax(popupMin.x + ImGui::GetWindowSize().x, popupMin.y + ImGui::GetWindowSize().y);

    ImGui::TextWrapped("%s", catalogById_.at(previewItem.assetId).filename.c_str());
    if (editorEditItems_.size() > 1) {
        if (ImGui::ArrowButton("PrevImage", ImGuiDir_Left)) {
            editorEditPreviewIndex_ = (editorEditPreviewIndex_ - 1 + static_cast<int>(editorEditItems_.size())) % static_cast<int>(editorEditItems_.size());
            editorEditPreviewDirty_ = true;
            clearEditorPreviewTexture();
        }
        ImGui::SameLine();
        if (ImGui::ArrowButton("NextImage", ImGuiDir_Right)) {
            editorEditPreviewIndex_ = (editorEditPreviewIndex_ + 1) % static_cast<int>(editorEditItems_.size());
            editorEditPreviewDirty_ = true;
            clearEditorPreviewTexture();
        }
        ImGui::SameLine();
        ImGui::TextDisabled("%d of %d", editorEditPreviewIndex_ + 1, static_cast<int>(editorEditItems_.size()));
    }

    if (editorPreviewTexture_.has_value()) {
        ImGui::Image((ImTextureID)(intptr_t)editorPreviewTexture_->textureId, ImVec2(static_cast<float>(editorPreviewTexture_->width), static_cast<float>(editorPreviewTexture_->height)));
    } else if (loadingState_.editorImagePreview) {
        drawSpinner("##ImageEditPreviewSpinner", 14.0f, 3.0f, IM_COL32(132, 185, 255, 255));
        ImGui::SameLine();
        ImGui::TextDisabled("Rendering preview...");
    }

    bool changed = false;
    changed |= ImGui::SliderFloat("Brightness", &editorEditSettings_.brightness, -1.0f, 1.0f);
    changed |= ImGui::SliderFloat("Contrast", &editorEditSettings_.contrast, -1.0f, 3.0f);
    changed |= ImGui::SliderFloat("Saturation", &editorEditSettings_.saturation, 0.0f, 3.0f);
    changed |= ImGui::SliderInt("Blur", &editorEditSettings_.blurRadius, 0, 6);
    if (changed) {
        editorEditPreviewDirty_ = true;
    }
    if (ImGui::Button("Reset")) {
        editorEditSettings_ = {};
        editorEditPreviewDirty_ = true;
    }

    if (ImGui::Button("Apply", ImVec2(120.0f, 0.0f))) {
        requestApplyEditorImageEdits();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(120.0f, 0.0f))) {
        editorEditItems_.clear();
        clearEditorPreviewTexture();
        ImGui::CloseCurrentPopup();
    }

    const bool clickedOutside = ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
        !ImGui::IsAnyItemActive() &&
        !ImGui::IsMouseHoveringRect(popupMin, popupMax, false) &&
        !loadingState_.editorImageApply;
    if (clickedOutside) {
        requestApplyEditorImageEdits();
    }
    ImGui::EndPopup();
}

void VengeApp::renderEditorDeleteConfirmPopup() {
    if (openEditorDeleteConfirmPopup_) {
        ImGui::OpenPopup("Confirm Editor Asset Delete");
        openEditorDeleteConfirmPopup_ = false;
    }
    if (!ImGui::BeginPopupModal("Confirm Editor Asset Delete", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }

    const int count = static_cast<int>(pendingEditorDeleteAssetIds_.size());
    ImGui::TextWrapped(count > 1
        ? "Are you sure you want to delete these selected assets from the current mod?"
        : "Are you sure you want to delete this asset from the current mod?");
    ImGui::TextDisabled("This removes them from the current mod workspace only.");
    if (ImGui::Button(count > 1 ? "Delete Selected" : "Delete Asset", ImVec2(150.0f, 0.0f))) {
        const auto selectedCopy = pendingEditorDeleteAssetIds_;
        for (const auto& assetId : selectedCopy) {
            removeAssetFromEditor(assetId);
        }
        pendingEditorDeleteAssetIds_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(120.0f, 0.0f))) {
        pendingEditorDeleteAssetIds_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void VengeApp::renderEditorLoadConfirmPopup() {
    if (openEditorLoadConfirmPopup_) {
        ImGui::OpenPopup("Load Current Mod");
        openEditorLoadConfirmPopup_ = false;
    }
    if (!ImGui::BeginPopupModal("Load Current Mod", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }

    ImGui::TextWrapped("This mod is still a draft or has unsaved library metadata. Do you want to save it before loading it into the Venge Client folder?");
    if (ImGui::Button("Save Then Load", ImVec2(150.0f, 0.0f))) {
        editorLoadAfterSave_ = true;
        if (editorMod() != nullptr) {
            editorPendingSaveModId_ = editorMod()->manifest.modId;
            editorPendingLinkedToMod_ = !editorMod()->manifest.linkedParentModId.empty();
            editorPendingLinkedParentModId_ = editorMod()->manifest.linkedParentModId;
            if (editorMod()->manifest.linkPromptCompleted) {
                finalizeEditorSave();
            } else {
                openEditorSavePopup_ = true;
            }
        }
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Load Without Saving", ImVec2(170.0f, 0.0f))) {
        if (!editorPendingLoadModId_.empty()) {
            loadLibraryModToClient(editorPendingLoadModId_);
            editorPendingLoadModId_.clear();
        }
        editorLoadAfterSave_ = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(120.0f, 0.0f))) {
        editorPendingLoadModId_.clear();
        editorLoadAfterSave_ = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void VengeApp::renderFullCleanConfirmPopup() {
    if (openFullCleanConfirmPopup_) {
        ImGui::OpenPopup("Confirm Full Clean Reset");
        openFullCleanConfirmPopup_ = false;
    }
    if (!ImGui::BeginPopupModal("Confirm Full Clean Reset", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }

    ImGui::TextWrapped("Are you sure you want to remove all deployed asset files from every managed Venge Client folder?");
    ImGui::TextDisabled("This clears the Resource Swapper asset tree in each managed client target.");
    ImGui::Dummy(ImVec2(0.0f, 6.0f));
    if (ImGui::Button("Yes, Clear Everything", ImVec2(180.0f, 0.0f))) {
        requestFullCleanReset();
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(120.0f, 0.0f))) {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void VengeApp::renderCatalogGrid(const std::vector<CatalogCard>& cards) {
    if (cards.empty()) {
        renderCenteredEmptyState("No Assets Found", "Try a different filter, expand variants, or broaden your search to see more assets.");
        return;
    }

    const float cardWidth = 192.0f;
    const float cardHeight = 214.0f;
    const float cardSpacing = 14.0f;
    const float availableWidth = ImGui::GetContentRegionAvail().x;
    const int columnCount = std::max(1, static_cast<int>((availableWidth + cardSpacing) / (cardWidth + cardSpacing)));

    if (!ImGui::BeginTable("CatalogGrid", columnCount, ImGuiTableFlags_SizingFixedFit)) {
        return;
    }

    for (const auto& card : cards) {
        const auto& asset = catalog_[static_cast<std::size_t>(card.assetIndex)];
        const bool hasVariants = variantsByAssetId_.contains(asset.id) && !variantsByAssetId_.at(asset.id).empty();
        const bool isOverridden = selectedSourceForAsset(asset.id) != "base";
        const bool isSelectedAsset = isCatalogAssetSelected(asset.id);
        const bool isSelectedCard = isSelectedAsset && resolvedPreviewSourceForAsset(asset) == card.sourceId;
        const bool isCurrentSource = selectedSourceForAsset(asset.id) == card.sourceId;
        const std::string thumbnailKey = card.sourceId == "base"
            ? asset.id + "#base_thumb"
            : resolveSourcePath(asset, card.sourceId).has_value()
                ? resolveSourcePath(asset, card.sourceId)->generic_string() + "#thumb"
                : std::string{};

        ImGui::TableNextColumn();
        ImGui::PushID((asset.id + "::" + card.sourceId).c_str());

        const ImVec2 cardStart = ImGui::GetCursorScreenPos();
        const ImVec2 cardSize(cardWidth, cardHeight);
        ImGui::InvisibleButton("CatalogCard", cardSize);
        const bool hovered = ImGui::IsItemHovered();
        if (ImGui::IsItemClicked()) {
            if (ImGui::GetIO().KeyCtrl) {
                toggleCatalogSelection(asset.id, card.sourceId);
            } else {
                setCatalogSelectionSingle(asset.id, card.sourceId);
            }
        }

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImU32 background = IM_COL32(7, 54, 66, 210);
        if (hovered) {
            background = IM_COL32(12, 67, 80, 230);
        }
        if (isSelectedCard) {
            background = IM_COL32(19, 76, 92, 240);
        }

        ImU32 border = IM_COL32(25, 87, 102, 150);
        if (hasVariants) {
            border = IM_COL32(133, 153, 0, 210);
        }
        if (isOverridden) {
            border = IM_COL32(181, 137, 0, 230);
        }
        if (isSelectedCard) {
            border = IM_COL32(42, 161, 152, 255);
        }

        drawList->AddRectFilled(cardStart, ImVec2(cardStart.x + cardWidth, cardStart.y + cardHeight), background, 10.0f);
        drawList->AddRect(cardStart, ImVec2(cardStart.x + cardWidth, cardStart.y + cardHeight), border, 10.0f, 0, isSelectedCard ? 2.4f : 1.4f);

        const ImVec2 previewMin(cardStart.x + 14.0f, cardStart.y + 14.0f);
        const ImVec2 previewMax(cardStart.x + cardWidth - 14.0f, cardStart.y + 146.0f);
        drawList->AddRectFilled(previewMin, previewMax, IM_COL32(0, 43, 54, 255), 8.0f);

        if (!card.isAudio) {
            if (const auto* texture = ensureThumbnailTexture(asset, card.sourceId)) {
                const float availablePreviewWidth = previewMax.x - previewMin.x;
                const float availablePreviewHeight = previewMax.y - previewMin.y;
                const float scale = std::min(availablePreviewWidth / static_cast<float>(texture->width), availablePreviewHeight / static_cast<float>(texture->height));
                const float drawWidth = static_cast<float>(texture->width) * scale;
                const float drawHeight = static_cast<float>(texture->height) * scale;
                const ImVec2 imageMin(previewMin.x + (availablePreviewWidth - drawWidth) * 0.5f, previewMin.y + (availablePreviewHeight - drawHeight) * 0.5f);
                const ImVec2 imageMax(imageMin.x + drawWidth, imageMin.y + drawHeight);
                    drawList->AddImage((ImTextureID)(intptr_t)texture->textureId, imageMin, imageMax);
            } else if (!thumbnailKey.empty() && thumbnailRequestedKeys_.contains(thumbnailKey)) {
                drawList->AddText(ImVec2(previewMin.x + 32.0f, previewMin.y + 42.0f), IM_COL32(131, 148, 150, 255), "Loading preview...");
            } else {
                drawList->AddText(ImVec2(previewMin.x + 24.0f, previewMin.y + 42.0f), IM_COL32(131, 148, 150, 255), "Preview unavailable");
            }
        } else {
            for (int bar = 0; bar < 7; ++bar) {
                const float barHeight = 18.0f + static_cast<float>((bar % 3) * 16);
                const float x = previewMin.x + 18.0f + static_cast<float>(bar) * 18.0f;
                drawList->AddRectFilled(
                    ImVec2(x, previewMax.y - 16.0f - barHeight),
                    ImVec2(x + 10.0f, previewMax.y - 16.0f),
                    IM_COL32(38, 139, 210, 255),
                    4.0f);
            }
            drawList->AddText(ImVec2(previewMin.x + 16.0f, previewMin.y + 16.0f), IM_COL32(238, 232, 213, 255), "MP3 Preview");

            const ImVec2 controlMin(previewMax.x - 40.0f, previewMin.y + 10.0f);
            const ImVec2 controlMax(previewMax.x - 10.0f, previewMin.y + 40.0f);
            const bool controlHovered = ImGui::IsMouseHoveringRect(controlMin, controlMax);
            drawList->AddRectFilled(controlMin, controlMax, controlHovered ? IM_COL32(42, 161, 152, 220) : IM_COL32(38, 139, 210, 210), 6.0f);
            const bool playingThis = audioPreview_.isPlaying && audioPreview_.assetId == asset.id && audioPreview_.sourceId == card.sourceId;
            if (playingThis) {
                drawList->AddRectFilled(ImVec2(controlMin.x + 9.0f, controlMin.y + 8.0f), ImVec2(controlMax.x - 9.0f, controlMax.y - 8.0f), IM_COL32(0, 43, 54, 255), 2.0f);
            } else {
                drawList->AddTriangleFilled(
                    ImVec2(controlMin.x + 10.0f, controlMin.y + 7.0f),
                    ImVec2(controlMin.x + 10.0f, controlMax.y - 7.0f),
                    ImVec2(controlMax.x - 8.0f, controlMin.y + 15.0f),
                    IM_COL32(0, 43, 54, 255));
            }
            if (controlHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                if (playingThis) {
                    stopAudioPreview();
                } else {
                    startAudioPreview(asset, card.sourceId);
                }
            }
        }

        const std::string displayName = truncateLabel(card.title, 26);
        const std::string displaySubtitle = truncateLabel(card.subtitle, 28);
        drawList->AddText(ImVec2(cardStart.x + 14.0f, cardStart.y + 156.0f), IM_COL32(238, 232, 213, 255), displayName.c_str());
        drawList->AddText(ImVec2(cardStart.x + 14.0f, cardStart.y + 180.0f), IM_COL32(131, 148, 150, 255), displaySubtitle.c_str());

        ImGui::PopID();
    }

    ImGui::EndTable();
}

void VengeApp::renderCatalogDetails() {
    if (selectedAssetIndex_ < 0 || selectedAssetIndex_ >= static_cast<int>(catalog_.size())) {
        renderCenteredEmptyState("Asset Details", "Select an asset card to inspect it, preview available variants, and choose which source should be active.");
        return;
    }

    const auto& asset = catalog_[static_cast<std::size_t>(selectedAssetIndex_)];
    const int selectedCount = std::max(1, static_cast<int>(catalogSelectedAssetIds_.size()));
    const std::string currentSource = selectedSourceForAsset(asset.id);
    const std::string previewSource = resolvedPreviewSourceForAsset(asset);
    const bool hasVariants = variantsByAssetId_.contains(asset.id) && !variantsByAssetId_.at(asset.id).empty();

    if (selectedCount > 1) {
        ImGui::TextDisabled("Selected assets: %d", selectedCount);
    }
    ImGui::TextWrapped("%s", asset.filename.c_str());
    ImGui::TextDisabled("Previewing: %s", sourceDisplayName(previewSource).c_str());
    ImGui::Separator();

    if (asset.type != "mp3") {
        if (const auto* texture = ensureDetailTexture(asset, previewSource)) {
            const float availableWidth = ImGui::GetContentRegionAvail().x;
            const float maxHeight = 280.0f;
            const float scale = std::min(availableWidth / static_cast<float>(texture->width), maxHeight / static_cast<float>(texture->height));
            const ImVec2 imageSize(static_cast<float>(texture->width) * scale, static_cast<float>(texture->height) * scale);
            ImGui::Image((ImTextureID)(intptr_t)texture->textureId, imageSize);
        } else if (loadingState_.catalogDetail) {
            drawSpinner("##CatalogDetailSpinner", 13.0f, 3.0f, IM_COL32(132, 185, 255, 255));
            ImGui::SameLine();
            ImGui::TextDisabled("Generating preview...");
        } else {
            ImGui::TextDisabled("Image preview unavailable for this source.");
        }
    } else {
        ImGui::BeginChild("AudioPreviewBox", ImVec2(0.0f, 120.0f), true);
        ImGui::TextUnformatted("MP3 Preview");
        ImGui::TextDisabled("Source: %s", sourceDisplayName(previewSource).c_str());
        if (audioPreview_.isPlaying && audioPreview_.assetId == asset.id && audioPreview_.sourceId == previewSource) {
            ImGui::TextColored(ImVec4(0.52f, 0.82f, 0.58f, 1.0f), "Currently playing");
        } else {
            ImGui::TextDisabled("Stopped");
        }
        if (ImGui::Button("Play")) {
            startAudioPreview(asset, previewSource);
        }
        ImGui::SameLine();
        if (ImGui::Button("Stop")) {
            stopAudioPreview();
        }
        ImGui::EndChild();
    }

    ImGui::SeparatorText("Asset Info");
    ImGui::Text("Asset ID: %s", asset.id.c_str());
    ImGui::Text("Folder: %s", asset.folder.c_str());
    ImGui::Text("Type: %s", asset.type.c_str());
    ImGui::TextWrapped("Deploy Path: %s", asset.deployRelativePath.c_str());
    ImGui::TextWrapped("Base Source: %s", baseAssetStore_.describeBaseSource(asset).c_str());
    ImGui::Text("Available Variants: %d", hasVariants ? static_cast<int>(variantsByAssetId_.at(asset.id).size()) : 0);
    ImGui::Text("Active Source: %s", sourceDisplayName(currentSource).c_str());

    ImGui::SeparatorText("Choose Source");
    if (ImGui::RadioButton(("Base##" + asset.id).c_str(), currentSource == "base")) {
        stopAudioPreview();
        setSelectedSourceForAsset(asset.id, "base");
    }

    if (const auto variantIt = variantsByAssetId_.find(asset.id); variantIt != variantsByAssetId_.end()) {
        for (const auto& variant : variantIt->second) {
            const std::string label = sourceDisplayName(variant.modId) + "##" + asset.id + "::" + variant.modId;
            if (ImGui::RadioButton(label.c_str(), currentSource == variant.modId)) {
                stopAudioPreview();
                setSelectedSourceForAsset(asset.id, variant.modId);
            }
            ImGui::TextWrapped("  %s", variant.sourcePath.c_str());
        }
    } else {
        ImGui::TextDisabled("No imported mod variants for this asset yet.");
    }

    ImGui::Separator();
    if (ImGui::Button(selectedCount > 1 ? "Download Selected Assets" : "Download Asset")) {
        stopAudioPreview();
        exportSelectedCatalogAssets();
    }
}

void VengeApp::renderModsTab() {
    const auto modCards = buildModGridCards();
    if (!modCards.empty()) {
        centerCursorForWidth(280.0f);
        if (ImGui::Button("Import Mod")) {
            if (const auto folder = platform::pickFolder()) {
                pendingImportFolder_ = *folder;
                std::snprintf(importNameBuffer_.data(), importNameBuffer_.size(), "%s", folder->filename().string().c_str());
                openImportNamePopup_ = true;
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Create Mod")) {
            std::snprintf(createModNameBuffer_.data(), createModNameBuffer_.size(), "%s", "New Mod");
            openCreateModPopup_ = true;
        }
        ImGui::Dummy(ImVec2(0.0f, 4.0f));
    }

    renderModImportPopup();
    renderModRenamePopup();

    if (modCards.empty()) {
        renderCenteredEmptyState("No Mods Yet", "Import an existing mod or create a new one to start building your library.", 0.24f);
        centerCursorForWidth(280.0f);
        if (ImGui::Button("Import Mod", ImVec2(130.0f, 0.0f))) {
            if (const auto folder = platform::pickFolder()) {
                pendingImportFolder_ = *folder;
                std::snprintf(importNameBuffer_.data(), importNameBuffer_.size(), "%s", folder->filename().string().c_str());
                openImportNamePopup_ = true;
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Create Mod", ImVec2(130.0f, 0.0f))) {
            std::snprintf(createModNameBuffer_.data(), createModNameBuffer_.size(), "%s", "New Mod");
            openCreateModPopup_ = true;
        }
        return;
    }

    if (ImGui::BeginTable("ModsLayout", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Grid", ImGuiTableColumnFlags_WidthStretch, 0.7f);
        ImGui::TableSetupColumn("Details", ImGuiTableColumnFlags_WidthStretch, 0.3f);

        ImGui::TableNextColumn();
        ImGui::BeginChild("ModsGridPanel", ImVec2(0.0f, 0.0f), false);

        const float cardWidth = 170.0f;
        const float cardHeight = 206.0f;
        const float cardSpacing = 14.0f;
        const float availableWidth = ImGui::GetContentRegionAvail().x;
        const int columnCount = std::max(1, static_cast<int>((availableWidth + cardSpacing) / (cardWidth + cardSpacing)));

        if (ImGui::BeginTable("ModsGrid", columnCount, ImGuiTableFlags_SizingFixedFit)) {
            for (const auto& card : modCards) {
                const auto& mod = mods_.at(card.modId);
                const bool selected = selectedModId_ == card.modId;

                ImGui::TableNextColumn();
                ImGui::PushID(card.modId.c_str());

                const ImVec2 cardStart = ImGui::GetCursorScreenPos();
                const ImVec2 cardSize(cardWidth, cardHeight);
                ImGui::InvisibleButton("ModCard", cardSize);
                const bool hovered = ImGui::IsItemHovered();
                if (ImGui::IsItemClicked()) {
                    selectedModId_ = card.modId;
                    std::snprintf(renameBuffer_.data(), renameBuffer_.size(), "%s", mod.manifest.displayName.c_str());
                }
                if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) {
                    openModInEditor(card.modId);
                }

                if (ImGui::BeginPopupContextItem("ModCardContext")) {
                    if (ImGui::MenuItem("Load Mod")) {
                        loadLibraryModToClient(card.modId);
                        ImGui::CloseCurrentPopup();
                    }
                    if (ImGui::MenuItem("Open In Editor")) {
                        selectedModId_ = card.modId;
                        openModInEditor(card.modId);
                        ImGui::CloseCurrentPopup();
                    }
                    if (ImGui::MenuItem("Rename")) {
                        selectedModId_ = card.modId;
                        std::snprintf(renameBuffer_.data(), renameBuffer_.size(), "%s", mod.manifest.displayName.c_str());
                        openRenamePopup_ = true;
                    }
                    if (ImGui::MenuItem("Delete")) {
                        removeMod(card.modId);
                    }
                    ImGui::EndPopup();
                }

                ImDrawList* drawList = ImGui::GetWindowDrawList();
                ImU32 background = IM_COL32(7, 54, 66, 210);
                if (hovered) {
                    background = IM_COL32(12, 67, 80, 230);
                }
                if (selected) {
                    background = IM_COL32(19, 76, 92, 240);
                }

                ImU32 border = selected ? IM_COL32(42, 161, 152, 255) : IM_COL32(25, 87, 102, 150);
                drawList->AddRectFilled(cardStart, ImVec2(cardStart.x + cardWidth, cardStart.y + cardHeight), background, 10.0f);
                drawList->AddRect(cardStart, ImVec2(cardStart.x + cardWidth, cardStart.y + cardHeight), border, 10.0f, 0, selected ? 2.4f : 1.3f);

                const ImVec2 previewMin(cardStart.x + 14.0f, cardStart.y + 14.0f);
                const ImVec2 previewMax(cardStart.x + cardWidth - 14.0f, cardStart.y + 140.0f);
                drawList->AddRectFilled(previewMin, previewMax, IM_COL32(0, 43, 54, 255), 8.0f);

                if (!card.thumbnailAssetId.empty() && catalogById_.contains(card.thumbnailAssetId)) {
                    const auto& asset = catalogById_.at(card.thumbnailAssetId);
                    const auto sourcePath = resolveSourcePath(asset, card.modId);
                    const std::string thumbnailKey = sourcePath.has_value() ? sourcePath->generic_string() + "#thumb" : std::string{};
                    if (const auto* texture = ensureThumbnailTexture(asset, card.modId)) {
                        const float areaWidth = previewMax.x - previewMin.x;
                        const float areaHeight = previewMax.y - previewMin.y;
                        const float scale = std::min(areaWidth / static_cast<float>(texture->width), areaHeight / static_cast<float>(texture->height));
                        const float drawWidth = static_cast<float>(texture->width) * scale;
                        const float drawHeight = static_cast<float>(texture->height) * scale;
                        const ImVec2 imageMin(previewMin.x + (areaWidth - drawWidth) * 0.5f, previewMin.y + (areaHeight - drawHeight) * 0.5f);
                        const ImVec2 imageMax(imageMin.x + drawWidth, imageMin.y + drawHeight);
                        drawList->AddImage((ImTextureID)(intptr_t)texture->textureId, imageMin, imageMax);
                    } else if (!thumbnailKey.empty() && thumbnailRequestedKeys_.contains(thumbnailKey)) {
                        drawList->AddText(ImVec2(previewMin.x + 24.0f, previewMin.y + 52.0f), IM_COL32(131, 148, 150, 255), "Loading...");
                    }
                } else {
                    drawList->AddText(ImVec2(previewMin.x + 18.0f, previewMin.y + 52.0f), IM_COL32(131, 148, 150, 255), "No image");
                }

                const std::string displayName = truncateLabel(card.title, 20);
                drawList->AddText(ImVec2(cardStart.x + 14.0f, cardStart.y + 154.0f), IM_COL32(238, 232, 213, 255), displayName.c_str());
                drawList->AddText(ImVec2(cardStart.x + 14.0f, cardStart.y + 178.0f), IM_COL32(131, 148, 150, 255), card.subtitle.c_str());

                ImGui::PopID();
            }
            ImGui::EndTable();
        }

        ImGui::EndChild();

        ImGui::TableNextColumn();
        ImGui::BeginChild("ModsDetailsPanel", ImVec2(0.0f, 0.0f), false);
        if (!selectedModId_.empty() && mods_.contains(selectedModId_)) {
            auto& mod = mods_.at(selectedModId_);
            const bool hasWorkingCopy = findVersion(mod.manifest, "working") != nullptr;
            ImGui::TextWrapped("%s", mod.manifest.displayName.c_str());
            ImGui::Separator();
            ImGui::Text("Import Type: %s", mod.manifest.originalImportType.c_str());
            ImGui::Text("Imported At: %s", mod.manifest.importedAt.c_str());
            ImGui::Text("Assets: %zu", mod.manifest.assetIds.size());
            ImGui::Text("Current Version: %s", hasWorkingCopy ? "Working Copy" : "Original");
            if (mod.manifest.isDraft) {
                ImGui::TextColored(ImVec4(0.85f, 0.74f, 0.39f, 1.0f), "Draft mod");
            }

            bool filterSelected = filterModIds_.contains(mod.manifest.modId);
            if (ImGui::Checkbox("Use in Mod(s) Filter", &filterSelected)) {
                if (filterSelected) {
                    filterModIds_.insert(mod.manifest.modId);
                } else {
                    filterModIds_.erase(mod.manifest.modId);
                }
            }

            if (ImGui::Button("Rename Mod")) {
                std::snprintf(renameBuffer_.data(), renameBuffer_.size(), "%s", mod.manifest.displayName.c_str());
                openRenamePopup_ = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("Load Mod")) {
                loadLibraryModToClient(mod.manifest.modId);
            }
            ImGui::SameLine();
            if (ImGui::Button("Open In Editor")) {
                openModInEditor(mod.manifest.modId);
            }
            ImGui::SameLine();
            if (ImGui::Button("Delete Mod")) {
                removeMod(mod.manifest.modId);
            }
            if (mod.manifest.modId != kWorkspaceModId && !hasWorkingCopy) {
                if (ImGui::Button("Create Working Copy")) {
                    ensureWorkingCopy(mod.manifest.modId);
                }
            } else if (hasWorkingCopy) {
                ImGui::TextDisabled("Edits will target the working copy.");
            }

            if (!mod.manifest.warnings.empty()) {
                ImGui::SeparatorText("Import Warnings");
                for (const auto& warning : mod.manifest.warnings) {
                    ImGui::BulletText("%s", warning.c_str());
                }
            }
        } else {
            renderCenteredEmptyState("Mod Details", "Select a mod card to inspect it, rename it, load it into the client, or open it in the editor.", 0.2f);
        }
        ImGui::EndChild();

        ImGui::EndTable();
    }
}

void VengeApp::renderModImportPopup() {
    if (openImportNamePopup_) {
        ImGui::OpenPopup("Import Mod Name");
        openImportNamePopup_ = false;
    }

    if (ImGui::BeginPopupModal("Import Mod Name", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextWrapped("Choose a name for the imported mod.");
        ImGui::InputText("Mod Name", importNameBuffer_.data(), importNameBuffer_.size());
        ImGui::TextDisabled("%s", pendingImportFolder_.string().c_str());

        if (ImGui::Button("Import", ImVec2(120.0f, 0.0f))) {
            const std::string displayName = importNameBuffer_.data();
            importModFolder(pendingImportFolder_, displayName, detectImportType(pendingImportFolder_));
            pendingImportFolder_.clear();
            importNameBuffer_.fill('\0');
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120.0f, 0.0f))) {
            pendingImportFolder_.clear();
            importNameBuffer_.fill('\0');
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void VengeApp::renderModRenamePopup() {
    if (openRenamePopup_) {
        ImGui::OpenPopup("Rename Mod");
        openRenamePopup_ = false;
    }

    if (ImGui::BeginPopupModal("Rename Mod", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextWrapped("Rename the selected mod.");
        ImGui::InputText("New Name", renameBuffer_.data(), renameBuffer_.size());

        if (ImGui::Button("Rename", ImVec2(120.0f, 0.0f))) {
            if (!selectedModId_.empty()) {
                renameMod(selectedModId_, renameBuffer_.data());
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120.0f, 0.0f))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void VengeApp::renderDeployTab() {
    ImGui::TextUnformatted("Managed client targets:");
    for (const auto& deployRoot : deployRoots_) {
        ImGui::BulletText("%s", deployRoot.string().c_str());
    }

    const bool deployBusy = loadingState_.deployPreview || loadingState_.deployApply || loadingState_.deployReset || exclusiveOperationInFlight_;
    if (deployBusy) {
        ImGui::BeginDisabled();
    }
    if (ImGui::Button("Refresh Preview")) {
        previewDirty_ = true;
    }
    if (deployBusy) {
        ImGui::EndDisabled();
    }

    int copyCount = 0;
    int updateCount = 0;
    int removeCount = 0;
    int warningCount = 0;
    for (const auto& item : diffPreview_) {
        if (item.action == "COPY") {
            ++copyCount;
        } else if (item.action == "UPDATE") {
            ++updateCount;
        } else if (item.action == "REMOVE") {
            ++removeCount;
        }
        if (item.isWarning) {
            ++warningCount;
        }
    }

    ImGui::Text("Preview: %d copy, %d update, %d remove, %d warning", copyCount, updateCount, removeCount, warningCount);
    ImGui::Separator();
    if (loadingState_.deployPreview) {
        drawSpinner("##DeployPreviewSpinner", 12.0f, 3.0f, IM_COL32(132, 185, 255, 255));
        ImGui::SameLine();
        ImGui::TextDisabled("Refreshing preview...");
    }

    ImGui::BeginChild("PreviewList");
    for (const auto& item : diffPreview_) {
        if (item.isWarning) {
            ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "[%s] %s", item.action.c_str(), item.deployRelativePath.c_str());
        } else {
            ImGui::Text("[%s] %s", item.action.c_str(), item.deployRelativePath.c_str());
        }
        ImGui::TextWrapped("  %s", item.message.c_str());
        if (!item.sourcePath.empty()) {
            ImGui::TextWrapped("  Source: %s", item.sourcePath.c_str());
        }
    }
    ImGui::EndChild();
}

void VengeApp::renderLogsTab() {
    ImGui::Text("Catalog Entries: %zu", catalog_.size());
    ImGui::Text("Library Mods: %zu", mods_.size());
    ImGui::Text("Hash Cache Entries: %zu", hashCache_.size());
    ImGui::Text("Tracked Deployment Files: %zu", deploymentRecord_.files.size());
    ImGui::Separator();

    ImGui::BeginChild("LogOutput");
    for (const auto& line : logLines_) {
        ImGui::TextUnformatted(line.c_str());
    }
    ImGui::EndChild();
}

void VengeApp::renderMoreWindow() {
    if (!showMoreWindow_) {
        return;
    }

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 overlayPos = viewport->Pos;
    const ImVec2 overlaySize = viewport->Size;
    const ImVec2 panelPos(overlayPos.x + 42.0f, overlayPos.y + 52.0f);
    const ImVec2 panelSize(overlaySize.x - 84.0f, overlaySize.y - 104.0f);

    ImGui::SetNextWindowPos(overlayPos);
    ImGui::SetNextWindowSize(overlaySize);
    ImGui::SetNextWindowBgAlpha(0.42f);
    constexpr ImGuiWindowFlags overlayFlags =
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::Begin("##MoreOverlay", nullptr, overlayFlags);
    if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        const ImVec2 mouse = ImGui::GetMousePos();
        if (mouse.x < panelPos.x || mouse.x > panelPos.x + panelSize.x || mouse.y < panelPos.y || mouse.y > panelPos.y + panelSize.y) {
            showMoreWindow_ = false;
        }
    }
    ImGui::End();

    ImGui::SetNextWindowPos(panelPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(panelSize, ImGuiCond_Always);
    constexpr ImGuiWindowFlags panelFlags =
        ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoSavedSettings;
    if (!ImGui::Begin("More", &showMoreWindow_, panelFlags)) {
        ImGui::End();
        return;
    }

    ImGui::Text("Catalog Entries: %zu", catalog_.size());
    ImGui::SameLine();
    ImGui::Text("Library Mods: %zu", mods_.size());
    ImGui::SameLine();
    ImGui::Text("Hash Cache Entries: %zu", hashCache_.size());
    ImGui::SameLine();
    ImGui::Text("Tracked Deployment Files: %zu", deploymentRecord_.files.size());
    ImGui::Separator();

    if (ImGui::BeginTable("MoreLayout", 2, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Preview", ImGuiTableColumnFlags_WidthStretch, 0.58f);
        ImGui::TableSetupColumn("Logs", ImGuiTableColumnFlags_WidthStretch, 0.42f);
        ImGui::TableNextColumn();
        ImGui::BeginChild("MoreDeployPreview", ImVec2(0.0f, 0.0f), false);
        renderDeployTab();
        ImGui::EndChild();

        ImGui::TableNextColumn();
        ImGui::BeginChild("MoreLogsPanel", ImVec2(0.0f, 0.0f), false);
        ImGui::TextUnformatted("Managed client targets:");
        for (const auto& deployRoot : deployRoots_) {
            ImGui::BulletText("%s", deployRoot.string().c_str());
        }
        ImGui::Separator();
        renderLogsTab();
        ImGui::EndChild();
        ImGui::EndTable();
    }

    ImGui::End();
}

}  // namespace venge
