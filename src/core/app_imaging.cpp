#include "app.hpp"

#include <Windows.h>
#include <gdiplus.h>
#include <glad/gl.h>
#include <wincodec.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>

namespace fs = std::filesystem;

namespace venge {

namespace {

using namespace Gdiplus;

template <typename T>
void safeRelease(T*& value) {
    if (value != nullptr) {
        value->Release();
        value = nullptr;
    }
}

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

std::uint8_t clampByte(float value) {
    return static_cast<std::uint8_t>(std::clamp(value, 0.0f, 255.0f));
}

struct ImageStats {
    double meanLuma = 0.0;
    double varianceLuma = 0.0;
    double alphaMean = 0.0;
};

class GdiplusSession {
public:
    GdiplusSession() {
        GdiplusStartupInput input;
        status_ = GdiplusStartup(&token_, &input, nullptr);
    }

    ~GdiplusSession() {
        if (status_ == Ok) {
            GdiplusShutdown(token_);
        }
    }

    bool ok() const { return status_ == Ok; }

private:
    ULONG_PTR token_ = 0;
    Status status_ = GenericError;
};

ImageStats computeImageStats(int width, int height, std::span<const std::uint8_t> pixels) {
    ImageStats stats{};
    if (width <= 0 || height <= 0 || pixels.empty()) {
        return stats;
    }
    const std::size_t pixelCount = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    double sumLuma = 0.0;
    double sumLumaSquared = 0.0;
    double sumAlpha = 0.0;
    for (std::size_t index = 0; index + 3 < pixels.size(); index += 4) {
        const double r = static_cast<double>(pixels[index]);
        const double g = static_cast<double>(pixels[index + 1]);
        const double b = static_cast<double>(pixels[index + 2]);
        const double a = static_cast<double>(pixels[index + 3]);
        const double luma = (r * 0.299) + (g * 0.587) + (b * 0.114);
        sumLuma += luma;
        sumLumaSquared += luma * luma;
        sumAlpha += a;
    }
    stats.meanLuma = sumLuma / static_cast<double>(pixelCount);
    stats.varianceLuma = (sumLumaSquared / static_cast<double>(pixelCount)) - (stats.meanLuma * stats.meanLuma);
    stats.alphaMean = sumAlpha / static_cast<double>(pixelCount);
    return stats;
}

bool looksSuspiciouslyWhite(const ImageStats& source, const ImageStats& output) {
    const bool outputIsFlatWhite = output.meanLuma >= 250.0 && output.varianceLuma <= 2.0;
    const bool sourceIsNotFlatWhite = source.meanLuma < 248.0 || source.varianceLuma > 10.0;
    return outputIsFlatWhite && sourceIsNotFlatWhite;
}

int getEncoderClsid(const WCHAR* mimeType, CLSID* clsid) {
    UINT num = 0;
    UINT size = 0;
    GetImageEncodersSize(&num, &size);
    if (size == 0) {
        return -1;
    }
    std::vector<BYTE> buffer(size);
    auto* codecs = reinterpret_cast<ImageCodecInfo*>(buffer.data());
    if (GetImageEncoders(num, size, codecs) != Ok) {
        return -1;
    }
    for (UINT index = 0; index < num; ++index) {
        if (wcscmp(codecs[index].MimeType, mimeType) == 0) {
            *clsid = codecs[index].Clsid;
            return static_cast<int>(index);
        }
    }
    return -1;
}

}

std::optional<VengeApp::EditableImageData> VengeApp::loadEditableImageWithGdiplus(const fs::path& path) const {
    GdiplusSession session;
    if (!session.ok()) {
        return std::nullopt;
    }

    Bitmap bitmap(path.c_str(), FALSE);
    if (bitmap.GetLastStatus() != Ok) {
        return std::nullopt;
    }

    const UINT width = bitmap.GetWidth();
    const UINT height = bitmap.GetHeight();
    Rect rect(0, 0, static_cast<INT>(width), static_cast<INT>(height));
    BitmapData bitmapData{};
    if (bitmap.LockBits(&rect, ImageLockModeRead, PixelFormat32bppARGB, &bitmapData) != Ok) {
        return std::nullopt;
    }

    VengeApp::EditableImageData image{};
    image.width = static_cast<int>(width);
    image.height = static_cast<int>(height);
    image.containerType = toLowerCopy(path.extension().string()) == ".png" ? "png" : "jpg";
    image.pixels.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4U);

    for (UINT y = 0; y < height; ++y) {
        const auto* srcRow = static_cast<const BYTE*>(bitmapData.Scan0) + (static_cast<std::ptrdiff_t>(y) * bitmapData.Stride);
        auto* dstRow = image.pixels.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) * 4U);
        for (UINT x = 0; x < width; ++x) {
            const BYTE b = srcRow[x * 4U + 0];
            const BYTE g = srcRow[x * 4U + 1];
            const BYTE r = srcRow[x * 4U + 2];
            const BYTE a = srcRow[x * 4U + 3];
            dstRow[x * 4U + 0] = r;
            dstRow[x * 4U + 1] = g;
            dstRow[x * 4U + 2] = b;
            dstRow[x * 4U + 3] = a;
        }
    }

    bitmap.UnlockBits(&bitmapData);
    return image;
}

