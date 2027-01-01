#include "text_bindings.hpp"

#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <string_view>

namespace text_bindings
{
namespace
{
// Keep UTF-8 bytes intact. Mustache inserts this JSON verbatim (triple braces).
std::string quote(std::string_view value)
{
    static constexpr char hex[] = "0123456789abcdef";
    std::string result = "\"";
    for (unsigned char ch : value)
    {
        if (ch < 32)
        {
            result += "\\u00";
            result += hex[ch >> 4];
            result += hex[ch & 15];
        }
        else
        {
            if (ch == '"' || ch == '\\')
            {
                result += '\\';
            }
            result += static_cast<char>(ch);
        }
    }
    result += '"';
    return result;
}

std::string number(Id id) { return id ? std::to_string(*id) : "null"; }

template <typename T, typename Write>
void array(std::ostream& out,
           const std::vector<T>& items,
           Write write,
           bool multiline = false)
{
    out << '[';
    bool first = true;
    for (const auto& item : items)
    {
        if (!first)
        {
            out << ',';
        }
        first = false;
        if (multiline)
        {
            out << "\n        ";
        }
        write(out, item);
    }
    if (multiline && !items.empty())
    {
        out << "\n      ";
    }
    out << ']';
}

void writeString(std::ostream& out, const std::string& value)
{
    out << quote(value);
}

void writePath(std::ostream& out, const Path& path)
{
    out << R"({"mode":)" << (path.relative ? "\"relative\"" : "\"absolute\"")
        << R"(,"ids":)";
    array(out, path.ids, [](std::ostream& s, uint32_t id) { s << id; });
    out << R"(,"names":)";
    array(out, path.names, writeString);
    out << '}';
}

void writeHost(std::ostream& out, const Host& host)
{
    out << R"({"id":)" << host.id << R"(,"name":)" << quote(host.name)
        << R"(,"artboardIndex":)" << host.artboardIndex << R"(,"vmPath":)";
    if (host.vmPath)
    {
        writePath(out, *host.vmPath);
    }
    else
    {
        out << "null";
    }
    out << '}';
}

void writeSource(std::ostream& out, const Source& src)
{
    out << R"({"kind":)" << quote(src.kind);
    if (src.path)
    {
        out << R"(,"path":)";
        writePath(out, *src.path);
    }
    if (!src.flow.empty())
    {
        out << R"(,"flow":)" << quote(src.flow) << R"(,"converter":)";
        if (src.converter)
        {
            const auto& c = *src.converter;
            out << R"({"id":)" << number(c.id) << R"(,"typeKey":)" << c.typeKey
                << R"(,"name":)" << quote(c.name);
            if (c.trimType)
            {
                out << R"(,"trimType":)" << *c.trimType;
            }
            out << '}';
        }
        else
        {
            out << "null";
        }
    }
    if (src.animationIndex)
    {
        out << R"(,"animationIndex":)" << *src.animationIndex
            << R"(,"values":)";
        array(out, src.values, writeString);
    }
    out << '}';
}

void writeBinding(std::ostream& out, const Binding& b)
{
    out << R"({"artboardIndex":)" << b.artboardIndex << R"(,"artboardName":)"
        << quote(b.artboardName) << R"(,"instancePath":)";
    array(out, b.instancePath, writeHost);
    out << R"(,"runId":)" << b.runId << R"(,"runName":)" << quote(b.runName)
        << R"(,"text":)" << quote(b.text) << R"(,"styleId":)"
        << number(b.styleId) << R"(,"fontAssetId":)" << number(b.fontAssetId)
        << R"(,"assetId":)" << number(b.assetId) << R"(,"fontName":)"
        << (b.fontName ? quote(*b.fontName) : "null") << R"(,"axes":)";
    array(out, b.axes, [](std::ostream& s, const Axis& axis) {
        s << R"({"tag":)" << quote(axis.tag) << R"(,"value":)" << axis.value
          << '}';
    });
    out << R"(,"weight":)" << number(b.weight)
        << R"(,"textDirection":null,"sources":)";
    array(out, b.sources, writeSource);
    out << R"(,"complete":)" << b.unresolved.empty() << R"(,"unresolved":)";
    array(out, b.unresolved, writeString);
    out << '}';
}

void writeDiagnostic(std::ostream& out, const Diagnostic& d)
{
    out << R"({"severity":)"
        << (d.code == "FONT_KIND_MISMATCH" ? "\"error\"" : "\"warning\"")
        << R"(,"code":)" << quote(d.code) << R"(,"message":)"
        << quote(d.message);
    if (d.artboardIndex)
    {
        out << R"(,"artboardIndex":)" << *d.artboardIndex;
    }
    if (d.objectId)
    {
        out << R"(,"objectId":)" << *d.objectId;
    }
    if (d.bindingIndex)
    {
        out << R"(,"bindingIndex":)" << *d.bindingIndex;
    }
    out << '}';
}
} // namespace

std::string bindingsJson(const Result& result)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::boolalpha
        << std::setprecision(std::numeric_limits<float>::max_digits10);
    array(out, result.bindings, writeBinding, true);
    return out.str();
}

std::string diagnosticsJson(const Result& result)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    array(out, result.diagnostics, writeDiagnostic, true);
    return out.str();
}
} // namespace text_bindings
