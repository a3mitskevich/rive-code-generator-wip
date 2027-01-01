#include <algorithm>
#include <cerrno>
#include <cctype>
#include <climits>
#include <csignal>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <sys/stat.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <share.h>
#else
#include <unistd.h>
#endif

#include "CLIUTILS/CLI11.hpp"
#include "asset_inventory.hpp"
#include "console_output.h"
#include "default_template.h"
#include "generator_version.h"
#include "sha256.h"
#include "text_bindings.hpp"
#include "text_import_warnings.hpp"
#include "kainjow/mustache.hpp"
#include "rive/animation/linear_animation_instance.hpp"
#include "rive/animation/state_machine_input_instance.hpp"
#include "rive/animation/state_machine_instance.hpp"
#include "rive/assets/image_asset.hpp"
#include "rive/file.hpp"
#include "rive/generated/animation/state_machine_bool_base.hpp"
#include "rive/generated/animation/state_machine_number_base.hpp"
#include "rive/generated/animation/state_machine_trigger_base.hpp"
#include "rive/text/utf.hpp"
#include "rive/viewmodel/data_enum.hpp"
#include "rive/viewmodel/data_enum_value.hpp"
#include "rive/viewmodel/runtime/viewmodel_runtime.hpp"
#include "rive/viewmodel/viewmodel_property_enum.hpp"
#include "rive/animation/linear_animation.hpp"
#include "rive/animation/loop.hpp"
#include "rive/event.hpp"
#include "rive/open_url_event.hpp"
#include "rive/audio_event.hpp"
#include "rive/custom_property_number.hpp"
#include "rive/custom_property_boolean.hpp"
#include "rive/custom_property_string.hpp"
#include "rive/custom_property_color.hpp"
#include "rive/custom_property_enum.hpp"
#include "rive/custom_property_trigger.hpp"
#include "rive/animation/state_machine_layer.hpp"
#include "rive/animation/layer_state.hpp"
#include "rive/animation/animation_state.hpp"
#include "rive/animation/any_state.hpp"
#include "rive/animation/entry_state.hpp"
#include "rive/animation/exit_state.hpp"
#include "rive/animation/state_transition.hpp"
#include "rive/text/text.hpp"
#include "rive/text/text_value_run.hpp"
#include "rive/text/text_style.hpp"
#include "rive/text/text_style_paint.hpp"
#include "rive/text_engine.hpp"
#include "rive/viewmodel/viewmodel.hpp"
#include "rive/viewmodel/viewmodel_instance.hpp"
#include "rive/viewmodel/viewmodel_instance_string.hpp"
#include "rive/viewmodel/viewmodel_instance_number.hpp"
#include "rive/viewmodel/viewmodel_instance_boolean.hpp"
#include "rive/viewmodel/viewmodel_instance_color.hpp"
#include "rive/viewmodel/viewmodel_instance_enum.hpp"
#include "rive/viewmodel/viewmodel_instance_value.hpp"
#include "rive/viewmodel/viewmodel_property_viewmodel.hpp"
#include "rive/viewmodel/runtime/viewmodel_instance_runtime.hpp"
#include "rive/viewmodel/runtime/viewmodel_instance_list_runtime.hpp"
#include "utils/no_op_factory.hpp"

const std::string generatedFileName = "rive_generated";

enum class CaseStyle
{
    Camel,
    Pascal,
    Snake,
    Kebab,
};

enum class Language
{
    Dart,
    JavaScript
};

struct InputInfo
{
    std::string name;
    std::string type;
    std::string defaultValue;
};

struct TextValueRunInfo
{
    std::string name;
    std::string defaultValue;
    float fontSize = 0.f;
    float lineHeight = 0.f;
    float letterSpacing = 0.f;
    std::string fontAssetId;
    std::string align;         // left | right | center
    std::string verticalAlign; // top | middle | bottom
    std::string sizing;        // autoWidth | autoHeight | fixed
    std::string overflow;      // visible | hidden | clipped | ellipsis | fit
    std::string wrap;          // wrap | noWrap
};

struct NestedTextValueRunInfo
{
    std::string name;
    std::string path;
};

struct AssetInfo
{
    std::string name;
    std::string originalName;
    size_t index = 0;
    std::string type;
    AssetContent content;
    std::string assetId;
    std::string cdnUuid;
    std::string cdnBaseUrl;
    std::string uniqueFilename;
    std::string exportedPath;
    float width = 0.f;
    float height = 0.f;
};

struct AnimationInfo
{
    std::string name;
    uint32_t fps = 0;
    float durationSeconds = 0.f;
    std::string loop; // oneShot | loop | pingPong
    float speed = 1.f;
};

struct EventPropertyInfo
{
    std::string name;
    std::string type; // number | boolean | string | color | enum | trigger
    std::string defaultValue;
};

struct EventInfo
{
    std::string name;
    std::string type; // general | openUrl | audio
    std::string url;
    std::string target;
    std::string assetId;
    std::vector<EventPropertyInfo> properties;
};

struct EnumValueInfo
{
    std::string key;
    std::string value;
};

struct EnumInfo
{
    std::string name;
    std::vector<EnumValueInfo> values;
};

struct PropertyInfo
{
    std::string name;
    std::string type;
    std::string backingName;
    std::string defaultValue;
    bool hasDefaultValue = false;
};

struct ViewModelInfo
{
    std::string name;
    std::vector<PropertyInfo> properties;
    std::vector<std::string> instanceNames;
};

struct StateInfo
{
    std::string name;
    std::string type; // entry | exit | any | animation | other
    std::vector<std::string> transitions; // target state names
};

struct StateMachineInfo
{
    std::string name;
    std::vector<InputInfo> inputs;
    std::vector<StateInfo> states;
};

struct ArtboardData
{
    std::string artboardName;
    std::string artboardPascalCase;
    std::string artboardCameCase;
    std::string artboardSnakeCase;
    std::string artboardKebabCase;
    std::vector<AnimationInfo> animations;
    std::vector<StateMachineInfo> stateMachines;
    std::vector<TextValueRunInfo> textValueRuns;
    std::vector<NestedTextValueRunInfo> nestedTextValueRuns;
    std::vector<EventInfo> events;
    float width = 0.f;
    float height = 0.f;
    float originX = 0.f;
    float originY = 0.f;
    bool clip = false;
    bool hasDefaultStateMachine = false;
    std::string defaultStateMachineName;
    bool hasBoundViewModel = false;
    std::string boundViewModelName;
};

struct RiveFileData
{
    std::string rivPath;
    std::string rivSha256;
    text_bindings::Result textBindings;
    std::string rivName;
    std::string rivPascalCase;
    std::string rivCameCase;
    std::string riveSnakeCase;
    std::string rivKebabCase;
    std::vector<ArtboardData> artboards;
    std::vector<AssetInfo> assets;
    std::vector<EnumInfo> enums;
    std::vector<ViewModelInfo> viewmodels;
};

// Helper function to convert a string to the specified case style
static std::string toCaseHelper(const std::string& str, CaseStyle style)
{
    if (str.empty())
    {
        return "X"; // Same identifier fallback as for punctuation-only names.
    }

    std::stringstream result;
    bool capitalizeNext = (style == CaseStyle::Pascal);
    bool firstChar = true;

    // Check if the first character is a digit
    if (std::isdigit(static_cast<unsigned char>(str.front())))
    {
        result << 'n';         // Prepend 'n' for number
        capitalizeNext = true; // Capitalize the first digit
        firstChar = false;
    }

    // Process the string
    for (unsigned char c : str)
    {
        if (std::isalnum(c))
        {
            if (capitalizeNext)
            {
                result << static_cast<char>(std::toupper(c));
                capitalizeNext = false;
            }
            else
            {
                result << static_cast<char>(
                    style == CaseStyle::Pascal ? c : std::tolower(c));
            }
            firstChar = false;
        }
        else if (c == ' ' || c == '_' || c == '-')
        {
            if (!firstChar)
            {
                switch (style)
                {
                    case CaseStyle::Camel:
                    case CaseStyle::Pascal:
                        capitalizeNext = true;
                        break;
                    case CaseStyle::Snake:
                        result << '_';
                        break;
                    case CaseStyle::Kebab:
                        result << '-';
                        break;
                }
            }
        }
        // All other characters are ignored
    }

    // Ensure the result is not empty and starts with a letter
    std::string finalResult = result.str();
    if (finalResult.empty() ||
        !std::isalpha(static_cast<unsigned char>(finalResult.front())))
    {
        finalResult = "X" + finalResult;
    }

    return finalResult;
}

static std::string toCamelCase(const std::string& str)
{
    std::string result = toCaseHelper(str, CaseStyle::Camel);
    // TODO: These handlers are generic to dart, we need to make something more
    // generic to handle all languages
    // Handle Dart reserved keywords
    if (result == "with" || result == "class" || result == "enum" ||
        result == "var" || result == "const" || result == "final" ||
        result == "static" || result == "void" || result == "int" ||
        result == "double" || result == "bool" || result == "String" ||
        result == "List" || result == "Map" || result == "dynamic" ||
        result == "null" || result == "true" || result == "false")
    {
        result = result + "Value";
    }
    return result;
}

static std::string toPascalCase(const std::string& str)
{
    return toCaseHelper(str, CaseStyle::Pascal);
}

static std::string toSnakeCase(const std::string& str)
{
    return toCaseHelper(str, CaseStyle::Snake);
}

static std::string toKebabCase(const std::string& str)
{
    return toCaseHelper(str, CaseStyle::Kebab);
}

static std::string sanitizeString(const std::string& input)
{
    std::string output;
    for (unsigned char c : input)
    {
        switch (c)
        {
            case '\n':
                output += "\\n";
                break;
            case '\r':
                output += "\\r";
                break;
            case '\t':
                output += "\\t";
                break;
            case '\"':
                output += "\\\"";
                break;
            case '\\':
                output += "\\\\";
                break;
            default:
                // Preserve UTF-8 bytes and escape ASCII control characters.
                if (c >= 0x20 && c != 0x7f)
                {
                    output += static_cast<char>(c);
                }
                else
                {
                    char hex[7];
                    std::snprintf(hex,
                                  sizeof(hex),
                                  "\\u%04x",
                                  static_cast<unsigned int>(c));
                    output += hex;
                }
        }
    }
    return output;
}

