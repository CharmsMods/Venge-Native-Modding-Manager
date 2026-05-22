#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace venge {

struct FingerprintRecord {
    std::string relativePath;
    std::uint64_t size = 0;
    std::int64_t lastModifiedUtc = 0;
    std::string contentHash;
};

struct AssetCatalogEntry {
    std::string id;
    std::string folder;
    std::string filename;
    std::string type;
    std::string deployRelativePath;
    std::string baseSourcePath;
    std::string sourceKind;
};

struct ModAssetVariant {
    std::string assetId;
    std::string modId;
    std::string sourcePath;
    FingerprintRecord fingerprint;
    std::string importedAt;
};

struct ModVersionManifest {
    std::string versionId;
    std::string parentVersionId;
    std::string kind;
    bool immutable = false;
    std::string createdAt;
    std::string rootRelativePath;
    std::vector<std::string> assetIds;
};

struct EditorAssetRecord {
    std::string assetId;
    std::string sourceKind;
    std::string sourceModId;
    std::string sourceAssetId;
    std::string originalRelativePath;
    std::string currentRelativePath;
    float brightness = 0.0f;
    float contrast = 1.0f;
    float saturation = 1.0f;
    int blurRadius = 0;
    std::string updatedAt;
};

struct ActiveProfileEntry {
    std::string assetId;
    std::string selectedSource;
};

struct ImportManifest {
    std::string modId;
    std::string displayName;
    std::string originalImportType;
    std::string importedAt;
    std::string rootImportId;
    std::string effectiveVersionId;
    bool isDraft = false;
    bool linkPromptCompleted = true;
    std::string linkedParentModId;
    std::vector<ModVersionManifest> versions;
    std::vector<EditorAssetRecord> editorAssets;
    std::vector<std::string> assetIds;
    std::vector<std::string> warnings;
};

struct DeploymentItem {
    std::string assetId;
    std::string sourceKind;
    std::string sourcePath;
    FingerprintRecord fingerprint;
};

struct DeploymentRecord {
    std::string updatedAt;
    std::vector<DeploymentItem> files;
};

inline void to_json(nlohmann::json& j, const FingerprintRecord& value) {
    j = nlohmann::json{
        {"relativePath", value.relativePath},
        {"size", value.size},
        {"lastModifiedUtc", value.lastModifiedUtc},
        {"contentHash", value.contentHash},
    };
}

inline void from_json(const nlohmann::json& j, FingerprintRecord& value) {
    value.relativePath = j.value("relativePath", "");
    value.size = j.value("size", std::uint64_t{0});
    value.lastModifiedUtc = j.value("lastModifiedUtc", std::int64_t{0});
    value.contentHash = j.value("contentHash", "");
}

inline void to_json(nlohmann::json& j, const AssetCatalogEntry& value) {
    j = nlohmann::json{
        {"id", value.id},
        {"folder", value.folder},
        {"filename", value.filename},
        {"type", value.type},
        {"deployRelativePath", value.deployRelativePath},
        {"baseSourcePath", value.baseSourcePath},
        {"sourceKind", value.sourceKind},
    };
}

inline void from_json(const nlohmann::json& j, AssetCatalogEntry& value) {
    value.id = j.value("id", "");
    value.folder = j.value("folder", "");
    value.filename = j.value("filename", "");
    value.type = j.value("type", "");
    value.deployRelativePath = j.value("deployRelativePath", "");
    value.baseSourcePath = j.value("baseSourcePath", "");
    value.sourceKind = j.value("sourceKind", "");
}

inline void to_json(nlohmann::json& j, const ModAssetVariant& value) {
    j = nlohmann::json{
        {"assetId", value.assetId},
        {"modId", value.modId},
        {"sourcePath", value.sourcePath},
        {"fingerprint", value.fingerprint},
        {"importedAt", value.importedAt},
    };
}

inline void from_json(const nlohmann::json& j, ModAssetVariant& value) {
    value.assetId = j.value("assetId", "");
    value.modId = j.value("modId", "");
    value.sourcePath = j.value("sourcePath", "");
    if (j.contains("fingerprint")) {
        value.fingerprint = j.at("fingerprint").get<FingerprintRecord>();
    }
    value.importedAt = j.value("importedAt", "");
}

inline void to_json(nlohmann::json& j, const ModVersionManifest& value) {
    j = nlohmann::json{
        {"versionId", value.versionId},
        {"parentVersionId", value.parentVersionId},
        {"kind", value.kind},
        {"immutable", value.immutable},
        {"createdAt", value.createdAt},
        {"rootRelativePath", value.rootRelativePath},
        {"assetIds", value.assetIds},
    };
}

inline void from_json(const nlohmann::json& j, ModVersionManifest& value) {
    value.versionId = j.value("versionId", "");
    value.parentVersionId = j.value("parentVersionId", "");
    value.kind = j.value("kind", "");
    value.immutable = j.value("immutable", false);
    value.createdAt = j.value("createdAt", "");
    value.rootRelativePath = j.value("rootRelativePath", "");
    if (j.contains("assetIds") && j.at("assetIds").is_array()) {
        value.assetIds = j.at("assetIds").get<std::vector<std::string>>();
    } else {
        value.assetIds.clear();
    }
}

inline void to_json(nlohmann::json& j, const ActiveProfileEntry& value) {
    j = nlohmann::json{
        {"assetId", value.assetId},
        {"selectedSource", value.selectedSource},
    };
}

