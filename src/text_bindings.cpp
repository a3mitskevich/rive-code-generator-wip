#include "text_bindings.hpp"

#include "rive/file.hpp"
#include "rive/animation/keyed_object.hpp"
#include "rive/animation/keyed_property.hpp"
#include "rive/animation/keyframe_string.hpp"
#include "rive/animation/linear_animation.hpp"
#include "rive/assets/font_asset.hpp"
#include "rive/data_bind/converters/data_converter_group.hpp"
#include "rive/data_bind/converters/data_converter_string_trim.hpp"
#include "rive/data_bind/data_bind_context.hpp"
#include "rive/nested_artboard.hpp"
#include "rive/scripted/scripted_data_converter.hpp"
#include "rive/text/text.hpp"
#include "rive/text/text_input.hpp"
#include "rive/text/text_modifier_group.hpp"
#include "rive/text/text_style_axis.hpp"
#include "rive/text/text_style_paint.hpp"
#include "rive/text/text_variation_modifier.hpp"
#include "rive/view_model_type.hpp"
#include "rive/viewmodel/viewmodel.hpp"
#include "rive/viewmodel/viewmodel_property_viewmodel.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace text_bindings
{
namespace
{
using namespace rive;

Id optionalId(uint32_t value)
{
    return value == kEmptyId ? std::nullopt : Id(value);
}

struct Keys
{
    uint32_t animationIndex;
    LinearAnimation* animation;
    const KeyedProperty* property;
};

// These indexes are for lookup only. Output order always follows file order.
struct Definition
{
    Artboard* board = nullptr;
    bool scripts = false;
    bool missingObjects = false;
    std::vector<uint32_t> textLists;
    std::vector<uint32_t> textInputs;
    std::unordered_set<Text*> modifiedTexts;
    std::vector<std::pair<uint32_t, TextValueRun*>> runs;
    std::vector<std::pair<uint32_t, NestedArtboard*>> hosts;
    std::unordered_map<Core*, std::vector<TextStyleAxis*>> axes;
    std::unordered_map<Core*, std::vector<DataBind*>> binds;
    std::unordered_map<Core*, std::vector<Keys>> keys;

    explicit Definition(Artboard* source) : board(source)
    {
        if (!board || board->failedToDecode())
        {
            return;
        }
        scripts = board->usesScripts();
        const auto& objects = board->objects();
        for (uint32_t id = 0; id < objects.size(); ++id)
        {
            auto* obj = objects[id];
            if (!obj)
            {
                missingObjects = true;
            }
            else if (obj->is<TextValueRun>())
            {
                runs.emplace_back(id, obj->as<TextValueRun>());
            }
            else if (obj->is<NestedArtboard>())
            {
                hosts.emplace_back(id, obj->as<NestedArtboard>());
            }
            else if (obj->is<TextStyleAxis>())
            {
                auto* axis = obj->as<TextStyleAxis>();
                axes[axis->parent()].push_back(axis);
            }
            else if (obj->is<TextInput>())
            {
                textInputs.push_back(id);
            }
            else if (obj->is<TextVariationModifier>())
            {
                auto* group = obj->as<TextVariationModifier>()->parent();
                if (group && group->is<TextModifierGroup>())
                {
                    modifiedTexts.insert(
                        group->as<TextModifierGroup>()->textComponent());
                }
            }
        }
        for (auto* bind : board->dataBinds())
        {
            binds[bind->target()].push_back(bind);
        }
        for (uint32_t i = 0; i < board->animationCount(); ++i)
        {
            auto* animation = board->animation(i);
            if (!animation)
            {
                missingObjects = true;
                continue;
            }
            for (size_t j = 0; j < animation->numKeyedObjects(); ++j)
            {
                auto* obj = animation->getObject(j);
                auto* target = board->resolve(obj->objectId());
                if (!target)
                {
                    missingObjects = true;
                    continue;
                }
                if (!target->is<TextValueRun>() && !target->is<Text>() &&
                    !target->is<TextStyle>() && !target->is<TextStyleAxis>() &&
                    !target->is<NestedArtboard>())
                {
                    continue;
                }
                for (size_t k = 0; k < obj->numKeyedProperties(); ++k)
                {
                    auto* property = obj->getProperty(k);
                    if (property->numKeyFrames())
                    {
                        keys[target].push_back({i, animation, property});
                    }
                }
            }
        }
        // A list-driven Text can be exported without any TextValueRun.
        for (uint32_t id = 0; id < objects.size(); ++id)
        {
            auto* obj = objects[id];
            if (obj && obj->is<Text>() && listDriven(obj->as<Text>()))
            {
                textLists.push_back(id);
            }
        }
    }

    bool listDriven(Text* text) const
    {
        return text->textRunListSource() != kEmptyId ||
               changes(text, Text::textRunListSourcePropertyKey);
    }

    bool changes(Core* target, uint32_t key) const
    {
        if (auto it = binds.find(target); it != binds.end())
        {
            for (auto* bind : it->second)
            {
                if (bind->propertyKey() == key && bind->toTarget())
                {
                    return true;
                }
            }
        }
        if (auto it = keys.find(target); it != keys.end())
        {
            for (const auto& entry : it->second)
            {
                if (entry.property->propertyKey() == key)
                {
                    return true;
                }
            }
        }
        return false;
    }
};

struct Issue
{
    const char* code;
    const char* message;
};

constexpr Issue missingObjects{
    "IMPORT_INCOMPLETE",
    "The importer skipped objects or could not verify the import."};
constexpr Issue unknownPath{
    "UNRESOLVED_VM_PATH",
    "The numeric path does not resolve in this VM context."};
constexpr Issue relativePath{
    "RELATIVE_VM_PATH",
    "Relative VM paths require a runtime name resolver."};
constexpr Issue globalPath{
    "GLOBAL_VM_PATH",
    "A global VM can be supplied or overridden by the host."};
constexpr Issue scriptEffect{
    "SCRIPT_EFFECT_UNKNOWN",
    "Runtime script writes cannot be enumerated statically."};
constexpr Issue dynamicHost{
    "DYNAMIC_ARTBOARD",
    "The selected artboard or its context can change at runtime."};
constexpr Issue dynamicList{
    "DYNAMIC_LIST",
    "A list can supply additional runs or artboard instances."};
constexpr Issue unknownStyle{"UNRESOLVED_STYLE",
                             "The run has no resolved text style."};
constexpr Issue dynamicStyle{"DYNAMIC_STYLE",
                             "The run can select a different style or font."};
constexpr Issue unknownFont{
    "UNRESOLVED_FONT",
    "The font slot and the style asset could not be matched."};

using Issues = std::vector<Issue>;

void addIssue(Issues& issues, Issue issue)
{
    if (std::none_of(issues.begin(), issues.end(), [&](Issue other) {
            return std::string_view(other.code) == issue.code;
        }))
    {
        issues.push_back(issue);
    }
}

// A host path ends in a VM. A text bind needs one more step to a property.
// Lookup is against the active context chain, not every VM in the file.
Id resolvePath(File& file,
               Path& path,
               const std::vector<uint32_t>& contexts,
               bool host,
               Issues& issues)
{
    if (path.relative)
    {
        addIssue(issues, relativePath);
        return {};
    }
    const auto& ids = path.ids;
    auto* model = ids.empty() ? nullptr : file.viewModel(ids.front());
    if (!model)
    {
        addIssue(issues, unknownPath);
        return {};
    }
    path.names.push_back(model->name());
    const bool active =
        std::find(contexts.begin(), contexts.end(), ids.front()) !=
        contexts.end();
    uint32_t modelId = ids.front();
    for (size_t i = 1; i <= ids.size(); ++i)
    {
        if (static_cast<ViewModelType>(model->viewModelType()) ==
            ViewModelType::global)
        {
            addIssue(issues, globalPath);
            return {};
        }
        if (i == ids.size())
        {
            if (host && active)
            {
                return modelId;
            }
            break;
        }
        auto* property = model->property(ids[i]);
        if (!property)
        {
            break;
        }
        path.names.push_back(property->name());
        if (!host && i + 1 == ids.size())
        {
            if (active)
            {
                return modelId;
            }
            break;
        }
        if (!property->is<ViewModelPropertyViewModel>())
        {
            break;
        }
        modelId =
            property->as<ViewModelPropertyViewModel>()->viewModelReferenceId();
        model = file.viewModel(modelId);
        if (!model)
        {
            break;
        }
    }
    addIssue(issues, unknownPath);
    return {};
}

bool scripted(DataConverter* converter, size_t depth = 0)
{
    if (!converter || depth >= maxDepth)
    {
        return false;
    }
    if (converter->is<ScriptedDataConverter>())
    {
        return true;
    }
    if (converter->is<DataConverterGroup>())
    {
        for (auto* item : converter->as<DataConverterGroup>()->items())
        {
            if (scripted(item->converter(), depth + 1))
            {
                return true;
            }
        }
    }
    for (auto* bind : converter->dataBinds())
    {
        if (scripted(bind->converter(), depth + 1))
        {
            return true;
        }
    }
    return false;
}

class Analyzer
{
public:
    explicit Analyzer(File& file) : m_file(file)
    {
        for (uint32_t i = 0; i < file.artboardCount(); ++i)
        {
            auto* board = file.artboard(i);
            m_definitions.emplace_back(board);
            if (board)
            {
                m_indices.emplace(board, i);
            }
        }
    }

    Result run(bool importIncomplete)
    {
        Issues fileIssues;
        if (importIncomplete)
        {
            diagnose(missingObjects);
            fileIssues.push_back(missingObjects);
        }
        for (uint32_t i = 0; i < m_definitions.size(); ++i)
        {
            auto* board = m_definitions[i].board;
            m_contexts.clear();
            if (board && board->viewModelId() != kEmptyId)
            {
                m_contexts.push_back(board->viewModelId());
            }
            visit(i, fileIssues);
        }
        return std::move(m_result);
    }

private:
    File& m_file;
    std::vector<Definition> m_definitions;
    std::unordered_map<Artboard*, uint32_t> m_indices;
    std::vector<uint32_t> m_contexts;
    std::vector<uint32_t> m_active;
    std::vector<Host> m_hosts;
    Result m_result;

    void diagnose(Issue issue, Id board = {}, Id object = {}, Id binding = {})
    {
        m_result.diagnostics.push_back(
            {issue.code, issue.message, board, object, binding});
    }

    void visit(uint32_t index, Issues inherited)
    {
        auto& def = m_definitions[index];
        auto* board = def.board;
        if (!board || board->failedToDecode())
        {
            diagnose({"ARTBOARD_DECODE_FAILED", "Could not read the artboard."},
                     index);
            return;
        }
        if (def.missingObjects)
        {
            diagnose(missingObjects, index);
            addIssue(inherited, missingObjects);
        }
        if (!board->artboardComponentLists().empty())
        {
            diagnose(dynamicList, index);
        }
        for (auto id : def.textLists)
        {
            diagnose(dynamicList, index, id);
        }
        for (auto id : def.textInputs)
        {
            diagnose({"UNSUPPORTED_TEXT_INPUT",
                      "Editable text inputs are not covered by text runs."},
                     index,
                     id);
        }
        if (def.scripts)
        {
            addIssue(inherited, scriptEffect);
            if (def.runs.empty())
            {
                diagnose(scriptEffect, index);
            }
        }
        m_active.push_back(index);
        for (auto [id, run] : def.runs)
        {
            readRun(def, id, run, inherited);
        }
        for (auto [id, host] : def.hosts)
        {
            visitHost(def, id, host, inherited);
        }
        m_active.pop_back();
    }

    void visitHost(const Definition& def,
                   uint32_t id,
                   NestedArtboard* host,
                   Issues issues)
    {
        const auto owner = m_active.back();
        const auto target = m_indices.find(host->sourceArtboard());
        if (m_hosts.size() >= maxDepth)
        {
            diagnose({"NESTING_LIMIT", "Nested artboard depth limit reached."},
                     owner,
                     id);
            return;
        }
        // Rive may already have removed the edge of a cyclic reference.
        const auto next =
            target == m_indices.end() ? host->artboardId() : target->second;
        if (std::find(m_active.begin(), m_active.end(), next) != m_active.end())
        {
            diagnose({"NESTING_CYCLE", "Cyclic nested artboard reference."},
                     owner,
                     id);
            return;
        }
        if (target == m_indices.end())
        {
            diagnose(
                {"UNRESOLVED_ARTBOARD",
                 "Missing nested artboard source or cycle removed by Rive."},
                owner,
                id);
            return;
        }
        const auto previousSize = issues.size();
        if (host->isStateful() ||
            def.changes(host, NestedArtboard::artboardIdPropertyKey))
        {
            addIssue(issues, dynamicHost);
        }
        Host segment{id, host->name(), next, {}};
        Id context;
        if (auto* path = host->dataBindPath())
        {
            segment.vmPath = Path{path->isRelative(), path->path(), {}};
            context =
                resolvePath(m_file, *segment.vmPath, m_contexts, true, issues);
        }
        for (size_t i = previousSize; i < issues.size(); ++i)
        {
            diagnose(issues[i], owner, id);
        }
        if (context)
        {
            m_contexts.push_back(*context);
        }
        m_hosts.push_back(std::move(segment));
        visit(next, std::move(issues));
        m_hosts.pop_back();
        if (context)
        {
            m_contexts.pop_back();
        }
    }

    void readRun(const Definition& def,
                 uint32_t id,
                 TextValueRun* run,
                 Issues issues)
    {
        Binding binding;
        binding.artboardIndex = m_active.front();
        binding.artboardName = m_definitions[m_active.front()].board->name();
        binding.instancePath = m_hosts;
        binding.runId = id;
        binding.runName = run->name();
        binding.text = run->text();
        binding.styleId = optionalId(run->styleId());
        readStyle(def, run, binding, issues);

        auto* text = run->textComponent();
        if (text && def.modifiedTexts.count(text))
        {
            addIssue(issues,
                     {"TEXT_VARIATION_MODIFIER",
                      "A text modifier can change font axes within a run."});
        }
        if (text && def.listDriven(text))
        {
            addIssue(issues, dynamicList);
        }

        bool incoming = false;
        if (auto it = def.binds.find(run); it != def.binds.end())
        {
            for (auto* bind : it->second)
            {
                if (bind->propertyKey() == TextValueRun::textPropertyKey)
                {
                    incoming |= bind->toTarget();
                    readBind(bind, binding, issues);
                }
            }
        }
        if (auto it = def.keys.find(run); it != def.keys.end())
        {
            for (const auto& keys : it->second)
            {
                if (keys.property->propertyKey() ==
                    TextValueRun::textPropertyKey)
                {
                    incoming = true;
                    readKeys(keys, binding, issues);
                }
            }
        }
        if (!incoming)
        {
            binding.sources.emplace_back(issues.empty() ? "static" : "unknown");
        }
        for (const auto& issue : issues)
        {
            binding.unresolved.emplace_back(issue.code);
            diagnose(issue, m_active.back(), id, m_result.bindings.size());
        }
        m_result.bindings.push_back(std::move(binding));
    }

    void readBind(DataBind* bind, Binding& binding, Issues& issues)
    {
        Source src("unknown");
        src.flow = bind->toTarget() ? (bind->toSource() ? "twoWay" : "toTarget")
                                    : "toSource";
        if (bind->is<DataBindContext>())
        {
            src.path = Path{bind->isNameBased(),
                            bind->as<DataBindContext>()->sourcePathIds(),
                            {}};
            if (resolvePath(m_file, *src.path, m_contexts, false, issues))
            {
                src.kind = "vm";
            }
        }
        else
        {
            addIssue(issues, unknownPath);
        }
        auto* converter = bind->converter();
        if (converter)
        {
            src.converter = Converter{optionalId(bind->converterId()),
                                      converter->coreType(),
                                      converter->name(),
                                      {}};
            if (converter->is<DataConverterStringTrim>())
            {
                src.converter->trimType =
                    converter->as<DataConverterStringTrim>()->trimType();
            }
            if (!converter->dataBinds().empty() ||
                converter->is<DataConverterGroup>())
            {
                addIssue(issues,
                         {"DYNAMIC_CONVERTER",
                          "Additional converter inputs are not resolved."});
            }
        }
        else if (bind->converterId() != kEmptyId)
        {
            addIssue(
                issues,
                {"UNRESOLVED_CONVERTER", "The converter ID does not resolve."});
        }
        binding.sources.push_back(std::move(src));
        if (bind->toTarget() && scripted(converter))
        {
            binding.sources.emplace_back("script");
            addIssue(issues, scriptEffect);
        }
    }

    void readKeys(const Keys& keys, Binding& binding, Issues& issues)
    {
        Source src("keyed");
        src.animationIndex = keys.animationIndex;
        for (size_t i = 0; i < keys.property->numKeyFrames(); ++i)
        {
            auto* frame = keys.property->getKeyFrame(i);
            if (!frame || !frame->is<KeyFrameString>())
            {
                addIssue(issues,
                         {"UNKNOWN_KEYFRAME", "Unsupported text keyframe."});
                continue;
            }
            src.values.push_back(frame->as<KeyFrameString>()->value());
            if (auto* bind = keys.animation->keyFrameBind(frame))
            {
                readBind(bind, binding, issues);
                addIssue(issues,
                         {"BOUND_KEYFRAME",
                          "Keyframe value depends on a VM binding."});
            }
        }
        binding.sources.push_back(std::move(src));
    }

    void readStyle(const Definition& def,
                   TextValueRun* run,
                   Binding& binding,
                   Issues& issues)
    {
        if (run->isStyleBound() ||
            def.changes(run, TextValueRun::styleIdPropertyKey))
        {
            addIssue(issues, dynamicStyle);
        }
        auto* style = run->style();
        if (!style)
        {
            addIssue(issues, unknownStyle);
            return;
        }
        if (style != run->styleReference() ||
            def.changes(style, TextStyle::fontAssetIdPropertyKey))
        {
            addIssue(issues, dynamicStyle);
        }

        binding.fontAssetId = optionalId(style->fontAssetId());
        auto asset = m_file.asset(style->fontAssetId());
        if (asset && !asset->is<FontAsset>())
        {
            addIssue(
                issues,
                {"FONT_KIND_MISMATCH", "The slot does not contain a font."});
        }
        else if (!asset || asset != style->asset())
        {
            addIssue(issues, unknownFont);
        }
        else
        {
            binding.assetId = asset->assetId();
            binding.fontName = asset->name();
            if (auto font = style->font())
            {
                binding.weight = font->getWeight();
            }
        }

        // A global style may resolve to a paint on a different artboard.
        auto owner = m_indices.find(style->artboard());
        if (owner == m_indices.end())
        {
            addIssue(issues, unknownStyle);
            return;
        }
        const auto& styles = m_definitions[owner->second];
        auto found = styles.axes.find(style);
        if (found == styles.axes.end())
        {
            return;
        }
        for (auto* axis : found->second)
        {
            std::string tag;
            for (int shift = 24; shift >= 0; shift -= 8)
            {
                tag += static_cast<char>((axis->tag() >> shift) & 255);
            }
            if (!std::isfinite(axis->axisValue()) ||
                !std::all_of(tag.begin(), tag.end(), [](unsigned char ch) {
                    return ch >= 32 && ch <= 126;
                }))
            {
                addIssue(issues,
                         {"INVALID_AXIS", "Invalid axis tag or value."});
                continue;
            }
            binding.axes.push_back({tag, axis->axisValue()});
            if (styles.changes(axis, TextStyleAxis::axisValuePropertyKey) ||
                styles.changes(axis, TextStyleAxis::tagPropertyKey))
            {
                addIssue(
                    issues,
                    {"DYNAMIC_AXIS", "The font axis can change at runtime."});
            }
        }
    }
};
} // namespace

Result extract(rive::File& file, bool importIncomplete)
{
    return Analyzer(file).run(importIncomplete);
}
} // namespace text_bindings