// Format a float without trailing zeros (e.g. 1920.0 -> "1920", 0.5 -> "0.5")
static std::string formatNumber(float value)
{
    std::ostringstream out;
    out << value;
    return out.str();
}

static std::string loopToString(rive::Loop loop)
{
    switch (loop)
    {
        case rive::Loop::oneShot:
            return "oneShot";
        case rive::Loop::loop:
            return "loop";
        case rive::Loop::pingPong:
            return "pingPong";
        default:
            return "oneShot";
    }
}

static std::string textAlignToString(rive::TextAlign align)
{
    switch (align)
    {
        case rive::TextAlign::left:
            return "left";
        case rive::TextAlign::right:
            return "right";
        case rive::TextAlign::center:
            return "center";
        default:
            return "left";
    }
}

static std::string verticalTextAlignToString(rive::VerticalTextAlign align)
{
    switch (align)
    {
        case rive::VerticalTextAlign::top:
            return "top";
        case rive::VerticalTextAlign::middle:
            return "middle";
        case rive::VerticalTextAlign::bottom:
            return "bottom";
        default:
            return "top";
    }
}

static std::string textSizingToString(rive::TextSizing sizing)
{
    switch (sizing)
    {
        case rive::TextSizing::autoWidth:
            return "autoWidth";
        case rive::TextSizing::autoHeight:
            return "autoHeight";
        case rive::TextSizing::fixed:
            return "fixed";
        default:
            return "autoWidth";
    }
}

static std::string textOverflowToString(rive::TextOverflow overflow)
{
    switch (overflow)
    {
        case rive::TextOverflow::visible:
            return "visible";
        case rive::TextOverflow::hidden:
            return "hidden";
        case rive::TextOverflow::clipped:
            return "clipped";
        case rive::TextOverflow::ellipsis:
            return "ellipsis";
        case rive::TextOverflow::fit:
            return "fit";
        default:
            return "visible";
    }
}

static std::string textWrapToString(rive::TextWrap wrap)
{
    switch (wrap)
    {
        case rive::TextWrap::wrap:
            return "wrap";
        case rive::TextWrap::noWrap:
            return "noWrap";
        default:
            return "wrap";
    }
}

// Display name + kind for a state-machine layer state.
static void describeLayerState(const rive::LayerState* state,
                               std::string& outName,
                               std::string& outType)
{
    if (state->is<rive::AnimationState>())
    {
        outType = "animation";
        const auto* animState = state->as<rive::AnimationState>();
        if (const auto* anim = animState->animation())
        {
            outName = anim->name();
        }
    }
    else if (state->is<rive::AnyState>())
    {
        outType = "any";
        outName = "any";
    }
    else if (state->is<rive::EntryState>())
    {
        outType = "entry";
        outName = "entry";
    }
    else if (state->is<rive::ExitState>())
    {
        outType = "exit";
        outName = "exit";
    }
    else
    {
        outType = "other";
    }
}

static std::optional<std::string> readBinaryFile(
    const std::filesystem::path& path)
{
    if (!std::filesystem::is_regular_file(path))
    {
        return std::nullopt;
    }

    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const std::streamoff length = file.tellg();
    if (length < 0 || length > std::numeric_limits<std::streamsize>::max() ||
        static_cast<std::uintmax_t>(length) > std::string().max_size())
    {
        return std::nullopt;
    }
    std::string bytes(static_cast<std::size_t>(length), '\0');
    if (!file.seekg(0) || !file.read(bytes.data(), length))
    {
        return std::nullopt;
    }
    return bytes;
}

static std::vector<AnimationInfo> getAnimationsFromArtboard(
    rive::ArtboardInstance* artboard)
{
    std::vector<AnimationInfo> animations;
    auto animationCount = artboard->animationCount();
    for (int i = 0; i < animationCount; i++)
    {
        auto animationInstance = artboard->animationAt(i);
        if (!animationInstance)
        {
            throw std::runtime_error("Cannot read animation " +
                                     std::to_string(i) + " on artboard " +
                                     artboard->name());
        }
        AnimationInfo info;
        info.name = animationInstance->name();
        if (const auto* animation = animationInstance->animation())
        {
            info.fps = animation->fps();
            info.durationSeconds = animation->durationSeconds();
            info.loop = loopToString(animation->loop());
            info.speed = animation->speed();
        }
        animations.push_back(info);
    }
    return animations;
}

static std::vector<EventInfo> getEventsFromArtboard(
    rive::ArtboardInstance* artboard)
{
    std::vector<EventInfo> eventsInfo;
    std::vector<rive::Event*> events = artboard->find<rive::Event>();

    for (auto* event : events)
    {
        if (event->name().empty())
        {
            continue;
        }

        EventInfo info;
        info.name = event->name();

        if (event->is<rive::OpenUrlEvent>())
        {
            auto* openUrl = event->as<rive::OpenUrlEvent>();
            info.type = "openUrl";
            info.url = openUrl->url();
            info.target = std::to_string(openUrl->targetValue());
        }
        else if (event->is<rive::AudioEvent>())
        {
            auto* audio = event->as<rive::AudioEvent>();
            info.type = "audio";
            info.assetId = std::to_string(audio->assetId());
        }
        else
        {
            info.type = "general";
        }

        for (auto* prop : event->customProperties())
        {
            if (prop->name().empty())
            {
                continue;
            }
            EventPropertyInfo propInfo;
            propInfo.name = prop->name();

            switch (prop->coreType())
            {
                case rive::CustomPropertyNumberBase::typeKey:
                    propInfo.type = "number";
                    propInfo.defaultValue = formatNumber(
                        prop->as<rive::CustomPropertyNumber>()->propertyValue());
                    break;
                case rive::CustomPropertyBooleanBase::typeKey:
                    propInfo.type = "boolean";
                    propInfo.defaultValue =
                        prop->as<rive::CustomPropertyBoolean>()->propertyValue()
                            ? "true"
                            : "false";
                    break;
                case rive::CustomPropertyStringBase::typeKey:
                    propInfo.type = "string";
                    propInfo.defaultValue =
                        prop->as<rive::CustomPropertyString>()->propertyValue();
                    break;
                case rive::CustomPropertyColorBase::typeKey:
                    propInfo.type = "color";
                    propInfo.defaultValue = std::to_string(
                        prop->as<rive::CustomPropertyColor>()->propertyValue());
                    break;
                case rive::CustomPropertyEnumBase::typeKey:
                    propInfo.type = "enum";
                    propInfo.defaultValue = std::to_string(
                        prop->as<rive::CustomPropertyEnum>()->propertyValue());
                    break;
                case rive::CustomPropertyTriggerBase::typeKey:
                    propInfo.type = "trigger";
                    propInfo.defaultValue = "";
                    break;
                default:
                    propInfo.type = "unknown";
                    propInfo.defaultValue = "";
                    break;
            }
            info.properties.push_back(propInfo);
        }

        std::sort(info.properties.begin(), info.properties.end(),
                  [](const EventPropertyInfo& a, const EventPropertyInfo& b) {
                      return a.name < b.name;
                  });

        eventsInfo.push_back(info);
    }

    std::sort(eventsInfo.begin(), eventsInfo.end(),
              [](const EventInfo& a, const EventInfo& b) {
                  return a.name < b.name;
              });

    return eventsInfo;
}

static std::vector<StateMachineInfo>
getStateMachinesFromArtboard(rive::ArtboardInstance* artboard)
{
    std::vector<StateMachineInfo> stateMachines;
    auto stateMachineCount = artboard->stateMachineCount();
    for (size_t i = 0; i < stateMachineCount; i++)
    {
        auto stateMachine = artboard->stateMachineAt(i);
        if (!stateMachine)
        {
            throw std::runtime_error("Cannot read state machine " +
                                     std::to_string(i) + " on artboard " +
                                     artboard->name());
        }
        StateMachineInfo smInfo;
        smInfo.name = stateMachine->name();

        auto inputCount = stateMachine->inputCount();
        for (size_t j = 0; j < inputCount; j++)
        {
            auto input = stateMachine->input(j);
            if (!input)
            {
                throw std::runtime_error(
                    "Cannot read input " + std::to_string(j) +
                    " of state machine " + std::to_string(i) + " ('" +
                    smInfo.name + "') on artboard '" + artboard->name() + "'");
            }

            std::string inputType;
            std::string defaultValue;

            // Determine the input type and default value
            switch (input->inputCoreType())
            {
                case rive::StateMachineNumberBase::typeKey:
                {
                    auto smiNumberInput = static_cast<rive::SMINumber*>(input);
                    inputType = "number";
                    defaultValue = std::to_string(smiNumberInput->value());
                    break;
                }
                case rive::StateMachineTriggerBase::typeKey:
                {
                    inputType = "trigger";
                    defaultValue = "false";
                    break;
                }
                case rive::StateMachineBoolBase::typeKey:
                {
                    auto smiBoolInput = static_cast<rive::SMIBool*>(input);
                    inputType = "boolean";
                    defaultValue = smiBoolInput->value() ? "true" : "false";
                    break;
                }
                default:
                {
                    inputType = "unknown";
                    defaultValue = "";
                    break;
                }
            }

            smInfo.inputs.push_back({input->name(), inputType, defaultValue});
        }

        // States and transitions from the state machine definition.
        if (const auto* definition = artboard->stateMachine(i))
        {
            for (size_t l = 0; l < definition->layerCount(); l++)
            {
                const auto* layer = definition->layer(l);
                if (!layer)
                {
                    continue;
                }
                for (size_t s = 0; s < layer->stateCount(); s++)
                {
                    const auto* state = layer->state(s);
                    if (!state)
                    {
                        continue;
                    }
                    StateInfo stateInfo;
                    describeLayerState(state, stateInfo.name, stateInfo.type);

                    for (size_t t = 0; t < state->transitionCount(); t++)
                    {
                        const auto* transition = state->transition(t);
                        if (transition && transition->stateTo())
                        {
                            std::string toName, toType;
                            describeLayerState(transition->stateTo(),
                                               toName,
                                               toType);
                            if (!toName.empty())
                            {
                                stateInfo.transitions.push_back(toName);
                            }
                        }
                    }
                    smInfo.states.push_back(stateInfo);
                }
            }
        }

        stateMachines.push_back(smInfo);
    }
    return stateMachines;
}

