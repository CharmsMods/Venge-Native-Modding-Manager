#include "base_asset_store.hpp"

#include <Windows.h>

#include <sstream>

#include <nlohmann/json.hpp>

#include "resource_ids.hpp"
#include "types.hpp"

using json = nlohmann::json;

namespace venge {

namespace {

std::optional<std::vector<std::uint8_t>> loadResourceBytes(HMODULE moduleHandle, int resourceId) {
    HRSRC resource = FindResourceW(moduleHandle, MAKEINTRESOURCEW(resourceId), RT_RCDATA);
    if (resource == nullptr) {
        return std::nullopt;
    }

    const DWORD resourceSize = SizeofResource(moduleHandle, resource);
    if (resourceSize == 0) {
        return std::vector<std::uint8_t>{};
    }

    HGLOBAL loaded = LoadResource(moduleHandle, resource);
    if (loaded == nullptr) {
        return std::nullopt;
    }

    const void* bytes = LockResource(loaded);
    if (bytes == nullptr) {
        return std::nullopt;
    }

    const auto* first = static_cast<const std::uint8_t*>(bytes);
    return std::vector<std::uint8_t>(first, first + resourceSize);
}

}  // namespace

bool BaseAssetStore::initialize(HMODULE moduleHandle, std::filesystem::path externalBaseRoot, std::string* errorMessage) {
    externalBaseRoot_ = std::move(externalBaseRoot);
    embeddedTexturesByAssetId_.clear();
    packBytes_.clear();
    embeddedAudioByAssetId_.clear();
    audioPackBytes_.clear();
    catalogBytes_.clear();
    embeddedReferenceImagesByKey_.clear();
    referencePackBytes_.clear();

    if (!loadIndexResource(moduleHandle, errorMessage)) {
        return false;
    }
    if (!loadPackResource(moduleHandle, errorMessage)) {
        return false;
    }
    if (!loadAudioIndexResource(moduleHandle, errorMessage)) {
        return false;
    }
    if (!loadAudioPackResource(moduleHandle, errorMessage)) {
        return false;
    }
    if (!loadCatalogResource(moduleHandle, errorMessage)) {
        return false;
    }
    if (!loadReferenceIndexResource(moduleHandle, errorMessage)) {
        return false;
    }
    if (!loadReferencePackResource(moduleHandle, errorMessage)) {
        return false;
    }
    return true;
}

bool BaseAssetStore::loadIndexResource(HMODULE moduleHandle, std::string* errorMessage) {
    const auto indexBytes = loadResourceBytes(moduleHandle, IDR_BASE_TEXTURE_INDEX);
    if (!indexBytes.has_value()) {
        if (errorMessage != nullptr) {
            *errorMessage = "Missing embedded texture index resource.";
        }
        return false;
    }

    const std::string jsonText(indexBytes->begin(), indexBytes->end());
    json payload;
    try {
        payload = json::parse(jsonText);
    } catch (const std::exception& ex) {
        if (errorMessage != nullptr) {
            *errorMessage = std::string("Failed to parse embedded texture index: ") + ex.what();
        }
        return false;
    }

    const auto entriesIt = payload.find("entries");
    if (entriesIt == payload.end() || !entriesIt->is_array()) {
        if (errorMessage != nullptr) {
            *errorMessage = "Embedded texture index missing entries array.";
        }
        return false;
    }

    for (const auto& item : *entriesIt) {
        const std::string assetId = item.value("assetId", "");
        if (assetId.empty()) {
            continue;
        }

        embeddedTexturesByAssetId_[assetId] = EmbeddedTextureEntry{
            item.value("offset", std::uint64_t{0}),
            item.value("size", std::uint64_t{0}),
            item.value("type", std::string{}),
        };
    }
    return true;
}

bool BaseAssetStore::loadPackResource(HMODULE moduleHandle, std::string* errorMessage) {
    const auto packBytes = loadResourceBytes(moduleHandle, IDR_BASE_TEXTURE_PACK);
    if (!packBytes.has_value()) {
        if (errorMessage != nullptr) {
            *errorMessage = "Missing embedded texture pack resource.";
        }
        return false;
    }

    packBytes_ = std::move(*packBytes);
    return true;
}

bool BaseAssetStore::loadAudioIndexResource(HMODULE moduleHandle, std::string* errorMessage) {
    const auto indexBytes = loadResourceBytes(moduleHandle, IDR_BASE_AUDIO_INDEX);
    if (!indexBytes.has_value()) {
        if (errorMessage != nullptr) {
            *errorMessage = "Missing embedded audio index resource.";
        }
        return false;
    }

    const std::string jsonText(indexBytes->begin(), indexBytes->end());
    json payload;
    try {
        payload = json::parse(jsonText);
    } catch (const std::exception& ex) {
        if (errorMessage != nullptr) {
            *errorMessage = std::string("Failed to parse embedded audio index: ") + ex.what();
        }
        return false;
    }

    const auto entriesIt = payload.find("entries");
    if (entriesIt == payload.end() || !entriesIt->is_array()) {
        if (errorMessage != nullptr) {
            *errorMessage = "Embedded audio index missing entries array.";
        }
        return false;
    }

    for (const auto& item : *entriesIt) {
        const std::string assetId = item.value("assetId", "");
        if (assetId.empty()) {
            continue;
        }

        embeddedAudioByAssetId_[assetId] = EmbeddedTextureEntry{
            item.value("offset", std::uint64_t{0}),
            item.value("size", std::uint64_t{0}),
            item.value("type", std::string{}),
        };
    }
    return true;
}

bool BaseAssetStore::loadAudioPackResource(HMODULE moduleHandle, std::string* errorMessage) {
    const auto packBytes = loadResourceBytes(moduleHandle, IDR_BASE_AUDIO_PACK);
    if (!packBytes.has_value()) {
        if (errorMessage != nullptr) {
            *errorMessage = "Missing embedded audio pack resource.";
        }
        return false;
    }

    audioPackBytes_ = std::move(*packBytes);
    return true;
}

bool BaseAssetStore::loadCatalogResource(HMODULE moduleHandle, std::string* errorMessage) {
    const auto catalogBytes = loadResourceBytes(moduleHandle, IDR_EMBEDDED_CATALOG);
    if (!catalogBytes.has_value()) {
        if (errorMessage != nullptr) {
            *errorMessage = "Missing embedded catalog resource.";
        }
        return false;
    }

    catalogBytes_ = std::move(*catalogBytes);
    return true;
}

bool BaseAssetStore::loadReferenceIndexResource(HMODULE moduleHandle, std::string* errorMessage) {
    const auto indexBytes = loadResourceBytes(moduleHandle, IDR_EASY_MODDING_REFS_INDEX);
    if (!indexBytes.has_value()) {
        if (errorMessage != nullptr) {
            *errorMessage = "Missing embedded easy modding reference index resource.";
        }
        return false;
    }

    const std::string jsonText(indexBytes->begin(), indexBytes->end());
    json payload;
    try {
        payload = json::parse(jsonText);
    } catch (const std::exception& ex) {
        if (errorMessage != nullptr) {
            *errorMessage = std::string("Failed to parse embedded easy modding reference index: ") + ex.what();
        }
        return false;
    }

    const auto entriesIt = payload.find("entries");
    if (entriesIt == payload.end() || !entriesIt->is_array()) {
        if (errorMessage != nullptr) {
            *errorMessage = "Embedded easy modding reference index missing entries array.";
        }
        return false;
    }

    for (const auto& item : *entriesIt) {
        const std::string key = item.value("key", "");
        const std::string name = item.value("name", "");
        if (key.empty() || name.empty()) {
            continue;
        }
        embeddedReferenceImagesByKey_[key].push_back(EmbeddedReferenceImageEntry{
            name,
            key,
            item.value("offset", std::uint64_t{0}),
            item.value("size", std::uint64_t{0}),
        });
    }
    return true;
}

bool BaseAssetStore::loadReferencePackResource(HMODULE moduleHandle, std::string* errorMessage) {
    const auto packBytes = loadResourceBytes(moduleHandle, IDR_EASY_MODDING_REFS_PACK);
    if (!packBytes.has_value()) {
        if (errorMessage != nullptr) {
            *errorMessage = "Missing embedded easy modding reference pack resource.";
        }
        return false;
    }

    referencePackBytes_ = std::move(*packBytes);
    return true;
}

bool BaseAssetStore::hasEmbeddedTexture(const std::string& assetId) const {
    return embeddedTexturesByAssetId_.contains(assetId);
}

std::optional<std::span<const std::uint8_t>> BaseAssetStore::embeddedTextureBytes(const std::string& assetId) const {
    const auto it = embeddedTexturesByAssetId_.find(assetId);
    if (it == embeddedTexturesByAssetId_.end()) {
        return std::nullopt;
    }

    const auto& entry = it->second;
    const std::uint64_t end = entry.offset + entry.size;
    if (end > packBytes_.size()) {
        return std::nullopt;
    }

    return std::span<const std::uint8_t>(packBytes_.data() + entry.offset, static_cast<std::size_t>(entry.size));
}

bool BaseAssetStore::hasEmbeddedAudio(const std::string& assetId) const {
    return embeddedAudioByAssetId_.contains(assetId);
}

std::optional<std::span<const std::uint8_t>> BaseAssetStore::embeddedAudioBytes(const std::string& assetId) const {
    const auto it = embeddedAudioByAssetId_.find(assetId);
    if (it == embeddedAudioByAssetId_.end()) {
        return std::nullopt;
    }

    const auto& entry = it->second;
    const std::uint64_t end = entry.offset + entry.size;
    if (end > audioPackBytes_.size()) {
        return std::nullopt;
    }

    return std::span<const std::uint8_t>(audioPackBytes_.data() + entry.offset, static_cast<std::size_t>(entry.size));
}

std::optional<std::span<const std::uint8_t>> BaseAssetStore::embeddedCatalogBytes() const {
    if (catalogBytes_.empty()) {
        return std::nullopt;
    }
    return std::span<const std::uint8_t>(catalogBytes_.data(), catalogBytes_.size());
}

std::vector<BaseAssetStore::EmbeddedReferenceImageEntry> BaseAssetStore::embeddedReferenceImages(const std::string& key) const {
    const auto it = embeddedReferenceImagesByKey_.find(key);
    if (it == embeddedReferenceImagesByKey_.end()) {
        return {};
    }
    return it->second;
}

std::optional<std::span<const std::uint8_t>> BaseAssetStore::embeddedReferenceImageBytes(const EmbeddedReferenceImageEntry& entry) const {
    const std::uint64_t end = entry.offset + entry.size;
    if (end > referencePackBytes_.size()) {
        return std::nullopt;
    }
    return std::span<const std::uint8_t>(referencePackBytes_.data() + entry.offset, static_cast<std::size_t>(entry.size));
}

std::optional<std::filesystem::path> BaseAssetStore::externalBasePath(const AssetCatalogEntry& asset) const {
    const std::filesystem::path candidate = externalBaseRoot_ / asset.baseSourcePath;
    if (!std::filesystem::exists(candidate)) {
        return std::nullopt;
    }
    return candidate;
}

std::string BaseAssetStore::describeBaseSource(const AssetCatalogEntry& asset) const {
    if (asset.type == "mp3") {
        if (hasEmbeddedAudio(asset.id)) {
            return "Embedded audio pack";
        }
        if (const auto path = externalBasePath(asset)) {
            return path->string();
        }
        return "External base audio file missing";
    }
    if (hasEmbeddedTexture(asset.id)) {
        return "Embedded texture pack";
    }
    return "Embedded texture missing from pack";
}

}  // namespace venge
