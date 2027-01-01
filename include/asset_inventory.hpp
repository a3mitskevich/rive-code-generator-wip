#pragma once

#include <string>
#include <unordered_map>
#include "rive/file_asset_loader.hpp"

struct AssetContent
{
    std::string storage = "unknown";
    size_t size = 0;
    std::string format;
    std::string bytes;
};

// The loader observes in-band data before the runtime decodes or moves it.
class AssetContentTracker final : public rive::FileAssetLoader
{
public:
    explicit AssetContentTracker(bool exportAssets) : retainBytes(exportAssets)
    {}

    bool loadContents(rive::FileAsset&,
                      rive::Span<const uint8_t>,
                      rive::Factory*) override;
    AssetContent take(const rive::FileAsset* asset);

private:
    bool retainBytes;
    std::unordered_map<const rive::FileAsset*, AssetContent> contents;
};

std::string assetType(const rive::FileAsset& asset);
std::string assetExportPath(const std::string& inputKey,
                            size_t index,
                            const std::string& uniqueFilename,
                            const std::string& format);