bool VengeApp::saveEditableImageWithGdiplus(const fs::path& path, const EditableImageData& image) const {
    GdiplusSession session;
    if (!session.ok() || image.width <= 0 || image.height <= 0 || image.pixels.empty()) {
        return false;
    }

    const bool savePng = image.containerType == "png";
    const PixelFormat pixelFormat = savePng ? PixelFormat32bppARGB : PixelFormat24bppRGB;
    Bitmap bitmap(image.width, image.height, pixelFormat);
    if (bitmap.GetLastStatus() != Ok) {
        return false;
    }

    Rect rect(0, 0, image.width, image.height);
    BitmapData bitmapData{};
    if (bitmap.LockBits(&rect, ImageLockModeWrite, pixelFormat, &bitmapData) != Ok) {
        return false;
    }

    for (int y = 0; y < image.height; ++y) {
        auto* dstRow = static_cast<BYTE*>(bitmapData.Scan0) + (static_cast<std::ptrdiff_t>(y) * bitmapData.Stride);
        for (int x = 0; x < image.width; ++x) {
            const std::size_t src = (static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(x)) * 4U;
            if (savePng) {
                dstRow[x * 4U + 0] = image.pixels[src + 2];
                dstRow[x * 4U + 1] = image.pixels[src + 1];
                dstRow[x * 4U + 2] = image.pixels[src + 0];
                dstRow[x * 4U + 3] = image.pixels[src + 3];
            } else {
                dstRow[x * 3U + 0] = image.pixels[src + 2];
                dstRow[x * 3U + 1] = image.pixels[src + 1];
                dstRow[x * 3U + 2] = image.pixels[src + 0];
            }
        }
    }

    bitmap.UnlockBits(&bitmapData);

    CLSID encoderClsid{};
    if (getEncoderClsid(savePng ? L"image/png" : L"image/jpeg", &encoderClsid) < 0) {
        return false;
    }

    std::error_code removeError;
    fs::remove(path, removeError);
    return bitmap.Save(path.c_str(), &encoderClsid, nullptr) == Ok;
}

std::optional<VengeApp::TextureHandle> VengeApp::loadTextureFromImage(const fs::path& path, int maxDimension) {
    const auto decoded = decodeTextureFileWithFactory(imagingFactory_, path, maxDimension);
    if (!decoded.has_value()) {
        return std::nullopt;
    }
    EditableImageData image{};
    image.width = decoded->width;
    image.height = decoded->height;
    image.pixels = decoded->pixels;
    image.containerType = "png";
    return loadTextureFromPixels(image, 0);
}

std::optional<VengeApp::TextureHandle> VengeApp::loadTextureFromMemory(std::span<const std::uint8_t> bytes, int maxDimension) {
    const auto decoded = decodeTextureMemoryWithFactory(imagingFactory_, bytes, maxDimension);
    if (!decoded.has_value()) {
        return std::nullopt;
    }
    EditableImageData image{};
    image.width = decoded->width;
    image.height = decoded->height;
    image.pixels = decoded->pixels;
    image.containerType = "png";
    return loadTextureFromPixels(image, 0);
}

std::optional<VengeApp::TextureHandle> VengeApp::loadTextureFromPixels(const EditableImageData& image, int maxDimension) {
    if (image.width <= 0 || image.height <= 0 || image.pixels.empty()) {
        return std::nullopt;
    }

    int drawWidth = image.width;
    int drawHeight = image.height;
    std::vector<std::uint8_t> drawPixels = image.pixels;

    if (maxDimension > 0 && (drawWidth > maxDimension || drawHeight > maxDimension)) {
        const float scale = static_cast<float>(maxDimension) / static_cast<float>(std::max(drawWidth, drawHeight));
        const int targetWidth = std::max(1, static_cast<int>(std::round(drawWidth * scale)));
        const int targetHeight = std::max(1, static_cast<int>(std::round(drawHeight * scale)));
        std::vector<std::uint8_t> resized(static_cast<std::size_t>(targetWidth) * static_cast<std::size_t>(targetHeight) * 4U);
        for (int y = 0; y < targetHeight; ++y) {
            const int sourceY = std::min(drawHeight - 1, static_cast<int>(std::floor((static_cast<float>(y) / targetHeight) * drawHeight)));
            for (int x = 0; x < targetWidth; ++x) {
                const int sourceX = std::min(drawWidth - 1, static_cast<int>(std::floor((static_cast<float>(x) / targetWidth) * drawWidth)));
                const std::size_t sourceIndex = (static_cast<std::size_t>(sourceY) * static_cast<std::size_t>(drawWidth) + static_cast<std::size_t>(sourceX)) * 4U;
                const std::size_t targetIndex = (static_cast<std::size_t>(y) * static_cast<std::size_t>(targetWidth) + static_cast<std::size_t>(x)) * 4U;
                std::copy_n(drawPixels.begin() + static_cast<std::ptrdiff_t>(sourceIndex), 4, resized.begin() + static_cast<std::ptrdiff_t>(targetIndex));
            }
        }
        drawWidth = targetWidth;
        drawHeight = targetHeight;
        drawPixels = std::move(resized);
    }

    TextureHandle handle{};
    glGenTextures(1, &handle.textureId);
    glBindTexture(GL_TEXTURE_2D, handle.textureId);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(
        GL_TEXTURE_2D,
        0,
        GL_RGBA8,
        drawWidth,
        drawHeight,
        0,
        GL_RGBA,
        GL_UNSIGNED_BYTE,
        drawPixels.data());
    glBindTexture(GL_TEXTURE_2D, 0);

    handle.width = drawWidth;
    handle.height = drawHeight;
    return handle;
}

