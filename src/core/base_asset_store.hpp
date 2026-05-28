#pragma once

#include <Windows.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace venge {

struct AssetCatalogEntry;

class BaseAssetStore {
public:
    struct EmbeddedReferenceImageEntry {
        std::string name;
        std::string key;
        std::uint64_t offset = 0;
        std::uint64_t size = 0;
    };

    bool initialize(HMODULE moduleHandle, std::filesystem::path externalBaseRoot, std::string* errorMessage = nullptr);

    bool hasEmbeddedTexture(const std::string& assetId) const;
    std::optional<std::span<const std::uint8_t>> embeddedTextureBytes(const std::string& assetId) const;
    bool hasEmbeddedAudio(const std::string& assetId) const;
    std::optional<std::span<const std::uint8_t>> embeddedAudioBytes(const std::string& assetId) const;
    std::optional<std::span<const std::uint8_t>> embeddedCatalogBytes() const;
    std::vector<EmbeddedReferenceImageEntry> embeddedReferenceImages(const std::string& key) const;
    std::optional<std::span<const std::uint8_t>> embeddedReferenceImageBytes(const EmbeddedReferenceImageEntry& entry) const;
    std::optional<std::filesystem::path> externalBasePath(const AssetCatalogEntry& asset) const;
    std::string describeBaseSource(const AssetCatalogEntry& asset) const;

private:
    struct EmbeddedTextureEntry {
        std::uint64_t offset = 0;
        std::uint64_t size = 0;
        std::string type;
    };

    bool loadIndexResource(HMODULE moduleHandle, std::string* errorMessage);
    bool loadPackResource(HMODULE moduleHandle, std::string* errorMessage);
    bool loadAudioIndexResource(HMODULE moduleHandle, std::string* errorMessage);
    bool loadAudioPackResource(HMODULE moduleHandle, std::string* errorMessage);
    bool loadCatalogResource(HMODULE moduleHandle, std::string* errorMessage);
    bool loadReferenceIndexResource(HMODULE moduleHandle, std::string* errorMessage);
    bool loadReferencePackResource(HMODULE moduleHandle, std::string* errorMessage);

    std::filesystem::path externalBaseRoot_;
    std::unordered_map<std::string, EmbeddedTextureEntry> embeddedTexturesByAssetId_;
    std::vector<std::uint8_t> packBytes_;
    std::unordered_map<std::string, EmbeddedTextureEntry> embeddedAudioByAssetId_;
    std::vector<std::uint8_t> audioPackBytes_;
    std::vector<std::uint8_t> catalogBytes_;
    std::unordered_map<std::string, std::vector<EmbeddedReferenceImageEntry>> embeddedReferenceImagesByKey_;
    std::vector<std::uint8_t> referencePackBytes_;
};

}  // namespace venge
