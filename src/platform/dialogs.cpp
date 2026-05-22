#include "dialogs.hpp"

#include <shobjidl.h>
#include <windows.h>

namespace fs = std::filesystem;

namespace venge::platform {

namespace {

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

IFileOpenDialog* createDialog(DWORD options) {
    IFileOpenDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dialog)))) {
        return nullptr;
    }

    DWORD existingOptions = 0;
    dialog->GetOptions(&existingOptions);
    dialog->SetOptions(existingOptions | options | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    return dialog;
}

std::optional<fs::path> showDialog(DWORD options) {
    IFileOpenDialog* dialog = createDialog(options);
    if (dialog == nullptr) {
        return std::nullopt;
    }
    std::optional<fs::path> result;
    if (SUCCEEDED(dialog->Show(nullptr))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dialog->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                result = fs::path(path);
                CoTaskMemFree(path);
            }
            item->Release();
        }
    }

    dialog->Release();
    return result;
}

}  // namespace

std::optional<fs::path> pickFolder() {
    return showDialog(FOS_PICKFOLDERS);
}

std::optional<fs::path> pickFile() {
    return showDialog(FOS_FILEMUSTEXIST);
}

std::vector<fs::path> pickFiles() {
    std::vector<fs::path> results;
    IFileOpenDialog* dialog = createDialog(FOS_FILEMUSTEXIST | FOS_ALLOWMULTISELECT);
    if (dialog == nullptr) {
        return results;
    }

    if (SUCCEEDED(dialog->Show(nullptr))) {
        IShellItemArray* items = nullptr;
        if (SUCCEEDED(dialog->GetResults(&items))) {
            DWORD count = 0;
            items->GetCount(&count);
            for (DWORD index = 0; index < count; ++index) {
                IShellItem* item = nullptr;
                if (FAILED(items->GetItemAt(index, &item))) {
                    continue;
                }
                PWSTR path = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                    results.emplace_back(path);
                    CoTaskMemFree(path);
                }
                item->Release();
            }
            items->Release();
        }
    }

    dialog->Release();
    return results;
}

}  // namespace venge::platform
