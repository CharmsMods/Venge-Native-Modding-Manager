#pragma once

#include <filesystem>
#include <optional>
#include <vector>

namespace venge::platform {

std::optional<std::filesystem::path> pickFolder();
std::optional<std::filesystem::path> pickFile();
std::vector<std::filesystem::path> pickFiles();

}  // namespace venge::platform