struct RiveInput
{
    std::string path;
    std::string relativePath;
};

// POSIX filenames may contain arbitrary bytes. Check the exact encoding,
// including overlong sequences and a literal (valid) replacement character.
static void validatePath(const std::string& path)
{
    auto* cursor = reinterpret_cast<const uint8_t*>(path.data());
    const auto* end = cursor + path.size();
    while (cursor < end)
    {
        const auto* start = cursor;
        const auto scalar = rive::UTF::NextUTF8(&cursor, end);
        uint8_t encoded[4];
        const auto size = rive::UTF::Encode(encoded, scalar);
        if ((scalar >= 0xd800 && scalar <= 0xdfff) ||
            size != cursor - start || !std::equal(start, cursor, encoded))
        {
            throw std::runtime_error("Path contains invalid UTF-8");
        }
    }
}

static std::vector<RiveInput> findRiveFiles(
    const std::vector<std::string>& paths,
    const std::filesystem::path& inputRoot)
{
    namespace fs = std::filesystem;
    const auto root = fs::absolute(inputRoot).lexically_normal();
    // Keep the original path for opening the file and deriving its name.
    // It also breaks ties between lexically equivalent sort keys.
    std::vector<std::pair<std::string, std::string>> inputs;
    auto addFile = [&](const fs::path& path) {
        if (path.extension() == ".riv" && !fs::is_directory(path))
        {
            const auto key = fs::absolute(path).lexically_normal();
            inputs.emplace_back(key.generic_u8string(), path.u8string());
            validatePath(inputs.back().second);
        }
    };

    for (const auto& argument : paths)
    {
        validatePath(argument);
        const auto path = fs::u8path(argument);
        if (fs::is_directory(path))
        {
            for (const auto& entry : fs::directory_iterator(path))
            {
                addFile(entry.path());
            }
        }
        else
        {
            addFile(path);
        }
    }

    std::sort(inputs.begin(), inputs.end());
    // Derive manifest paths from the same keys without reordering the inputs.
    std::vector<RiveInput> files;
    files.reserve(inputs.size());
    for (auto& [key, path] : inputs)
    {
        const auto relative = fs::u8path(key).lexically_relative(root);
        if (relative.empty() || !relative.is_relative())
        {
            throw std::runtime_error(
                "Cannot express input relative to --input-root: " + path);
        }
        files.push_back({std::move(path), relative.generic_u8string()});
        validatePath(files.back().relativePath);
    }
    return files;
}

static std::string makeUnique(const std::string& base,
                       std::unordered_set<std::string>& usedNames)
{
    std::string uniqueName = base;
    int counter = 1;
    while (usedNames.find(uniqueName) != usedNames.end())
    {
        uniqueName = base + "U" + std::to_string(counter);
        counter++;
    }
    usedNames.insert(uniqueName);
    return uniqueName;
}

template <typename T = rive::Component>
void findAll(std::vector<T*>& results, rive::ArtboardInstance* artboard)
{
    for (auto object : artboard->objects())
    {
        if (object != nullptr && object->is<T>())
        {
            results.push_back(static_cast<T*>(object));
        }
    }
}

static std::vector<TextValueRunInfo> getTextValueRunsFromArtboard(
    rive::ArtboardInstance* artboard)
{
    std::vector<rive::TextValueRun*> textValueRuns;
    std::vector<TextValueRunInfo> textValueRunsInfo;

    findAll<rive::TextValueRun>(textValueRuns, artboard);

    for (auto textValueRun : textValueRuns)
    {
        if (textValueRun->name().empty())
        {
            continue;
        }

        TextValueRunInfo info;
        info.name = textValueRun->name();
        info.defaultValue = textValueRun->text();

        if (auto* style = textValueRun->style())
        {
            info.fontSize = style->fontSize();
            info.lineHeight = style->lineHeight();
            info.letterSpacing = style->letterSpacing();
            info.fontAssetId = std::to_string(style->fontAssetId());
        }

        // Text-level alignment comes from the parent Text component.
        if (auto* parent = textValueRun->parent())
        {
            if (parent->is<rive::Text>())
            {
                auto* text = parent->as<rive::Text>();
                info.align = textAlignToString(text->align());
                info.verticalAlign =
                    verticalTextAlignToString(text->verticalAlign());
                info.sizing = textSizingToString(text->sizing());
                info.overflow = textOverflowToString(text->overflow());
                info.wrap = textWrapToString(text->wrap());
            }
        }

        textValueRunsInfo.push_back(info);
    }
    return textValueRunsInfo;
}

static std::vector<NestedTextValueRunInfo>
getNestedTextValueRunPathsFromArtboard(
    rive::ArtboardInstance* artboard,
    const std::string& currentPath = "",
    std::vector<const rive::Artboard*> ancestors = {})
{
    std::vector<NestedTextValueRunInfo> nestedTextValueRunsInfo;
    // The legacy, named-only traversal must also tolerate unmounted hosts.
    if (!artboard || ancestors.size() > text_bindings::maxDepth ||
        std::find(ancestors.begin(), ancestors.end(),
                  artboard->artboardSource()) != ancestors.end())
    {
        return nestedTextValueRunsInfo;
    }
    ancestors.push_back(artboard->artboardSource());
    auto count = artboard->nestedArtboards().size();

    if (!currentPath.empty())
    {
        auto textRuns = getTextValueRunsFromArtboard(artboard);
        for (const auto& textRun : textRuns)
        {
            nestedTextValueRunsInfo.push_back(
                {textRun.name, currentPath});
        }
    }

    // Recursively process nested artboards
    for (int i = 0; i < count; i++)
    {
        auto nested = artboard->nestedArtboards()[i];
        auto nestedName = nested->name();
        if (!nestedName.empty())
        {
            // Only process nested artboards that have an exported name
            std::string newPath = currentPath.empty()
                                       ? nested->name()
                                       : currentPath + "/" + nested->name();

            auto nestedResults = getNestedTextValueRunPathsFromArtboard(
                nested->artboardInstance(),
                newPath,
                ancestors);
            nestedTextValueRunsInfo.insert(
                nestedTextValueRunsInfo.end(),
                nestedResults.begin(),
                nestedResults.end());
        }
    }

    return nestedTextValueRunsInfo;
}

static std::vector<AssetInfo> getAssetsFromFile(rive::File* file,
                                                AssetContentTracker& tracker)
{
    std::vector<AssetInfo> assetsInfo;
    std::unordered_set<std::string> usedAssetNames;

    auto assets = file->assets();
    for (auto asset : assets)
    {
        AssetInfo info;
        info.originalName = asset->name();
        info.name = makeUnique(info.originalName, usedAssetNames);
        info.index = assetsInfo.size(); // Original slot before sorting.
        info.type = assetType(*asset);
        info.assetId = std::to_string(asset->assetId());
        info.cdnUuid = asset->cdnUuidStr();
        info.cdnBaseUrl = asset->cdnBaseUrl();
        info.uniqueFilename = asset->uniqueFilename();
        info.content = tracker.take(asset.get());

        if (asset->coreType() == rive::ImageAsset::typeKey)
        {
            auto* image = static_cast<rive::ImageAsset*>(asset.get());
            info.width = image->width();
            info.height = image->height();
        }

        assetsInfo.push_back(std::move(info));
    }
    return assetsInfo;
}

static std::string dataTypeToString(rive::DataType type)
{
    switch (type)
    {
        case rive::DataType::none:
            return "none";
        case rive::DataType::string:
            return "string";
        case rive::DataType::number:
            return "number";
        case rive::DataType::boolean:
            return "boolean";
        case rive::DataType::color:
            return "color";
        case rive::DataType::list:
            return "list";
        case rive::DataType::enumType:
            return "enum";
        case rive::DataType::trigger:
            return "trigger";
        case rive::DataType::viewModel:
            return "viewModel";
        case rive::DataType::integer:
            return "integer";
        case rive::DataType::symbolListIndex:
            return "symbolListIndex";
        case rive::DataType::assetImage:
            return "assetImage";
        case rive::DataType::assetFont:
            return "assetFont";
        case rive::DataType::assetBlob:
            return "assetBlob";
        case rive::DataType::artboard:
            return "artboard";
        default:
            return "unknown";
    }
}

