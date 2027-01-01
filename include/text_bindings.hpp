#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace rive
{
class File;
}

namespace text_bindings
{
constexpr size_t maxDepth = 64;
using Id = std::optional<uint32_t>;

struct Path
{
    bool relative;
    std::vector<uint32_t> ids;
    std::vector<std::string> names;
};

struct Host
{
    uint32_t id;
    std::string name;
    uint32_t artboardIndex;
    std::optional<Path> vmPath;
};

struct Converter
{
    Id id;
    uint16_t typeKey;
    std::string name;
    Id trimType;
};

struct Source
{
    explicit Source(std::string kind) : kind(std::move(kind)) {}

    std::string kind;
    std::optional<Path> path;
    std::string flow;
    std::optional<Converter> converter;
    Id animationIndex;
    std::vector<std::string> values;
};

struct Axis
{
    std::string tag;
    float value;
};

struct Binding
{
    uint32_t artboardIndex;
    std::string artboardName;
    std::vector<Host> instancePath;
    uint32_t runId;
    std::string runName;
    std::string text;
    Id styleId;
    Id fontAssetId; // Index into File::assets() before any sorting.
    Id assetId;     // FileAsset::assetId(), in a separate ID space.
    std::optional<std::string> fontName;
    std::vector<Axis> axes;
    Id weight;
    std::vector<Source> sources;
    std::vector<std::string> unresolved;
};

struct Diagnostic
{
    std::string code;
    std::string message;
    Id artboardIndex;
    Id objectId;
    Id bindingIndex;
};

struct Result
{
    std::vector<Binding> bindings;
    std::vector<Diagnostic> diagnostics;

    bool complete() const { return diagnostics.empty(); }
};

// Read authored definitions before applying a VM or advancing an animation.
// All returned values are owned by the caller, independent of the file.
Result extract(rive::File& file, bool importIncomplete = false);
std::string bindingsJson(const Result& result);
std::string diagnosticsJson(const Result& result);
} // namespace text_bindings