std::optional<VengeApp::EditableImageData> VengeApp::loadEditableImage(const fs::path& path) const {
    return loadEditableImageWithFactory(imagingFactory_, path);
}

std::optional<VengeApp::EditableImageData> VengeApp::loadEditableImageWithFactory(IWICImagingFactory* factory, const fs::path& path) const {
    if (factory == nullptr) {
        return std::nullopt;
    }

    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* converter = nullptr;
    if (FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder))) {
        return std::nullopt;
    }
    if (FAILED(decoder->GetFrame(0, &frame))) {
        safeRelease(decoder);
        return std::nullopt;
    }
    if (FAILED(factory->CreateFormatConverter(&converter))) {
        safeRelease(frame);
        safeRelease(decoder);
        return std::nullopt;
    }
    if (FAILED(converter->Initialize(frame, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
        safeRelease(converter);
        safeRelease(frame);
        safeRelease(decoder);
        return std::nullopt;
    }

    UINT width = 0;
    UINT height = 0;
    frame->GetSize(&width, &height);
    EditableImageData image{};
    image.width = static_cast<int>(width);
    image.height = static_cast<int>(height);
    const std::string extension = toLowerCopy(path.extension().string());
    image.containerType = extension == ".png" ? "png" : "jpg";
    image.pixels.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4U);
    const UINT stride = width * 4U;
    if (FAILED(converter->CopyPixels(nullptr, stride, static_cast<UINT>(image.pixels.size()), image.pixels.data()))) {
        safeRelease(converter);
        safeRelease(frame);
        safeRelease(decoder);
        return std::nullopt;
    }

    safeRelease(converter);
    safeRelease(frame);
    safeRelease(decoder);
    return image;
}

bool VengeApp::saveEditableImage(const fs::path& path, const EditableImageData& image) const {
    return saveEditableImageWithFactory(imagingFactory_, path, image);
}

bool VengeApp::saveEditableImageWithFactory(IWICImagingFactory* factory, const fs::path& path, const EditableImageData& image) const {
    if (factory == nullptr || image.width <= 0 || image.height <= 0 || image.pixels.empty()) {
        return false;
    }

    IWICStream* stream = nullptr;
    IWICBitmapEncoder* encoder = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    IPropertyBag2* propertyBag = nullptr;

    const GUID container = image.containerType == "png" ? GUID_ContainerFormatPng : GUID_ContainerFormatJpeg;
    fs::create_directories(path.parent_path());
    std::error_code removeError;
    fs::remove(path, removeError);
    if (FAILED(factory->CreateStream(&stream))) {
        return false;
    }
    if (FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))) {
        safeRelease(stream);
        return false;
    }
    if (FAILED(factory->CreateEncoder(container, nullptr, &encoder))) {
        safeRelease(stream);
        return false;
    }
    if (FAILED(encoder->Initialize(stream, WICBitmapEncoderNoCache))) {
        safeRelease(encoder);
        safeRelease(stream);
        return false;
    }
    if (FAILED(encoder->CreateNewFrame(&frame, &propertyBag))) {
        safeRelease(encoder);
        safeRelease(stream);
        return false;
    }
    if (FAILED(frame->Initialize(propertyBag))) {
        safeRelease(propertyBag);
        safeRelease(frame);
        safeRelease(encoder);
        safeRelease(stream);
        return false;
    }
    if (FAILED(frame->SetSize(static_cast<UINT>(image.width), static_cast<UINT>(image.height)))) {
        safeRelease(propertyBag);
        safeRelease(frame);
        safeRelease(encoder);
        safeRelease(stream);
        return false;
    }

    HRESULT pixelFormatHr = E_FAIL;
    HRESULT writeHr = E_FAIL;
    if (image.containerType == "png") {
        std::vector<std::uint8_t> encodedPixels = image.pixels;
        for (std::size_t index = 0; index + 3 < encodedPixels.size(); index += 4) {
            std::swap(encodedPixels[index], encodedPixels[index + 2]);
        }
        WICPixelFormatGUID pixelFormat = GUID_WICPixelFormat32bppBGRA;
        pixelFormatHr = frame->SetPixelFormat(&pixelFormat);
        if (SUCCEEDED(pixelFormatHr)) {
            const UINT stride = static_cast<UINT>(image.width) * 4U;
            const UINT bufferSize = static_cast<UINT>(encodedPixels.size());
            writeHr = frame->WritePixels(static_cast<UINT>(image.height), stride, bufferSize, encodedPixels.data());
        }
    } else {
        std::vector<std::uint8_t> encodedPixels(static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) * 3U);
        for (int y = 0; y < image.height; ++y) {
            for (int x = 0; x < image.width; ++x) {
                const std::size_t src = (static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(x)) * 4U;
                const std::size_t dst = (static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(x)) * 3U;
                encodedPixels[dst] = image.pixels[src + 2];
                encodedPixels[dst + 1] = image.pixels[src + 1];
                encodedPixels[dst + 2] = image.pixels[src];
            }
        }
        WICPixelFormatGUID pixelFormat = GUID_WICPixelFormat24bppBGR;
        pixelFormatHr = frame->SetPixelFormat(&pixelFormat);
        if (SUCCEEDED(pixelFormatHr)) {
            const UINT stride = static_cast<UINT>(image.width) * 3U;
            const UINT bufferSize = static_cast<UINT>(encodedPixels.size());
            writeHr = frame->WritePixels(static_cast<UINT>(image.height), stride, bufferSize, encodedPixels.data());
        }
    }
    const bool ok = SUCCEEDED(pixelFormatHr) && SUCCEEDED(writeHr) && SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());

    safeRelease(propertyBag);
    safeRelease(frame);
    safeRelease(encoder);
    safeRelease(stream);
    return ok;
}