static std::optional<RiveFileData> processRiveFile(const RiveInput& input,
                                                   bool collectText,
                                                   bool exportAssets)
{
    const auto& riveFilePath = input.path;
    const auto path = std::filesystem::u8path(riveFilePath);
    const auto bytes = readBinaryFile(path);
    if (!bytes)
    {
        console::error("Unable to read Rive file: " + riveFilePath);
        return std::nullopt;
    }
    if (bytes->empty())
    {
        console::error("Rive file is empty: " + riveFilePath);
        return std::nullopt;
    }

    rive::ImportResult importResult = rive::ImportResult::malformed;
    auto tracker = rive::make_rcp<AssetContentTracker>(exportAssets);
    static rive::NoOpFactory gFactory;
    text_bindings::ImportWarnings warnings(collectText);
    auto riveFile = rive::File::import(
        {reinterpret_cast<const uint8_t*>(bytes->data()), bytes->size()},
        &gFactory,
        &importResult,
        tracker.get());
    const bool incomplete = warnings.finish();
    if (!riveFile)
    {
        switch (importResult)
        {
            case rive::ImportResult::unsupportedVersion:
                console::error(
                    "Unsupported Rive runtime version (generator supports up "
                    "to " +
                    std::to_string(rive::File::majorVersion) + "." +
                    std::to_string(rive::File::minorVersion) + "): " +
                    riveFilePath);
                break;
            case rive::ImportResult::malformed:
                console::error("Malformed Rive file: " + riveFilePath);
                break;
            default:
                console::error("Failed to parse Rive file: " + riveFilePath);
                break;
        }
        return std::nullopt;
    }

    RiveFileData fileData;
    if (collectText)
    {
        fileData.textBindings = text_bindings::extract(*riveFile, incomplete);
    }
    std::string fileNameWithoutExtension = path.stem().u8string();
    fileData.rivPath = input.relativePath;
    fileData.rivSha256 = sha256(*bytes);
    fileData.rivName = fileNameWithoutExtension;
    fileData.rivPascalCase = toPascalCase(fileNameWithoutExtension);
    fileData.rivCameCase = toCamelCase(fileNameWithoutExtension);
    fileData.riveSnakeCase = toSnakeCase(fileNameWithoutExtension);
    fileData.rivKebabCase = toKebabCase(fileNameWithoutExtension);
    fileData.assets = getAssetsFromFile(riveFile.get(), *tracker);

    // Process enums
    const auto& fileEnums = riveFile->enums();
    for (auto* dataEnum : fileEnums)
    {
        if (dataEnum)
        {
            EnumInfo enumInfo;
            enumInfo.name = dataEnum->enumName();
            const auto& values = dataEnum->values();
            for (const auto* value : values)
            {
                enumInfo.values.push_back({value->key(), value->value()});
            }
            fileData.enums.push_back(enumInfo);
        }
    }

    // Process view models
    for (size_t i = 0; i < riveFile->viewModelCount(); i++)
    {
        auto viewModel = riveFile->viewModelByIndex(i);
        if (viewModel)
        {
            ViewModelInfo viewModelInfo;
            viewModelInfo.name = viewModel->name();
            viewModelInfo.instanceNames = viewModel->instanceNames();
            std::sort(viewModelInfo.instanceNames.begin(),
                      viewModelInfo.instanceNames.end());
            // Resolve the view model definition for clean reference lookups
            // (nested view models / enums) and a default instance for reading
            // default property values via the runtime API.
            rive::ViewModel* vmDef = riveFile->viewModel(viewModel->name());
            auto defaultInstance = viewModel->createDefaultInstance();

            auto readDefault = [&](const std::string& name,
                                   const std::string& type,
                                   PropertyInfo& pi) {
                if (!defaultInstance)
                {
                    return;
                }
                if (type == "number")
                {
                    if (auto* v = defaultInstance->propertyNumber(name))
                    {
                        pi.defaultValue = formatNumber(v->value());
                        pi.hasDefaultValue = true;
                    }
                }
                else if (type == "string")
                {
                    if (auto* v = defaultInstance->propertyString(name))
                    {
                        pi.defaultValue = v->value();
                        pi.hasDefaultValue = true;
                    }
                }
                else if (type == "boolean")
                {
                    if (auto* v = defaultInstance->propertyBoolean(name))
                    {
                        pi.defaultValue = v->value() ? "true" : "false";
                        pi.hasDefaultValue = true;
                    }
                }
                else if (type == "color")
                {
                    if (auto* v = defaultInstance->propertyColor(name))
                    {
                        pi.defaultValue = std::to_string(v->value());
                        pi.hasDefaultValue = true;
                    }
                }
                else if (type == "enum")
                {
                    if (auto* v = defaultInstance->propertyEnum(name))
                    {
                        pi.defaultValue = v->value();
                        pi.hasDefaultValue = true;
                    }
                }
            };

            auto propertiesData = viewModel->properties();
            for (const auto& property : propertiesData)
            {
                PropertyInfo pi;
                pi.name = property.name;
                pi.type = dataTypeToString(property.type);

                if (property.type == rive::DataType::viewModel && vmDef)
                {
                    if (auto* prop = vmDef->property(property.name))
                    {
                        if (prop->is<rive::ViewModelPropertyViewModel>())
                        {
                            auto refId =
                                prop->as<rive::ViewModelPropertyViewModel>()
                                    ->viewModelReferenceId();
                            if (auto* refVm = riveFile->viewModel(refId))
                            {
                                pi.backingName = refVm->name();
                            }
                        }
                    }
                }
                else if (property.type == rive::DataType::enumType && vmDef)
                {
                    if (auto* prop = vmDef->property(property.name))
                    {
                        if (prop->is<rive::ViewModelPropertyEnum>())
                        {
                            if (auto* de =
                                    prop->as<rive::ViewModelPropertyEnum>()
                                        ->dataEnum())
                            {
                                pi.backingName = de->enumName();
                            }
                        }
                    }
                    readDefault(property.name, pi.type, pi);
                }
                else if (property.type == rive::DataType::list)
                {
                    // The item view-model type is not stored on the property
                    // definition; best-effort read it from the default
                    // instance's list items (empty by default => unknown).
                    if (defaultInstance)
                    {
                        if (auto* list =
                                defaultInstance->propertyList(property.name))
                        {
                            if (list->size() > 0)
                            {
                                if (auto item = list->instanceAt(0))
                                {
                                    pi.backingName = item->viewModelName();
                                }
                            }
                        }
                    }
                }
                else
                {
                    readDefault(property.name, pi.type, pi);
                }

                viewModelInfo.properties.push_back(pi);
            }
            fileData.viewmodels.push_back(viewModelInfo);
        }
    }

    std::unordered_set<std::string> usedArtboardNames;

    auto artboardCount = riveFile->artboardCount();
    for (int i = 0; i < artboardCount; i++)
    {
        auto artboard = riveFile->artboardAt(i);
        if (!artboard)
        {
            console::error("Cannot read artboard " + std::to_string(i) +
                           " in " + riveFilePath);
            return std::nullopt;
        }
        std::string artboardName = artboard->name();

        std::string artboardPascalCase = toPascalCase(artboardName);
        std::string artboardCameCase = toCamelCase(artboardName);
        std::string artboardSnakeCase = toSnakeCase(artboardName);
        std::string artboardKebabCase = toKebabCase(artboardName);

        // Ensure unique artboard variable names
        artboardCameCase =
            makeUnique(artboardCameCase, usedArtboardNames);

        std::vector<AnimationInfo> animations =
            getAnimationsFromArtboard(artboard.get());
        std::vector<StateMachineInfo> stateMachines =
            getStateMachinesFromArtboard(artboard.get());
        std::vector<TextValueRunInfo> textValueRuns =
            getTextValueRunsFromArtboard(artboard.get());
        std::vector<NestedTextValueRunInfo> nestedTextValueRuns =
            getNestedTextValueRunPathsFromArtboard(artboard.get());
        std::vector<EventInfo> events = getEventsFromArtboard(artboard.get());

        ArtboardData artboardData;
        artboardData.artboardName = artboardName;
        artboardData.artboardPascalCase = artboardPascalCase;
        artboardData.artboardCameCase = artboardCameCase;
        artboardData.artboardSnakeCase = artboardSnakeCase;
        artboardData.artboardKebabCase = artboardKebabCase;
        artboardData.animations = animations;
        artboardData.stateMachines = stateMachines;
        artboardData.textValueRuns = textValueRuns;
        artboardData.nestedTextValueRuns = nestedTextValueRuns;
        artboardData.events = events;
        artboardData.width = artboard->originalWidth();
        artboardData.height = artboard->originalHeight();
        artboardData.originX = artboard->originX();
        artboardData.originY = artboard->originY();
        artboardData.clip = artboard->clip();

        // Default state machine (defaultStateMachineId is an index into the
        // artboard's state machines; unset values fall outside the range).
        auto defaultSmId = artboard->defaultStateMachineId();
        if (defaultSmId < artboard->stateMachineCount())
        {
            if (auto sm = artboard->stateMachineAt(defaultSmId))
            {
                artboardData.hasDefaultStateMachine = true;
                artboardData.defaultStateMachineName = sm->name();
            }
        }

        // Bound (default) view model for this artboard, if any.
        if (auto* boundVm =
                riveFile->defaultArtboardViewModel(artboard.get()))
        {
            artboardData.hasBoundViewModel = true;
            artboardData.boundViewModelName = boundVm->name();
        }

        fileData.artboards.push_back(artboardData);
    }

    // Sort all collections alphabetically for deterministic output
    std::sort(fileData.assets.begin(), fileData.assets.end(),
              [](const AssetInfo& a, const AssetInfo& b) {
                  return a.name < b.name;
              });

    std::sort(fileData.enums.begin(), fileData.enums.end(),
              [](const EnumInfo& a, const EnumInfo& b) {
                  return a.name < b.name;
              });
    for (auto& enumInfo : fileData.enums)
    {
        std::sort(enumInfo.values.begin(), enumInfo.values.end(),
                  [](const EnumValueInfo& a, const EnumValueInfo& b) {
                      return a.key < b.key;
                  });
    }

    std::sort(fileData.viewmodels.begin(), fileData.viewmodels.end(),
              [](const ViewModelInfo& a, const ViewModelInfo& b) {
                  return a.name < b.name;
              });
    for (auto& vm : fileData.viewmodels)
    {
        std::sort(vm.properties.begin(), vm.properties.end(),
                  [](const PropertyInfo& a, const PropertyInfo& b) {
                      return a.name < b.name;
                  });
    }

    std::sort(fileData.artboards.begin(), fileData.artboards.end(),
              [](const ArtboardData& a, const ArtboardData& b) {
                  return a.artboardName < b.artboardName;
              });
    for (auto& artboard : fileData.artboards)
    {
        std::sort(artboard.animations.begin(), artboard.animations.end(),
                  [](const AnimationInfo& a, const AnimationInfo& b) {
                      return a.name < b.name;
                  });

        std::sort(artboard.stateMachines.begin(), artboard.stateMachines.end(),
                  [](const StateMachineInfo& a, const StateMachineInfo& b) {
                      return a.name < b.name;
                  });
        for (auto& sm : artboard.stateMachines)
        {
            std::sort(sm.inputs.begin(), sm.inputs.end(),
                      [](const InputInfo& a, const InputInfo& b) {
                          return a.name < b.name;
                      });
            std::stable_sort(sm.states.begin(), sm.states.end(),
                             [](const StateInfo& a, const StateInfo& b) {
                                 return a.name < b.name;
                             });
        }

        std::sort(artboard.textValueRuns.begin(), artboard.textValueRuns.end(),
                  [](const TextValueRunInfo& a, const TextValueRunInfo& b) {
                      return a.name < b.name;
                  });

        std::sort(artboard.nestedTextValueRuns.begin(),
                  artboard.nestedTextValueRuns.end(),
                  [](const NestedTextValueRunInfo& a,
                     const NestedTextValueRunInfo& b) {
                      return a.name < b.name;
                  });
    }

    return fileData;
}