inline void from_json(const nlohmann::json& j, ActiveProfileEntry& value) {
    value.assetId = j.value("assetId", "");
    value.selectedSource = j.value("selectedSource", "");
}

inline void to_json(nlohmann::json& j, const EditorAssetRecord& value) {
    j = nlohmann::json{
        {"assetId", value.assetId},
        {"sourceKind", value.sourceKind},
        {"sourceModId", value.sourceModId},
        {"sourceAssetId", value.sourceAssetId},
        {"originalRelativePath", value.originalRelativePath},
        {"currentRelativePath", value.currentRelativePath},
        {"brightness", value.brightness},
        {"contrast", value.contrast},
        {"saturation", value.saturation},
        {"blurRadius", value.blurRadius},
        {"updatedAt", value.updatedAt},
    };
}

inline void from_json(const nlohmann::json& j, EditorAssetRecord& value) {
    value.assetId = j.value("assetId", "");
    value.sourceKind = j.value("sourceKind", "");
    value.sourceModId = j.value("sourceModId", "");
    value.sourceAssetId = j.value("sourceAssetId", "");
    value.originalRelativePath = j.value("originalRelativePath", "");
    value.currentRelativePath = j.value("currentRelativePath", "");
    value.brightness = j.value("brightness", 0.0f);
    value.contrast = j.value("contrast", 1.0f);
    value.saturation = j.value("saturation", 1.0f);
    value.blurRadius = j.value("blurRadius", 0);
    value.updatedAt = j.value("updatedAt", "");
}

inline void to_json(nlohmann::json& j, const ImportManifest& value) {
    j = nlohmann::json{
        {"modId", value.modId},
        {"displayName", value.displayName},
        {"originalImportType", value.originalImportType},
        {"importedAt", value.importedAt},
        {"rootImportId", value.rootImportId},
        {"effectiveVersionId", value.effectiveVersionId},
        {"isDraft", value.isDraft},
        {"linkPromptCompleted", value.linkPromptCompleted},
        {"linkedParentModId", value.linkedParentModId},
        {"versions", value.versions},
        {"editorAssets", value.editorAssets},
        {"assetIds", value.assetIds},
        {"warnings", value.warnings},
    };
}

inline void from_json(const nlohmann::json& j, ImportManifest& value) {
    value.modId = j.value("modId", "");
    value.displayName = j.value("displayName", value.modId);
    value.originalImportType = j.value("originalImportType", "unknown");
    value.importedAt = j.value("importedAt", "");
    value.rootImportId = j.value("rootImportId", value.modId);
    value.effectiveVersionId = j.value("effectiveVersionId", "");
    value.isDraft = j.value("isDraft", false);
    value.linkPromptCompleted = j.value("linkPromptCompleted", !value.isDraft);
    value.linkedParentModId = j.value("linkedParentModId", "");
    if (j.contains("assetIds") && j.at("assetIds").is_array()) {
        value.assetIds = j.at("assetIds").get<std::vector<std::string>>();
    } else {
        value.assetIds.clear();
    }
    if (j.contains("warnings") && j.at("warnings").is_array()) {
        value.warnings = j.at("warnings").get<std::vector<std::string>>();
    } else {
        value.warnings.clear();
    }
    if (j.contains("versions") && j.at("versions").is_array()) {
        value.versions = j.at("versions").get<std::vector<ModVersionManifest>>();
    } else {
        value.versions.clear();
    }
    if (j.contains("editorAssets") && j.at("editorAssets").is_array()) {
        value.editorAssets = j.at("editorAssets").get<std::vector<EditorAssetRecord>>();
    } else {
        value.editorAssets.clear();
    }

    if (value.versions.empty()) {
        ModVersionManifest original{};
        original.versionId = "original";
        original.parentVersionId.clear();
        original.kind = "original";
        original.immutable = true;
        original.createdAt = value.importedAt;
        original.rootRelativePath = ".";
        original.assetIds = value.assetIds;
        value.versions.push_back(std::move(original));
    }

    if (value.rootImportId.empty()) {
        value.rootImportId = value.modId;
    }
    if (value.effectiveVersionId.empty() && !value.versions.empty()) {
        value.effectiveVersionId = value.versions.front().versionId;
    }
}

inline void to_json(nlohmann::json& j, const DeploymentItem& value) {
    j = nlohmann::json{
        {"assetId", value.assetId},
        {"sourceKind", value.sourceKind},
        {"sourcePath", value.sourcePath},
        {"fingerprint", value.fingerprint},
    };
}

inline void from_json(const nlohmann::json& j, DeploymentItem& value) {
    value.assetId = j.value("assetId", "");
    value.sourceKind = j.value("sourceKind", "");
    value.sourcePath = j.value("sourcePath", "");
    if (j.contains("fingerprint")) {
        value.fingerprint = j.at("fingerprint").get<FingerprintRecord>();
    }
}

inline void to_json(nlohmann::json& j, const DeploymentRecord& value) {
    j = nlohmann::json{
        {"updatedAt", value.updatedAt},
        {"files", value.files},
    };
}

inline void from_json(const nlohmann::json& j, DeploymentRecord& value) {
    value.updatedAt = j.value("updatedAt", "");
    if (j.contains("files") && j.at("files").is_array()) {
        value.files = j.at("files").get<std::vector<DeploymentItem>>();
    } else {
        value.files.clear();
    }
}

}  // namespace venge