VengeApp::EditorImportWriteResult VengeApp::writeImportedAssetToPathWithFactory(
    IWICImagingFactory* factory,
    const AssetCatalogEntry& asset,
    const fs::path& sourcePath,
    const fs::path& destination) const {
    EditorImportWriteResult result{};
    result.assetId = asset.id;
    result.sourceFile = sourcePath;
    result.destinationFile = destination;

    if (!fs::exists(sourcePath) || !fs::is_regular_file(sourcePath)) {
        result.errorMessage = "Source file is missing.";
        return result;
    }

    fs::create_directories(destination.parent_path());
    if (asset.type == "mp3") {
        if (toLowerCopy(sourcePath.extension().string()) != ".mp3") {
            result.errorMessage = "MP3 assets require an MP3 source.";
            return result;
        }
        fs::copy_file(sourcePath, destination, fs::copy_options::overwrite_existing);
        result.success = true;
        return result;
    }

    if (!isImageAssetType(asset.type) || !isSupportedImageImportExtension(sourcePath)) {
        result.errorMessage = "Image assets require a PNG, JPG, JPEG, or WebP source.";
        return result;
    }

    const std::string sourceExt = toLowerCopy(sourcePath.extension().string());
    const bool sourceAlreadyMatchesTarget =
        (asset.type == "png" && sourceExt == ".png") ||
        (asset.type == "jpg" && (sourceExt == ".jpg" || sourceExt == ".jpeg"));

    if (sourceAlreadyMatchesTarget) {
        std::error_code copyError;
        fs::copy_file(sourcePath, destination, fs::copy_options::overwrite_existing, copyError);
        if (copyError) {
            result.errorMessage = "Failed to copy source image directly.";
            return result;
        }
        auto validatedCopy = loadEditableImageWithFactory(factory, destination);
        if (!validatedCopy.has_value()) {
            validatedCopy = loadEditableImageWithGdiplus(destination);
        }
        if (!validatedCopy.has_value()) {
            result.errorMessage = "Copied image failed validation reload.";
            std::error_code ec;
            fs::remove(destination, ec);
            return result;
        }
        result.success = true;
        return result;
    }

    std::optional<EditableImageData> decoded = loadEditableImageWithFactory(factory, sourcePath);
    if (!decoded.has_value()) {
        decoded = loadEditableImageWithGdiplus(sourcePath);
    }
    if (!decoded.has_value()) {
        result.errorMessage = "Failed to decode source image.";
        return result;
    }

    EditableImageData converted = *decoded;
    converted.containerType = asset.type == "png" ? "png" : "jpg";
    const ImageStats sourceStats = computeImageStats(converted.width, converted.height, converted.pixels);

    bool saved = saveEditableImageWithFactory(factory, destination, converted);
    if (!saved) {
        saved = saveEditableImageWithGdiplus(destination, converted);
    }
    if (!saved) {
        result.errorMessage = "Failed to save converted image.";
        std::error_code ec;
        fs::remove(destination, ec);
        return result;
    }

    auto validated = loadEditableImageWithFactory(factory, destination);
    if (!validated.has_value()) {
        validated = loadEditableImageWithGdiplus(destination);
    }
    if (!validated.has_value()) {
        result.errorMessage = "Saved image failed validation reload.";
        std::error_code ec;
        fs::remove(destination, ec);
        return result;
    }

    ImageStats outputStats = computeImageStats(validated->width, validated->height, validated->pixels);
    if (looksSuspiciouslyWhite(sourceStats, outputStats)) {
        const bool retriedWithGdiplus = saveEditableImageWithGdiplus(destination, converted);
        if (retriedWithGdiplus) {
            validated = loadEditableImageWithFactory(factory, destination);
            if (!validated.has_value()) {
                validated = loadEditableImageWithGdiplus(destination);
            }
            if (validated.has_value()) {
                outputStats = computeImageStats(validated->width, validated->height, validated->pixels);
            }
        }

        if (!validated.has_value() || looksSuspiciouslyWhite(sourceStats, outputStats)) {
            result.errorMessage = "Converted image validated as an all-white output.";
            std::error_code ec;
            fs::remove(destination, ec);
            return result;
        }
    }

    result.success = true;
    return result;
}