static void addAssetData(kainjow::mustache::data& riveFileData,
                         const std::vector<AssetInfo>& assets)
{
    using kainjow::mustache::data;
    std::vector<data> all;
    all.reserve(assets.size());
    std::unordered_set<std::string> usedKeys;
    for (const auto& asset : assets)
    {
        data item;
        item["asset_name"] = asset.name;
        item["asset_original_name"] = asset.originalName;
        item["asset_name_sanitized"] = sanitizeString(asset.name);
        item["asset_original_name_sanitized"] =
            sanitizeString(asset.originalName);
        item["asset_index"] = std::to_string(asset.index);
        item["asset_camel_case"] =
            makeUnique(toCamelCase(asset.name), usedKeys);
        item["asset_pascal_case"] = toPascalCase(asset.name);
        item["asset_snake_case"] = toSnakeCase(asset.name);
        item["asset_kebab_case"] = toKebabCase(asset.name);
        item["asset_type"] = asset.type;
        item["asset_id"] = asset.assetId;
        item["asset_cdn_uuid"] = asset.cdnUuid;
        item["asset_cdn_base_url"] = asset.cdnBaseUrl;
        item["asset_unique_filename"] = asset.uniqueFilename;
        item["asset_unique_filename_sanitized"] =
            sanitizeString(asset.uniqueFilename);
        item["asset_is_embedded"] = asset.content.size != 0;
        item["asset_storage"] = asset.content.storage;
        item["asset_externalizable"] =
            asset.type == "image" || asset.type == "font" ||
            asset.type == "audio" || asset.type == "blob";
        if (asset.content.size)
        {
            item["asset_size"] = std::to_string(asset.content.size);
            item["asset_format"] = asset.content.format;
        }
        if (!asset.exportedPath.empty())
        {
            item["asset_exported_path"] = asset.exportedPath;
        }
        item["asset_width"] = formatNumber(asset.width);
        item["asset_height"] = formatNumber(asset.height);
        item["last"] = false;
        all.push_back(std::move(item));
    }

    // Expose each list directly and let templates render all four in one loop.
    std::vector<data> groups;
    auto addGroup = [&](const std::string& key,
                        const char* type,
                        bool externalOnly) {
        std::vector<data> items;
        for (size_t i = 0; i < assets.size(); ++i)
        {
            const auto& asset = assets[i];
            if (asset.type == type &&
                (!externalOnly || asset.content.storage == "reference"))
            {
                items.push_back(all[i]);
            }
        }
        if (!items.empty())
        {
            items.back()["last"] = true;
        }
        riveFileData[key] = items;
        data group;
        group["asset_group_name"] = toCamelCase(key);
        group["group_assets"] = items;
        group["last"] = false;
        groups.push_back(std::move(group));
    };
    addGroup("font_assets", "font", false);
    addGroup("image_assets", "image", false);
    addGroup("external_font_assets", "font", true);
    addGroup("external_image_assets", "image", true);
    groups.back()["last"] = true;
    riveFileData["typed_asset_groups"] = groups;

    if (!all.empty())
    {
        all.back()["last"] = true;
    }
    riveFileData["assets"] = all;
}

static std::filesystem::file_status outputStatus(
    const std::filesystem::path& path)
{
    const auto status = std::filesystem::symlink_status(path);
    if (std::filesystem::exists(status) &&
        !std::filesystem::is_regular_file(status))
    {
        throw std::runtime_error("Expected a regular output file: " +
                                 path.u8string());
    }
    return status;
}

static int checkOutput(const std::string& path, const std::string& rendered)
{
    const auto output = std::filesystem::u8path(path);
    outputStatus(output);
    const auto existing = readBinaryFile(output);
    if (!existing)
    {
        console::error("Output is missing or unreadable: " + path);
        return 1;
    }
    if (*existing != rendered)
    {
        console::error("Output is out of date: " + path +
                       " (run without --check to regenerate)");
        return 1;
    }
    console::success("Output is up to date: " + path);
    return 0;
}

static std::filesystem::path stageOutput(const std::filesystem::path& path,
                                         const std::string& result)
{
    const auto directory = path.parent_path();

#ifdef _WIN32
    outputStatus(path);
    // _wmktemp_s has only 26 suffixes per thread and prefix. A batch
    // keeps every staged file until commit, so give each its own prefix.
    static thread_local uint64_t sequence = 0;
    const auto pattern = L".rive-" + std::to_wstring(++sequence) + L".XXXXXX";
    auto temp = (directory / pattern).wstring();
    int fd = -1;
    auto creation = _wmktemp_s(temp.data(), temp.size() + 1);
    if (!creation)
    {
        creation = _wsopen_s(&fd,
                             temp.c_str(),
                             _O_CREAT | _O_EXCL | _O_WRONLY | _O_BINARY |
                                 _O_NOINHERIT,
                             _SH_DENYRW,
                             _S_IREAD | _S_IWRITE);
    }
    if (creation)
    {
        throw std::system_error(
            creation, std::generic_category(), path.u8string());
    }
#else
    // Keep existing access bits, or use the normal creation mode for new files.
    const auto status = outputStatus(path);
    mode_t mode;
    if (std::filesystem::exists(status))
    {
        mode = static_cast<mode_t>(status.permissions()) & 0777;
    }
    else
    {
        const mode_t mask = umask(0777);
        umask(mask);
        mode = 0666 & ~mask;
    }

    // Turn the file size limit into a write error so we can remove the temp.
    std::signal(SIGXFSZ, SIG_IGN);
    auto temp = (directory / ".rive-code-generator.XXXXXX").string();
    const int fd = mkstemp(temp.data());
    if (fd < 0)
    {
        throw std::system_error(errno, std::generic_category(), temp);
    }
#endif

    int error = 0;
    size_t offset = 0;
    while (offset < result.size())
    {
#ifdef _WIN32
        const auto chunk = std::min<size_t>(result.size() - offset, INT_MAX);
        const auto count =
            _write(fd, result.data() + offset, static_cast<unsigned>(chunk));
#else
        const auto count =
            write(fd, result.data() + offset, result.size() - offset);
#endif
        if (count < 0 && errno == EINTR)
        {
            continue;
        }
        if (count <= 0)
        {
            error = count < 0 ? errno : EIO;
            break;
        }
        offset += count;
    }
#ifdef _WIN32
    if (!error && _commit(fd) != 0)
    {
        error = errno;
    }
    const int closeResult = _close(fd);
#else
    if (!error && (fchmod(fd, mode) != 0 || fsync(fd) != 0))
    {
        error = errno;
    }
    const int closeResult = close(fd);
#endif
    if (closeResult != 0 && !error)
    {
        error = errno;
    }
    if (error)
    {
        std::error_code ignored;
        std::filesystem::remove(temp, ignored);
        throw std::system_error(error,
                                std::generic_category(),
                                path.u8string());
    }
    return temp;
}

// Stage every file alongside its destination. Publish assets exclusively,
// then atomically replace the rendered output as the final commit step.
class OutputBatch
{
    using Path = std::filesystem::path;
    struct Pending
    {
        Path path;
        Path temp;
        bool published = false;
    };

    std::vector<Pending> assets;
    std::vector<Path> directories;
    Path rendered;
    bool committed = false;

    void ensureDirectory(const Path& path, bool allowSymlink)
    {
        namespace fs = std::filesystem;
        auto status =
            allowSymlink ? fs::status(path) : fs::symlink_status(path);
        if (!fs::exists(status) && path != path.root_path())
        {
            ensureDirectory(path.parent_path(), true);
            if (fs::create_directory(path))
            {
                directories.push_back(path);
                return;
            }
            status = fs::symlink_status(path);
        }
        if (!fs::is_directory(status))
        {
            throw std::runtime_error("Expected a directory: " +
                                     path.u8string());
        }
    }

public:
    void stageAssets(Path root, const std::vector<RiveFileData>& files)
    {
        namespace fs = std::filesystem;
        // A trailing slash or dot would dereference a symlink before lstat.
        while (root != root.root_path() &&
               (root.filename().empty() || root.filename() == "."))
        {
            root = root.parent_path();
        }
        ensureDirectory(root, false);
        for (const auto& file : files)
        {
            for (const auto& asset : file.assets)
            {
                if (asset.exportedPath.empty())
                {
                    continue;
                }
                const auto path = root / fs::u8path(asset.exportedPath);
                ensureDirectory(path.parent_path(), false);
                if (fs::exists(fs::symlink_status(path)))
                {
                    throw std::runtime_error("Asset already exists: " +
                                             path.u8string());
                }
                assets.push_back({path, {}});
                assets.back().temp = stageOutput(path, asset.content.bytes);
            }
        }
    }

    void commit(const Path& output, const std::string& result)
    {
        namespace fs = std::filesystem;
        ensureDirectory(output.parent_path(), true);
        const bool replacing = fs::exists(outputStatus(output));
        rendered = stageOutput(output, result);
        for (auto& asset : assets)
        {
            // Hard-link creation fails if the name is already taken, including
            // aliases on a case-insensitive filesystem and concurrent exports.
            fs::create_hard_link(asset.temp, asset.path);
            asset.published = true;
        }
        if (!assets.empty() && !replacing &&
            fs::exists(fs::symlink_status(output)))
        {
            throw std::runtime_error("Output path collision: " +
                                     output.u8string());
        }
        fs::rename(rendered, output);
        committed = true;
    }

