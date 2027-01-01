#include "asset_inventory.hpp"

#include <algorithm>
#include <stdexcept>
#include <string_view>
#include <utility>
#include "rive/assets/audio_asset.hpp"
#include "rive/assets/blob_asset.hpp"
#include "rive/assets/font_asset.hpp"
#include "rive/assets/image_asset.hpp"
#include "rive/assets/manifest_asset.hpp"
#include "rive/assets/script_asset.hpp"
#include "rive/assets/script_module_asset.hpp"
#include "rive/assets/shader_asset.hpp"
#include "rive/signed_content_header.hpp"

std::string assetType(const rive::FileAsset& asset)
{
    switch (asset.coreType())
    {
        case rive::ImageAsset::typeKey:
            return "image";
        case rive::FontAsset::typeKey:
            return "font";
        case rive::AudioAsset::typeKey:
            return "audio";
        case rive::BlobAsset::typeKey:
            return "blob";
        case rive::ScriptAsset::typeKey:
        case rive::ScriptModuleAsset::typeKey:
            return "script";
        case rive::ShaderAsset::typeKey:
            return "shader";
        case rive::ManifestAsset::typeKey:
            return "manifest";
        default:
            return "unknown";
    }
}

static std::string detectFormat(const rive::FileAsset& asset,
                                rive::Span<const uint8_t> bytes)
{
    using namespace std::string_view_literals;
    const std::string_view data(reinterpret_cast<const char*>(bytes.data()),
                                bytes.size());
    const auto starts = [data](std::string_view prefix) {
        return data.substr(0, prefix.size()) == prefix;
    };

    if (starts("\x89PNG\r\n\x1a\n"))
    {
        return "png";
    }
    if (starts("\xff\xd8\xff"))
    {
        return "jpeg";
    }
    if (data.size() >= 12 && starts("RIFF"))
    {
        if (data.substr(8, 4) == "WEBP")
        {
            return "webp";
        }
        if (data.substr(8, 4) == "WAVE")
        {
            return "wav";
        }
    }
    if (starts("\0\1\0\0"sv) ||
        (asset.coreType() == rive::FontAsset::typeKey && starts("true")))
    {
        return "ttf";
    }
    if (starts("OTTO"))
    {
        return "otf";
    }
    if (starts("OggS"))
    {
        return "ogg";
    }
    if (starts("fLaC"))
    {
        return "flac";
    }
    if (starts("ID3") ||
        (bytes.size() >= 2 && bytes[0] == 0xff && (bytes[1] & 0xe6) == 0xe2))
    {
        return "mp3";
    }
    if (starts("\x1bLua"))
    {
        return "lua-bytecode";
    }

    // Rive wraps Luau, shader and module bytes in a SignedContentHeader.
    // Inspect the payload only. The exported bytes keep this header intact.
    const rive::SignedContentHeader header(bytes);
    if (!header.isValid())
    {
        return "unknown";
    }
    const auto payload = header.content();
    if (asset.coreType() == rive::ScriptAsset::typeKey && payload.size() >= 3 &&
        payload[0] >= 4 && payload[0] <= 13 && payload[1] >= 1 &&
        payload[1] <= 3)
    {
        // Luau bytecode and type encoding versions in the pinned runtime.
        return "lua-bytecode";
    }
    if (asset.coreType() == rive::ShaderAsset::typeKey &&
        data.substr(header.contentOffset(), 4) == "BTSR")
    {
        return "rstb";
    }
    if (asset.coreType() == rive::ScriptModuleAsset::typeKey &&
        data.substr(header.contentOffset(), 4) == "\0asm"sv)
    {
        return "wasm";
    }
    return "unknown";
}

bool AssetContentTracker::loadContents(rive::FileAsset& asset,
                                       rive::Span<const uint8_t> bytes,
                                       rive::Factory*)
{
    auto& content = contents[&asset];
    if (bytes.empty())
    {
        content.storage = "reference";
    }
    else
    {
        content.storage = "embedded";
        content.size = bytes.size();
        content.format = detectFormat(asset, bytes);
        if (retainBytes)
        {
            content.bytes.assign(reinterpret_cast<const char*>(bytes.data()),
                                 bytes.size());
        }
    }
    return false; // Let the runtime perform its normal decoding.
}

AssetContent AssetContentTracker::take(const rive::FileAsset* asset)
{
    auto entry = contents.extract(asset);
    return entry.empty() ? AssetContent{} : std::move(entry.mapped());
}

static bool alphanumeric(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9');
}

std::string assetExportPath(const std::string& inputKey,
                            size_t index,
                            const std::string& uniqueFilename,
                            const std::string& format)
{
    if (inputKey.empty() ||
        !std::all_of(inputKey.begin(), inputKey.end(), alphanumeric))
    {
        throw std::runtime_error("Invalid asset export key: " + inputKey);
    }
    auto name = uniqueFilename.substr(0, uniqueFilename.rfind('.'));
    // Bound the component length even for very long authored names. The
    // original slot keeps truncated and identically sanitized names distinct.
    name.resize(std::min<size_t>(name.size(), 180));
    for (char& c : name)
    {
        if (!alphanumeric(c) && c != '-' && c != '_')
        {
            c = '_';
        }
    }
    // .luac is an inspection copy. Wrapped Luau keeps its Rive header
    // (including any signature) and cannot be loaded as a raw Lua chunk.
    const auto extension = format == "unknown"        ? "bin"
                           : format == "lua-bytecode" ? "luac"
                                                      : format;
    return inputKey + "/" + std::to_string(index) + "-" + name + "." +
           extension;
}