std::optional<VengeApp::DecodedTextureData> VengeApp::decodeTextureFileWithFactory(IWICImagingFactory* factory, const fs::path& path, int maxDimension) const {
    const auto image = loadEditableImageWithFactory(factory, path);
    if (!image.has_value()) {
        return std::nullopt;
    }

    EditableImageData scaled = *image;
    if (maxDimension > 0 && (scaled.width > maxDimension || scaled.height > maxDimension)) {
        const float scale = static_cast<float>(maxDimension) / static_cast<float>(std::max(scaled.width, scaled.height));
        const int targetWidth = std::max(1, static_cast<int>(std::round(scaled.width * scale)));
        const int targetHeight = std::max(1, static_cast<int>(std::round(scaled.height * scale)));
        std::vector<std::uint8_t> resized(static_cast<std::size_t>(targetWidth) * static_cast<std::size_t>(targetHeight) * 4U);
        for (int y = 0; y < targetHeight; ++y) {
            const int sourceY = std::min(scaled.height - 1, static_cast<int>(std::floor((static_cast<float>(y) / targetHeight) * scaled.height)));
            for (int x = 0; x < targetWidth; ++x) {
                const int sourceX = std::min(scaled.width - 1, static_cast<int>(std::floor((static_cast<float>(x) / targetWidth) * scaled.width)));
                const std::size_t sourceIndex = (static_cast<std::size_t>(sourceY) * static_cast<std::size_t>(scaled.width) + static_cast<std::size_t>(sourceX)) * 4U;
                const std::size_t targetIndex = (static_cast<std::size_t>(y) * static_cast<std::size_t>(targetWidth) + static_cast<std::size_t>(x)) * 4U;
                std::copy_n(scaled.pixels.begin() + static_cast<std::ptrdiff_t>(sourceIndex), 4, resized.begin() + static_cast<std::ptrdiff_t>(targetIndex));
            }
        }
        scaled.width = targetWidth;
        scaled.height = targetHeight;
        scaled.pixels = std::move(resized);
    }

    return DecodedTextureData{scaled.width, scaled.height, scaled.pixels};
}

std::optional<VengeApp::DecodedTextureData> VengeApp::decodeTextureMemoryWithFactory(
    IWICImagingFactory* factory,
    std::span<const std::uint8_t> bytes,
    int maxDimension) const {
    if (factory == nullptr || bytes.empty()) {
        return std::nullopt;
    }

    IWICStream* stream = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* converter = nullptr;
    if (FAILED(factory->CreateStream(&stream))) {
        return std::nullopt;
    }
    if (FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(bytes.data()), static_cast<DWORD>(bytes.size())))) {
        safeRelease(stream);
        return std::nullopt;
    }
    if (FAILED(factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnLoad, &decoder))) {
        safeRelease(stream);
        return std::nullopt;
    }
    if (FAILED(decoder->GetFrame(0, &frame))) {
        safeRelease(decoder);
        safeRelease(stream);
        return std::nullopt;
    }
    if (FAILED(factory->CreateFormatConverter(&converter))) {
        safeRelease(frame);
        safeRelease(decoder);
        safeRelease(stream);
        return std::nullopt;
    }
    if (FAILED(converter->Initialize(frame, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
        safeRelease(converter);
        safeRelease(frame);
        safeRelease(decoder);
        safeRelease(stream);
        return std::nullopt;
    }

    UINT width = 0;
    UINT height = 0;
    frame->GetSize(&width, &height);
    EditableImageData image{};
    image.width = static_cast<int>(width);
    image.height = static_cast<int>(height);
    image.pixels.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4U);
    const UINT stride = width * 4U;
    if (FAILED(converter->CopyPixels(nullptr, stride, static_cast<UINT>(image.pixels.size()), image.pixels.data()))) {
        safeRelease(converter);
        safeRelease(frame);
        safeRelease(decoder);
        safeRelease(stream);
        return std::nullopt;
    }

    safeRelease(converter);
    safeRelease(frame);
    safeRelease(decoder);
    safeRelease(stream);

    if (maxDimension > 0 && (image.width > maxDimension || image.height > maxDimension)) {
        const float scale = static_cast<float>(maxDimension) / static_cast<float>(std::max(image.width, image.height));
        const int targetWidth = std::max(1, static_cast<int>(std::round(image.width * scale)));
        const int targetHeight = std::max(1, static_cast<int>(std::round(image.height * scale)));
        std::vector<std::uint8_t> resized(static_cast<std::size_t>(targetWidth) * static_cast<std::size_t>(targetHeight) * 4U);
        for (int y = 0; y < targetHeight; ++y) {
            const int sourceY = std::min(image.height - 1, static_cast<int>(std::floor((static_cast<float>(y) / targetHeight) * image.height)));
            for (int x = 0; x < targetWidth; ++x) {
                const int sourceX = std::min(image.width - 1, static_cast<int>(std::floor((static_cast<float>(x) / targetWidth) * image.width)));
                const std::size_t sourceIndex = (static_cast<std::size_t>(sourceY) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(sourceX)) * 4U;
                const std::size_t targetIndex = (static_cast<std::size_t>(y) * static_cast<std::size_t>(targetWidth) + static_cast<std::size_t>(x)) * 4U;
                std::copy_n(image.pixels.begin() + static_cast<std::ptrdiff_t>(sourceIndex), 4, resized.begin() + static_cast<std::ptrdiff_t>(targetIndex));
            }
        }
        image.width = targetWidth;
        image.height = targetHeight;
        image.pixels = std::move(resized);
    }

    return DecodedTextureData{image.width, image.height, image.pixels};
}