    ~OutputBatch()
    {
        namespace fs = std::filesystem;
        std::error_code ignored;
        if (!committed && !rendered.empty())
        {
            fs::remove(rendered, ignored);
        }
        for (const auto& asset : assets)
        {
            if (!committed && asset.published)
            {
                fs::remove(asset.path, ignored);
            }
            if (!asset.temp.empty())
            {
                fs::remove(asset.temp, ignored);
            }
        }
        if (!committed)
        {
            for (auto it = directories.rbegin(); it != directories.rend(); ++it)
            {
                fs::remove(*it, ignored); // Only removes empty directories.
            }
        }
    }
};

int main(int argc, char* argv[])
try
{
    CLI::App app{"Rive Code Generator"};

    std::vector<std::string> inputPaths;
    std::string inputRoot = ".";
    std::string outputFilePath;
    std::string templatePath;
    std::string exportRoot;
    bool check = false;
    Language language = Language::Dart; // Default to Dart

    app.add_option("-i, --input",
                   inputPaths,
                   "Path to Rive file or directory containing Rive files")
        ->required()
        ->check(CLI::ExistingFile | CLI::ExistingDirectory);

    app.add_option("--input-root",
                   inputRoot,
                   "Base for relative input paths (default: current directory)")
        ->check(CLI::ExistingDirectory);

    app.add_option("-o, --output", outputFilePath, "Output file path")
        ->required();

    auto* exportOption = app.add_option(
        "--export-assets",
        exportRoot,
        "Export embedded asset bytes into a directory (no overwrites)");

    app.add_flag("--check",
                 check,
                 "Check that the output is up to date without writing files");

    app.add_option("-t,--template", templatePath, "Custom template file path");

    app.add_option("-l, --language",
                   language,
                   "Programming language for code generation")
        ->transform(CLI::CheckedTransformer(
            std::map<std::string, Language>{{"dart", Language::Dart},
                                            {"js", Language::JavaScript}},
            CLI::ignore_case));

    argv = app.ensure_utf8(argv);
    CLI11_PARSE(app, argc, argv)

    const bool exportAssets = exportOption->count() != 0;
    if (check && exportAssets)
    {
        console::error("--check cannot be combined with --export-assets");
        return 1;
    }
    if (exportAssets && exportRoot.empty())
    {
        console::error("--export-assets requires a directory");
        return 1;
    }
    validatePath(exportRoot);
    validatePath(inputRoot);
    validatePath(outputFilePath);
    validatePath(templatePath);

    console::header("Rive Code Generator");
    console::Timer timer;
    console::Stats stats;

    std::string templateStr;
    if (!templatePath.empty())
    {
        auto customTemplate =
            readBinaryFile(std::filesystem::u8path(templatePath));
        if (!customTemplate)
        {
            console::error("Unable to open template file: " + templatePath);
            return 1;
        }
        templateStr = std::move(*customTemplate);
        console::success("Template loaded (custom: " + templatePath + ")");
    }
    else
    {
        if (language == Language::Dart)
        {
            templateStr = default_templates::DEFAULT_DART_TEMPLATE;
            console::success("Template loaded (default dart)");
        }
        else if (language == Language::JavaScript)
        {
            console::error("JavaScript code generation is not yet supported");
            return 1;
        }
    }

    const auto riveFiles =
        findRiveFiles(inputPaths, std::filesystem::u8path(inputRoot));

    if (riveFiles.empty())
    {
        console::error("No .riv files found in the specified path");
        return 1;
    }

    console::success("Found " + console::pluralize((int)riveFiles.size(), "file"));
    console::blank();
    std::cout << "  Processing files..." << std::endl;

    std::vector<RiveFileData> riveFileDataList;
    const bool collectText =
        templateStr.find("text_bindings_") != std::string::npos;
    for (const auto& input : riveFiles)
    {
        // Print the file name BEFORE parsing so any warnings emitted by the
        // runtime importer (e.g. duplicate asset content, written to stderr)
        // are clearly attributed to the file currently being processed.
        const auto p = std::filesystem::u8path(input.path);
        console::step(p.filename().u8string());

        auto result = processRiveFile(input, collectText, exportAssets);
        if (result)
        {
            riveFileDataList.push_back(std::move(*result));

            const auto& fd = riveFileDataList.back();

            int numArtboards = (int)fd.artboards.size();
            int numAnimations = 0;
            int numStateMachines = 0;
            for (const auto& ab : fd.artboards)
            {
                numAnimations += (int)ab.animations.size();
                numStateMachines += (int)ab.stateMachines.size();
            }
            console::detail(console::pluralize(numArtboards, "artboard") +
                            ", " +
                            console::pluralize(numAnimations, "animation") +
                            ", " +
                            console::pluralize(numStateMachines, "state machine"));

            int numAssets = (int)fd.assets.size();
            if (numAssets > 0)
            {
                int images = 0, fonts = 0, audio = 0, other = 0;
                for (const auto& a : fd.assets)
                {
                    if (a.type == "image") images++;
                    else if (a.type == "font") fonts++;
                    else if (a.type == "audio") audio++;
                    else
                        other++;
                }
                console::detail(
                    console::pluralize(numAssets, "asset") + " (" +
                    console::assetBreakdown(images, fonts, audio, other) + ")");
            }

            stats.files++;
            stats.artboards += numArtboards;
            stats.animations += numAnimations;
            stats.stateMachines += numStateMachines;
            stats.assets += numAssets;
            stats.enums += (int)fd.enums.size();
            stats.viewModels += (int)fd.viewmodels.size();
        }
        else
        {
            stats.errors++;
        }
    }

    if (stats.errors > 0)
    {
        console::error(console::pluralize(stats.errors, "file") +
                       " failed to process");
        return 1;
    }

    // Mustache template rendering
    kainjow::mustache::data templateData;
    std::vector<kainjow::mustache::data> riveFileList;
    std::unordered_set<std::string> usedMetaKeys;
    std::unordered_set<std::string> usedTsStems;
    std::unordered_set<std::string> usedTsNamespaces;
    bool hasFileCollisions = false;

    for (size_t fileIndex = 0; fileIndex < riveFileDataList.size();
         fileIndex++)
    {
        auto& fileData = riveFileDataList[fileIndex];
        kainjow::mustache::data riveFileData;
        riveFileData["riv_path"] = fileData.rivPath;
        riveFileData["riv_path_json"] = sanitizeString(fileData.rivPath);
        riveFileData["riv_sha256"] = fileData.rivSha256;
        riveFileData["riv_name"] = fileData.rivName;
        riveFileData["riv_pascal_case"] = fileData.rivPascalCase;
        riveFileData["riv_camel_case"] = fileData.rivCameCase;
        riveFileData["riv_snake_case"] = fileData.riveSnakeCase;
        riveFileData["riv_kebab_case"] = fileData.rivKebabCase;

        // Distinct filenames can share a camelCase key or PascalCase name.
        // Allocate each independently in the same sorted input order.
        const auto metaKey = makeUnique(fileData.rivCameCase, usedMetaKeys);
        const auto tsStem = makeUnique(fileData.rivName, usedTsStems);
        const auto tsNamespace =
            makeUnique(fileData.rivPascalCase, usedTsNamespaces);
        riveFileData["riv_meta_key"] = metaKey;
        riveFileData["riv_ts_file_key"] = tsStem + ".riv";
        riveFileData["riv_ts_namespace"] = tsNamespace + "RiveFile";
        hasFileCollisions |= metaKey != fileData.rivCameCase ||
                             tsStem != fileData.rivName ||
                             tsNamespace != fileData.rivPascalCase;

        if (collectText)
        {
            const auto& text = fileData.textBindings;
            riveFileData["text_bindings_json"] =
                text_bindings::bindingsJson(text);
            riveFileData["text_bindings_diagnostics_json"] =
                text_bindings::diagnosticsJson(text);
            riveFileData.set("text_bindings_complete", text.complete());
        }
        riveFileData["last"] = (fileIndex == riveFileDataList.size() - 1);

        // TypeScript declares enums and view models in the same namespace.
        // Reserve the model names before assigning enum type identifiers.
        std::unordered_set<std::string> usedTypeNames;
        std::unordered_map<std::string, std::string> enumTypeNames;
        for (const auto& model : fileData.viewmodels)
        {
            usedTypeNames.insert(toPascalCase(model.name));
        }

        // Add enums to template data
        std::vector<kainjow::mustache::data> enums;
        for (size_t enumIndex = 0; enumIndex < fileData.enums.size();
             enumIndex++)
        {
            const auto& enumInfo = fileData.enums[enumIndex];
            kainjow::mustache::data enumData;
            const auto pascalName = toPascalCase(enumInfo.name);
            const auto typeName = makeUnique(pascalName, usedTypeNames);
            enumTypeNames.emplace(enumInfo.name, typeName);
            enumData["enum_type_name"] = typeName;
            enumData["enum_name"] = enumInfo.name;
            enumData["enum_camel_case"] = toCamelCase(enumInfo.name);
            enumData["enum_pascal_case"] = pascalName;
            enumData["enum_snake_case"] = toSnakeCase(enumInfo.name);
            enumData["enum_kebab_case"] = toKebabCase(enumInfo.name);
            enumData["last"] = (enumIndex == fileData.enums.size() - 1);

            std::vector<kainjow::mustache::data> enumValues;
            for (size_t valueIndex = 0; valueIndex < enumInfo.values.size();
                 valueIndex++)
            {
                const auto& value = enumInfo.values[valueIndex];
                kainjow::mustache::data valueData;
                valueData["enum_value_key"] = value.key;
                valueData["enum_value_value"] = value.value;
                valueData["enum_value_camel_case"] = toCamelCase(value.key);
                valueData["enum_value_pascal_case"] = toPascalCase(value.key);
                valueData["enum_value_snake_case"] = toSnakeCase(value.key);
                valueData["enum_value_kebab_case"] = toKebabCase(value.key);
                valueData["last"] =
                    (valueIndex == enumInfo.values.size() - 1);
                enumValues.push_back(valueData);
            }
            enumData["enum_values"] = enumValues;
            enums.push_back(enumData);
        }
        riveFileData["enums"] = enums;

        // Add view models to template data
        std::vector<kainjow::mustache::data> viewmodels;
        for (size_t vmIndex = 0; vmIndex < fileData.viewmodels.size();
             vmIndex++)
        {
            const auto& viewModel = fileData.viewmodels[vmIndex];
            kainjow::mustache::data viewmodelData;
            viewmodelData["view_model_name"] = viewModel.name;
            viewmodelData["view_model_camel_case"] =
                toCamelCase(viewModel.name);
            viewmodelData["view_model_pascal_case"] =
                toPascalCase(viewModel.name);
            viewmodelData["view_model_snake_case"] =
                toSnakeCase(viewModel.name);
            viewmodelData["view_model_kebab_case"] =
                toKebabCase(viewModel.name);
            viewmodelData["last"] =
                (vmIndex == fileData.viewmodels.size() - 1);

            std::vector<kainjow::mustache::data> instanceNames;
            for (size_t instIndex = 0;
                 instIndex < viewModel.instanceNames.size();
                 instIndex++)
            {
                const auto& instName = viewModel.instanceNames[instIndex];
                kainjow::mustache::data instData;
                instData["instance_name"] = instName;
                instData["instance_camel_case"] = toCamelCase(instName);
                instData["instance_pascal_case"] = toPascalCase(instName);
                instData["last"] =
                    (instIndex == viewModel.instanceNames.size() - 1);
                instanceNames.push_back(instData);
            }
            viewmodelData["instance_names"] = instanceNames;

            std::vector<kainjow::mustache::data> properties;
            for (size_t propIndex = 0;
                 propIndex < viewModel.properties.size();
                 propIndex++)
            {
                const auto& property = viewModel.properties[propIndex];
                kainjow::mustache::data propertyData;
                propertyData["property_name"] = property.name;
                propertyData["property_camel_case"] =
                    toCamelCase(property.name);
                propertyData["property_pascal_case"] =
                    toPascalCase(property.name);
                propertyData["property_snake_case"] =
                    toSnakeCase(property.name);
                propertyData["property_kebab_case"] =
                    toKebabCase(property.name);
                propertyData["property_default_value"] = property.defaultValue;
                propertyData.set("has_default_value", property.hasDefaultValue);

                // Add property type information for the viewmodel template
                kainjow::mustache::data propertyTypeData;
                propertyTypeData.set("type_name", property.type);
                propertyTypeData.set("is_view_model",
                                       property.type == "viewModel");
                propertyTypeData.set("is_enum", property.type == "enum");
                propertyTypeData.set("is_string", property.type == "string");
                propertyTypeData.set("is_number", property.type == "number");
                propertyTypeData.set("is_integer",
                                       property.type == "integer");
                propertyTypeData.set("is_boolean",
                                       property.type == "boolean");
                propertyTypeData.set("is_color", property.type == "color");
                propertyTypeData.set("is_list", property.type == "list");
                propertyTypeData.set("is_symbol_list_index",
                                       property.type == "symbolListIndex");
                propertyTypeData.set("is_asset_image",
                                       property.type == "assetImage");
                propertyTypeData.set("is_asset_font",
                                     property.type == "assetFont");
                propertyTypeData.set("is_untyped",
                                     property.type == "assetBlob" ||
                                         property.type == "artboard" ||
                                         property.type == "none" ||
                                         property.type == "unknown");
                propertyTypeData.set("is_trigger",
                                       property.type == "trigger");
                propertyTypeData.set("backing_name", property.backingName);
                propertyTypeData.set("has_backing_name",
                                     !property.backingName.empty());
                if (property.type == "enum" && !property.backingName.empty())
                {
                    const auto type = enumTypeNames.find(property.backingName);
                    if (type != enumTypeNames.end())
                    {
                        propertyTypeData.set("enum_type_name", type->second);
                    }
                }
                propertyTypeData.set("backing_camel_case",
                                       toCamelCase(property.backingName));
                propertyTypeData.set("backing_pascal_case",
                                       toPascalCase(property.backingName));
                propertyTypeData.set("backing_snake_case",
                                       toSnakeCase(property.backingName));
                propertyTypeData.set("backing_kebab_case",
                                       toKebabCase(property.backingName));
                propertyData.set("property_type", propertyTypeData);

                propertyData["last"] =
                    (propIndex == viewModel.properties.size() - 1);
                properties.push_back(propertyData);
            }
            viewmodelData["properties"] = properties;
            viewmodels.push_back(viewmodelData);
        }
        riveFileData["view_models"] = viewmodels;

        for (auto& asset : fileData.assets)
        {
            if (!asset.content.bytes.empty())
            {
                asset.exportedPath = assetExportPath(metaKey,
                                                     asset.index,
                                                     asset.uniqueFilename,
                                                     asset.content.format);
            }
        }
        addAssetData(riveFileData, fileData.assets);

        std::vector<kainjow::mustache::data> artboardList;
        for (size_t artboardIndex = 0;
             artboardIndex < fileData.artboards.size();
             artboardIndex++)
        {
            const auto& artboard = fileData.artboards[artboardIndex];
            kainjow::mustache::data artboardData;
            artboardData["artboard_name"] = artboard.artboardName;
            artboardData["artboard_pascal_case"] =
                artboard.artboardPascalCase;
            artboardData["artboard_camel_case"] = artboard.artboardCameCase;
            artboardData["artboard_snake_case"] = artboard.artboardSnakeCase;
            artboardData["artboard_kebab_case"] = artboard.artboardKebabCase;
            artboardData["artboard_width"] = formatNumber(artboard.width);
            artboardData["artboard_height"] = formatNumber(artboard.height);
            artboardData["artboard_origin_x"] = formatNumber(artboard.originX);
            artboardData["artboard_origin_y"] = formatNumber(artboard.originY);
            artboardData.set("artboard_clip", artboard.clip);

            artboardData.set("has_default_state_machine",
                             artboard.hasDefaultStateMachine);
            artboardData["default_state_machine_name"] =
                artboard.defaultStateMachineName;
            artboardData["default_state_machine_camel_case"] =
                toCamelCase(artboard.defaultStateMachineName);
            artboardData["default_state_machine_pascal_case"] =
                toPascalCase(artboard.defaultStateMachineName);

            artboardData.set("has_bound_view_model",
                             artboard.hasBoundViewModel);
            artboardData["bound_view_model_name"] =
                artboard.boundViewModelName;
            artboardData["bound_view_model_camel_case"] =
                toCamelCase(artboard.boundViewModelName);
            artboardData["bound_view_model_pascal_case"] =
                toPascalCase(artboard.boundViewModelName);

            artboardData["last"] =
                (artboardIndex == fileData.artboards.size() - 1);

            std::unordered_set<std::string> usedAnimationNames;
            std::vector<kainjow::mustache::data> animations;
            for (size_t animIndex = 0; animIndex < artboard.animations.size();
                 animIndex++)
            {
                const auto& animation = artboard.animations[animIndex];
                kainjow::mustache::data animData;
                auto uniqueName = makeUnique(animation.name, usedAnimationNames);
                animData["animation_name"] = animation.name;
                animData["animation_camel_case"] = toCamelCase(uniqueName);
                animData["animation_pascal_case"] = toPascalCase(uniqueName);
                animData["animation_snake_case"] = toSnakeCase(uniqueName);
                animData["animation_kebab_case"] = toKebabCase(uniqueName);
                animData["animation_fps"] = std::to_string(animation.fps);
                animData["animation_duration_seconds"] =
                    formatNumber(animation.durationSeconds);
                animData["animation_loop"] = animation.loop;
                animData["animation_speed"] = formatNumber(animation.speed);
                animData["last"] =
                    (animIndex == artboard.animations.size() - 1);
                animations.push_back(animData);
            }
            artboardData["animations"] = animations;

            std::unordered_set<std::string> usedStateMachineNames;
            std::vector<kainjow::mustache::data> stateMachines;
            for (size_t smIndex = 0; smIndex < artboard.stateMachines.size();
                 smIndex++)
            {
                const auto& stateMachine = artboard.stateMachines[smIndex];
                kainjow::mustache::data stateMachineData;
                auto uniqueName =
                    makeUnique(stateMachine.name, usedStateMachineNames);
                stateMachineData["state_machine_name"] = stateMachine.name;
                stateMachineData["state_machine_camel_case"] =
                    toCamelCase(uniqueName);
                stateMachineData["state_machine_pascal_case"] =
                    toPascalCase(uniqueName);
                stateMachineData["state_machine_snake_case"] =
                    toSnakeCase(uniqueName);
                stateMachineData["state_machine_kebab_case"] =
                    toKebabCase(uniqueName);
                stateMachineData["last"] =
                    (smIndex == artboard.stateMachines.size() - 1);

                std::unordered_set<std::string> usedInputNames;
                std::vector<kainjow::mustache::data> inputs;
                for (size_t inputIndex = 0;
                     inputIndex < stateMachine.inputs.size();
                     inputIndex++)
                {
                    const auto& input = stateMachine.inputs[inputIndex];
                    kainjow::mustache::data inputData;
                    auto uniqueInputName =
                        makeUnique(input.name, usedInputNames);
                    inputData["input_name"] = input.name;
                    inputData["input_camel_case"] = toCamelCase(uniqueInputName);
                    inputData["input_pascal_case"] =
                        toPascalCase(uniqueInputName);
                    inputData["input_snake_case"] =
                        toSnakeCase(uniqueInputName);
                    inputData["input_kebab_case"] =
                        toKebabCase(uniqueInputName);
                    inputData["input_type"] = input.type;
                    inputData["input_default_value"] = input.defaultValue;
                    inputData["last"] =
                        (inputIndex == stateMachine.inputs.size() - 1);
                    inputs.push_back(inputData);
                }
                stateMachineData["inputs"] = inputs;

                std::unordered_set<std::string> usedStateNames;
                std::vector<kainjow::mustache::data> states;
                for (size_t stateIndex = 0;
                     stateIndex < stateMachine.states.size();
                     stateIndex++)
                {
                    const auto& state = stateMachine.states[stateIndex];
                    kainjow::mustache::data stateData;
                    auto uniqueStateName =
                        makeUnique(toCamelCase(state.name), usedStateNames);
                    stateData["state_name"] = state.name;
                    stateData["state_camel_case"] = uniqueStateName;
                    stateData["state_pascal_case"] = toPascalCase(state.name);
                    stateData["state_type"] = state.type;

                    std::vector<kainjow::mustache::data> transitions;
                    for (size_t trIndex = 0;
                         trIndex < state.transitions.size();
                         trIndex++)
                    {
                        kainjow::mustache::data trData;
                        trData["transition_to"] = state.transitions[trIndex];
                        trData["last"] =
                            (trIndex == state.transitions.size() - 1);
                        transitions.push_back(trData);
                    }
                    stateData["transitions"] = transitions;
                    stateData["last"] =
                        (stateIndex == stateMachine.states.size() - 1);
                    states.push_back(stateData);
                }
                stateMachineData["states"] = states;

                stateMachines.push_back(stateMachineData);
            }
            artboardData["state_machines"] = stateMachines;

            std::unordered_set<std::string> usedTextValueRunNames;
            std::unordered_set<std::string> usedTextValueRunKeys;
            std::vector<kainjow::mustache::data> textValueRuns;
            for (size_t tvrIndex = 0;
                 tvrIndex < artboard.textValueRuns.size();
                 tvrIndex++)
            {
                const auto& tvr = artboard.textValueRuns[tvrIndex];
                kainjow::mustache::data tvrData;
                auto uniqueName = makeUnique(tvr.name, usedTextValueRunNames);
                tvrData["text_value_run_name"] = tvr.name;
                tvrData["text_value_run_camel_case"] =
                    makeUnique(toCamelCase(uniqueName), usedTextValueRunKeys);
                tvrData["text_value_run_pascal_case"] =
                    toPascalCase(uniqueName);
                tvrData["text_value_run_snake_case"] =
                    toSnakeCase(uniqueName);
                tvrData["text_value_run_kebab_case"] =
                    toKebabCase(uniqueName);
                tvrData["text_value_run_default"] = tvr.defaultValue;
                tvrData["text_value_run_default_sanitized"] =
                    sanitizeString(tvr.defaultValue);
                tvrData["text_value_run_font_size"] =
                    formatNumber(tvr.fontSize);
                tvrData["text_value_run_line_height"] =
                    formatNumber(tvr.lineHeight);
                tvrData["text_value_run_letter_spacing"] =
                    formatNumber(tvr.letterSpacing);
                tvrData["text_value_run_font_asset_id"] = tvr.fontAssetId;
                tvrData["text_value_run_align"] = tvr.align;
                tvrData["text_value_run_vertical_align"] = tvr.verticalAlign;
                tvrData["text_value_run_sizing"] = tvr.sizing;
                tvrData["text_value_run_overflow"] = tvr.overflow;
                tvrData["text_value_run_wrap"] = tvr.wrap;
                tvrData["last"] =
                    (tvrIndex == artboard.textValueRuns.size() - 1);
                textValueRuns.push_back(tvrData);
            }
            artboardData["text_value_runs"] = textValueRuns;

            std::vector<kainjow::mustache::data> nestedTextValueRuns;
            for (size_t ntvrIndex = 0;
                 ntvrIndex < artboard.nestedTextValueRuns.size();
                 ntvrIndex++)
            {
                const auto& ntvr = artboard.nestedTextValueRuns[ntvrIndex];
                kainjow::mustache::data ntvrData;
                ntvrData["nested_text_value_run_name"] = ntvr.name;
                ntvrData["nested_text_value_run_path"] = ntvr.path;
                ntvrData["last"] =
                    (ntvrIndex == artboard.nestedTextValueRuns.size() - 1);
                nestedTextValueRuns.push_back(ntvrData);
            }

            artboardData["nested_text_value_runs"] = nestedTextValueRuns;

            std::unordered_set<std::string> usedEventNames;
            std::vector<kainjow::mustache::data> eventList;
            for (size_t eventIndex = 0; eventIndex < artboard.events.size();
                 eventIndex++)
            {
                const auto& event = artboard.events[eventIndex];
                kainjow::mustache::data eventData;
                auto uniqueName = makeUnique(event.name, usedEventNames);
                eventData["event_name"] = event.name;
                eventData["event_camel_case"] = toCamelCase(uniqueName);
                eventData["event_pascal_case"] = toPascalCase(uniqueName);
                eventData["event_snake_case"] = toSnakeCase(uniqueName);
                eventData["event_kebab_case"] = toKebabCase(uniqueName);
                eventData["event_type"] = event.type;
                eventData.set("is_general", event.type == "general");
                eventData.set("is_open_url", event.type == "openUrl");
                eventData.set("is_audio", event.type == "audio");
                eventData["event_url"] = event.url;
                eventData["event_target"] = event.target;
                eventData["event_asset_id"] = event.assetId;

                std::unordered_set<std::string> usedEventPropNames;
                std::vector<kainjow::mustache::data> eventProps;
                for (size_t propIndex = 0;
                     propIndex < event.properties.size();
                     propIndex++)
                {
                    const auto& prop = event.properties[propIndex];
                    kainjow::mustache::data propData;
                    auto uniquePropName =
                        makeUnique(prop.name, usedEventPropNames);
                    propData["property_name"] = prop.name;
                    propData["property_camel_case"] =
                        toCamelCase(uniquePropName);
                    propData["property_pascal_case"] =
                        toPascalCase(uniquePropName);
                    propData["property_snake_case"] =
                        toSnakeCase(uniquePropName);
                    propData["property_kebab_case"] =
                        toKebabCase(uniquePropName);
                    propData["property_type"] = prop.type;
                    propData["property_default_value"] = prop.defaultValue;
                    propData.set("is_number", prop.type == "number");
                    propData.set("is_boolean", prop.type == "boolean");
                    propData.set("is_string", prop.type == "string");
                    propData.set("is_color", prop.type == "color");
                    propData.set("is_enum", prop.type == "enum");
                    propData.set("is_trigger", prop.type == "trigger");
                    propData["last"] =
                        (propIndex == event.properties.size() - 1);
                    eventProps.push_back(propData);
                }
                eventData["properties"] = eventProps;
                eventData["last"] =
                    (eventIndex == artboard.events.size() - 1);
                eventList.push_back(eventData);
            }
            artboardData["events"] = eventList;

            artboardList.push_back(artboardData);
        }

        riveFileData["artboards"] = artboardList;
        riveFileList.push_back(riveFileData);
    }

    templateData["generated_file_name"] = generatedFileName;
    templateData["schema_version"] = "1";
    templateData["generator_version"] = generatorVersion;
    templateData["runtime_commit"] = runtimeCommit;
#ifdef WITH_RIVE_SCRIPTING
    templateData["scripting"] = true;
#else
    templateData["scripting"] = false;
#endif
    templateData["language"] = language == Language::Dart ? "dart" : "js";
    templateData["template_sha256"] = sha256(templateStr);
    templateData["runtime_major_version"] =
        std::to_string(rive::File::majorVersion);
    templateData["runtime_minor_version"] =
        std::to_string(rive::File::minorVersion);
    templateData["has_file_collisions"] = hasFileCollisions;
    templateData["riv_files"] = riveFileList;

    // Code templates using double-quoted strings can opt out of Mustache's
    // HTML escaping. Leave the default unchanged for other custom templates.
    const std::string jsonHeader = "{{! escape=json }}\n";
    const bool escapeJson = templateStr.rfind(jsonHeader, 0) == 0;
    if (escapeJson)
    {
        templateStr.erase(0, jsonHeader.size());
    }
    kainjow::mustache::mustache tmpl(templateStr);
    if (escapeJson)
    {
        tmpl.set_custom_escape(sanitizeString);
    }
    if (!tmpl.is_valid())
    {
        console::error("Invalid template: " + tmpl.error_message());
        return 1;
    }
    const auto result = tmpl.render(templateData);
    if (!tmpl.is_valid())
    {
        console::error("Template rendering failed: " + tmpl.error_message());
        return 1;
    }

    console::blank();
    console::success("Template rendered");

    if (check)
    {
        return checkOutput(outputFilePath, result);
    }

    const auto output_path =
        std::filesystem::absolute(std::filesystem::u8path(outputFilePath));
    OutputBatch outputs;
    if (exportAssets)
    {
        namespace fs = std::filesystem;
        if (fs::exists(outputStatus(output_path)))
        {
            for (const auto& input : riveFiles)
            {
                if (fs::equivalent(output_path, fs::u8path(input.path)))
                {
                    throw std::runtime_error("Output would overwrite input: " +
                                             input.path);
                }
            }
        }
        outputs.stageAssets(fs::absolute(fs::u8path(exportRoot)),
                            riveFileDataList);
    }
    outputs.commit(output_path, result);

    console::success("Output written to: " + output_path.u8string());
    console::blank();
    console::summary("Summary: " +
                     console::pluralize(stats.files, "file") + ", " +
                     console::pluralize(stats.artboards, "artboard") + ", " +
                     console::pluralize(stats.animations, "animation") + ", " +
                     console::pluralize(stats.stateMachines, "state machine") + ", " +
                     console::pluralize(stats.assets, "asset"));
    console::summary("Done in " + timer.elapsedStr());
    console::blank();

    return 0;
}
catch (const std::exception& error)
{
    console::error(error.what());
    return 1;
}