VengeApp::EditableImageData VengeApp::applyEditorImageAdjustments(const EditableImageData& source, const EditorEditSettings& settings) const {
    EditableImageData output = source;
    const float brightnessOffset = settings.brightness * 255.0f;
    const float contrastFactor = settings.contrast;
    const float saturationFactor = settings.saturation;

    for (std::size_t index = 0; index + 3 < output.pixels.size(); index += 4) {
        float r = static_cast<float>(source.pixels[index]);
        float g = static_cast<float>(source.pixels[index + 1]);
        float b = static_cast<float>(source.pixels[index + 2]);

        r += brightnessOffset;
        g += brightnessOffset;
        b += brightnessOffset;

        r = 128.0f + (r - 128.0f) * contrastFactor;
        g = 128.0f + (g - 128.0f) * contrastFactor;
        b = 128.0f + (b - 128.0f) * contrastFactor;

        const float gray = r * 0.299f + g * 0.587f + b * 0.114f;
        r = gray + (r - gray) * saturationFactor;
        g = gray + (g - gray) * saturationFactor;
        b = gray + (b - gray) * saturationFactor;

        output.pixels[index] = clampByte(r);
        output.pixels[index + 1] = clampByte(g);
        output.pixels[index + 2] = clampByte(b);
        output.pixels[index + 3] = source.pixels[index + 3];
    }

    if (settings.blurRadius > 0) {
        const int radius = settings.blurRadius;
        std::vector<std::uint8_t> blurred = output.pixels;
        for (int y = 0; y < output.height; ++y) {
            for (int x = 0; x < output.width; ++x) {
                float sumR = 0.0f;
                float sumG = 0.0f;
                float sumB = 0.0f;
                float sumA = 0.0f;
                int count = 0;
                for (int offsetY = -radius; offsetY <= radius; ++offsetY) {
                    const int sampleY = std::clamp(y + offsetY, 0, output.height - 1);
                    for (int offsetX = -radius; offsetX <= radius; ++offsetX) {
                        const int sampleX = std::clamp(x + offsetX, 0, output.width - 1);
                        const std::size_t sampleIndex = (static_cast<std::size_t>(sampleY) * static_cast<std::size_t>(output.width) + static_cast<std::size_t>(sampleX)) * 4U;
                        const float alpha = static_cast<float>(output.pixels[sampleIndex + 3]) / 255.0f;
                        sumR += static_cast<float>(output.pixels[sampleIndex]) * alpha;
                        sumG += static_cast<float>(output.pixels[sampleIndex + 1]) * alpha;
                        sumB += static_cast<float>(output.pixels[sampleIndex + 2]) * alpha;
                        sumA += static_cast<float>(output.pixels[sampleIndex + 3]);
                        ++count;
                    }
                }
                const std::size_t targetIndex = (static_cast<std::size_t>(y) * static_cast<std::size_t>(output.width) + static_cast<std::size_t>(x)) * 4U;
                const float averageAlpha = sumA / static_cast<float>(count);
                const float alphaFactor = averageAlpha > 0.0f ? (255.0f / averageAlpha) : 0.0f;
                blurred[targetIndex] = clampByte(sumR / static_cast<float>(count) * alphaFactor);
                blurred[targetIndex + 1] = clampByte(sumG / static_cast<float>(count) * alphaFactor);
                blurred[targetIndex + 2] = clampByte(sumB / static_cast<float>(count) * alphaFactor);
                blurred[targetIndex + 3] = clampByte(averageAlpha);
            }
        }
        output.pixels = std::move(blurred);
    }

    return output;
}

const VengeApp::TextureHandle* VengeApp::ensureThumbnailTexture(const AssetCatalogEntry& asset, const std::string& sourceId) {
    if (asset.type == "mp3") {
        return nullptr;
    }

    std::string cacheKey;
    if (sourceId == "base") {
        cacheKey = asset.id + "#base_thumb";
    } else {
        const auto sourcePath = resolveSourcePath(asset, sourceId);
        if (!sourcePath.has_value()) {
            return nullptr;
        }
        cacheKey = sourcePath->generic_string() + "#thumb";
    }

    if (const auto it = thumbnailCache_.find(cacheKey); it != thumbnailCache_.end()) {
        return &it->second;
    }
    if (thumbnailRequestedKeys_.contains(cacheKey) || thumbnailFailedKeys_.contains(cacheKey)) {
        return nullptr;
    }

    thumbnailRequestedKeys_.insert(cacheKey);
    if (sourceId == "base") {
        const auto bytes = baseAssetStore_.embeddedTextureBytes(asset.id);
        if (!bytes.has_value()) {
            thumbnailRequestedKeys_.erase(cacheKey);
            thumbnailFailedKeys_.insert(cacheKey);
            return nullptr;
        }
        std::vector<std::uint8_t> encoded(bytes->begin(), bytes->end());
        enqueueWorkerTask([this, cacheKey, encoded = std::move(encoded)](IWICImagingFactory* factory) {
            const auto decoded = decodeTextureMemoryWithFactory(factory, encoded, 160);
            enqueueMainThreadTask([this, cacheKey, decoded]() {
                thumbnailRequestedKeys_.erase(cacheKey);
                if (!decoded.has_value()) {
                    thumbnailFailedKeys_.insert(cacheKey);
                    return;
                }
                EditableImageData image{};
                image.width = decoded->width;
                image.height = decoded->height;
                image.pixels = decoded->pixels;
                image.containerType = "png";
                if (const auto texture = loadTextureFromPixels(image, 0)) {
                    thumbnailCache_[cacheKey] = *texture;
                } else {
                    thumbnailFailedKeys_.insert(cacheKey);
                }
            });
        });
    } else {
        const auto sourcePath = resolveSourcePath(asset, sourceId);
        if (!sourcePath.has_value()) {
            thumbnailRequestedKeys_.erase(cacheKey);
            thumbnailFailedKeys_.insert(cacheKey);
            return nullptr;
        }
        enqueueWorkerTask([this, cacheKey, sourcePath = *sourcePath](IWICImagingFactory* factory) {
            const auto decoded = decodeTextureFileWithFactory(factory, sourcePath, 160);
            enqueueMainThreadTask([this, cacheKey, decoded]() {
                thumbnailRequestedKeys_.erase(cacheKey);
                if (!decoded.has_value()) {
                    thumbnailFailedKeys_.insert(cacheKey);
                    return;
                }
                EditableImageData image{};
                image.width = decoded->width;
                image.height = decoded->height;
                image.pixels = decoded->pixels;
                image.containerType = "png";
                if (const auto texture = loadTextureFromPixels(image, 0)) {
                    thumbnailCache_[cacheKey] = *texture;
                } else {
                    thumbnailFailedKeys_.insert(cacheKey);
                }
            });
        });
    }
    return nullptr;
}

const VengeApp::TextureHandle* VengeApp::ensureDetailTexture(const AssetCatalogEntry& asset, const std::string& sourceId) {
    if (asset.type == "mp3") {
        return nullptr;
    }

    std::string cacheKey;
    if (sourceId == "base") {
        cacheKey = asset.id + "#base_detail";
    } else {
        const auto sourcePath = resolveSourcePath(asset, sourceId);
        if (!sourcePath.has_value()) {
            return nullptr;
        }
        cacheKey = sourcePath->generic_string() + "#detail";
    }

    if (detailTexture_.has_value() && detailTextureKey_ == cacheKey) {
        return &detailTexture_.value();
    }
    if (detailTextureRequestedKey_ == cacheKey || detailFailedKeys_.contains(cacheKey)) {
        return nullptr;
    }

    detailTextureRequestedKey_ = cacheKey;
    loadingState_.catalogDetail = true;
    loadingState_.editorDetail = true;
    const std::uint64_t generation = ++detailTextureGeneration_;

    if (sourceId == "base") {
        const auto bytes = baseAssetStore_.embeddedTextureBytes(asset.id);
        if (!bytes.has_value()) {
            detailTextureRequestedKey_.clear();
            detailFailedKeys_.insert(cacheKey);
            loadingState_.catalogDetail = false;
            loadingState_.editorDetail = false;
            return nullptr;
        }
        std::vector<std::uint8_t> encoded(bytes->begin(), bytes->end());
        enqueueWorkerTask([this, cacheKey, generation, encoded = std::move(encoded)](IWICImagingFactory* factory) {
            const auto decoded = decodeTextureMemoryWithFactory(factory, encoded, 768);
            enqueueMainThreadTask([this, cacheKey, generation, decoded]() {
                if (generation != detailTextureGeneration_) {
                    return;
                }
                detailTextureRequestedKey_.clear();
                loadingState_.catalogDetail = false;
                loadingState_.editorDetail = false;
                if (detailTexture_.has_value()) {
                    releaseTexture(detailTexture_->textureId);
                    detailTexture_.reset();
                    detailTextureKey_.clear();
                }
                if (!decoded.has_value()) {
                    detailFailedKeys_.insert(cacheKey);
                    return;
                }
                EditableImageData image{};
                image.width = decoded->width;
                image.height = decoded->height;
                image.pixels = decoded->pixels;
                image.containerType = "png";
                if (const auto texture = loadTextureFromPixels(image, 0)) {
                    detailTexture_ = *texture;
                    detailTextureKey_ = cacheKey;
                } else {
                    detailFailedKeys_.insert(cacheKey);
                }
            });
        });
    } else {
        const auto sourcePath = resolveSourcePath(asset, sourceId);
        if (!sourcePath.has_value()) {
            detailTextureRequestedKey_.clear();
            detailFailedKeys_.insert(cacheKey);
            loadingState_.catalogDetail = false;
            loadingState_.editorDetail = false;
            return nullptr;
        }
        enqueueWorkerTask([this, cacheKey, generation, sourcePath = *sourcePath](IWICImagingFactory* factory) {
            const auto decoded = decodeTextureFileWithFactory(factory, sourcePath, 768);
            enqueueMainThreadTask([this, cacheKey, generation, decoded]() {
                if (generation != detailTextureGeneration_) {
                    return;
                }
                detailTextureRequestedKey_.clear();
                loadingState_.catalogDetail = false;
                loadingState_.editorDetail = false;
                if (detailTexture_.has_value()) {
                    releaseTexture(detailTexture_->textureId);
                    detailTexture_.reset();
                    detailTextureKey_.clear();
                }
                if (!decoded.has_value()) {
                    detailFailedKeys_.insert(cacheKey);
                    return;
                }
                EditableImageData image{};
                image.width = decoded->width;
                image.height = decoded->height;
                image.pixels = decoded->pixels;
                image.containerType = "png";
                if (const auto texture = loadTextureFromPixels(image, 0)) {
                    detailTexture_ = *texture;
                    detailTextureKey_ = cacheKey;
                } else {
                    detailFailedKeys_.insert(cacheKey);
                }
            });
        });
    }
    return nullptr;
}

void VengeApp::releaseTexture(unsigned int textureId) const {
    if (textureId != 0U) {
        glDeleteTextures(1, &textureId);
    }
}

void VengeApp::invalidatePreviewForSourcePath(const fs::path& sourcePath) {
    const std::string pathKey = sourcePath.generic_string();
    const std::string thumbKey = pathKey + "#thumb";
    const std::string detailKey = pathKey + "#detail";

    if (const auto thumbnailIt = thumbnailCache_.find(thumbKey); thumbnailIt != thumbnailCache_.end()) {
        releaseTexture(thumbnailIt->second.textureId);
        thumbnailCache_.erase(thumbnailIt);
    }
    thumbnailRequestedKeys_.erase(thumbKey);
    thumbnailFailedKeys_.erase(thumbKey);

    if (detailTextureKey_ == detailKey && detailTexture_.has_value()) {
        releaseTexture(detailTexture_->textureId);
        detailTexture_.reset();
        detailTextureKey_.clear();
    }
    if (detailTextureRequestedKey_ == detailKey) {
        detailTextureRequestedKey_.clear();
    }
    detailFailedKeys_.erase(detailKey);
}

void VengeApp::invalidatePreviewForAssetSource(const AssetCatalogEntry& asset, const std::string& sourceId) {
    if (asset.type == "mp3") {
        return;
    }
    if (sourceId == "base") {
        const std::string thumbKey = asset.id + "#base_thumb";
        const std::string detailKey = asset.id + "#base_detail";
        if (const auto thumbnailIt = thumbnailCache_.find(thumbKey); thumbnailIt != thumbnailCache_.end()) {
            releaseTexture(thumbnailIt->second.textureId);
            thumbnailCache_.erase(thumbnailIt);
        }
        thumbnailRequestedKeys_.erase(thumbKey);
        thumbnailFailedKeys_.erase(thumbKey);
        if (detailTextureKey_ == detailKey && detailTexture_.has_value()) {
            releaseTexture(detailTexture_->textureId);
            detailTexture_.reset();
            detailTextureKey_.clear();
        }
        if (detailTextureRequestedKey_ == detailKey) {
            detailTextureRequestedKey_.clear();
        }
        detailFailedKeys_.erase(detailKey);
        return;
    }

    if (const auto sourcePath = resolveSourcePath(asset, sourceId); sourcePath.has_value()) {
        invalidatePreviewForSourcePath(*sourcePath);
    }
}

void VengeApp::invalidatePreviewForEditorAssets(const std::string& modId, std::span<const std::string> assetIds) {
    for (const auto& assetId : assetIds) {
        const auto catalogIt = catalogById_.find(assetId);
        if (catalogIt == catalogById_.end()) {
            continue;
        }
        invalidatePreviewForAssetSource(catalogIt->second, modId);
    }
}

void VengeApp::clearPreviewCaches() {
    for (const auto& [_, texture] : thumbnailCache_) {
        releaseTexture(texture.textureId);
    }
    thumbnailCache_.clear();
    thumbnailRequestedKeys_.clear();
    thumbnailFailedKeys_.clear();
    detailFailedKeys_.clear();
    detailTextureRequestedKey_.clear();

    if (detailTexture_.has_value()) {
        releaseTexture(detailTexture_->textureId);
        detailTexture_.reset();
    }
    detailTextureKey_.clear();
    clearEditorPreviewTexture();
}

void VengeApp::clearEditorPreviewTexture() {
    if (editorPreviewTexture_.has_value()) {
        releaseTexture(editorPreviewTexture_->textureId);
        editorPreviewTexture_.reset();
    }
    editorPreviewTextureKey_.clear();
}

}  // namespace venge
