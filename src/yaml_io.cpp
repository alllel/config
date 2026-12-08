#include "config/yaml_io.hpp"

#include <yaml-cpp/yaml.h>

#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <format>
#include <fstream>
#include <limits>
#include <optional>
#include <ostream>
#include <sstream>
#include <string>
#include <string_view>

namespace config {

namespace {

bool is_ascii_digit(char ch) noexcept {
    return ch >= '0' && ch <= '9';
}

bool try_parse_int64(std::string_view sv, std::int64_t& out) noexcept {
    if (sv.empty()) {
        return false;
    }

    // YAML 1.2 octal: 0o[0-7]+
    if (sv.size() > 2 && sv[0] == '0' && sv[1] == 'o') {
        auto digits = sv.substr(2);
        auto [ptr, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), out, 8);
        return ec == std::errc{} && ptr == digits.data() + digits.size();
    }

    // YAML 1.2 hex: 0x[0-9a-fA-F]+
    if (sv.size() > 2 && sv[0] == '0' && (sv[1] == 'x' || sv[1] == 'X')) {
        auto digits = sv.substr(2);
        auto [ptr, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), out, 16);
        return ec == std::errc{} && ptr == digits.data() + digits.size();
    }

    // Decimal: [-+]?[0-9]+
    std::string_view parse_view = sv;
    if (parse_view.front() == '+') {
        parse_view.remove_prefix(1);
        if (parse_view.empty() || !is_ascii_digit(parse_view.front())) {
            return false;
        }
    }

    auto [ptr, ec] = std::from_chars(parse_view.data(), parse_view.data() + parse_view.size(), out, 10);
    return ec == std::errc{} && ptr == parse_view.data() + parse_view.size();
}

bool try_parse_double(std::string_view sv, double& out) noexcept {
    if (sv.empty()) {
        return false;
    }

    if (sv == ".inf" || sv == "+.inf" || sv == ".Inf" || sv == "+.Inf" || sv == ".INF" || sv == "+.INF") {
        out = std::numeric_limits<double>::infinity();
        return true;
    }
    if (sv == "-.inf" || sv == "-.Inf" || sv == "-.INF") {
        out = -std::numeric_limits<double>::infinity();
        return true;
    }
    if (sv == ".nan" || sv == ".NaN" || sv == ".NAN") {
        out = std::numeric_limits<double>::quiet_NaN();
        return true;
    }

    std::string_view parse_view = sv;
    if (parse_view.front() == '+') {
        parse_view.remove_prefix(1);
        if (parse_view.empty()) {
            return false;
        }
    }

    // Ensure the numeric body starts with a digit or '.' + digit so strings like
    // "inf", "infinity", or "nan" (without leading dot) remain YAML strings.
    std::string_view magnitude = parse_view;
    if (magnitude.front() == '-') {
        magnitude.remove_prefix(1);
        if (magnitude.empty()) {
            return false;
        }
    }

    const bool valid_start =
        is_ascii_digit(magnitude.front()) ||
        (magnitude.front() == '.' && magnitude.size() > 1 && is_ascii_digit(magnitude[1]));
    if (!valid_start) {
        return false;
    }

    auto [ptr, ec] = std::from_chars(parse_view.data(), parse_view.data() + parse_view.size(), out);
    return ec == std::errc{} && ptr == parse_view.data() + parse_view.size();
}

Value parse_plain_scalar(std::string_view sv) {
    if (sv.empty() || sv == "~" || sv == "null" || sv == "Null" || sv == "NULL") {
        return Value{Null{}};
    }
    if (sv == "true" || sv == "True" || sv == "TRUE") {
        return Value{true};
    }
    if (sv == "false" || sv == "False" || sv == "FALSE") {
        return Value{false};
    }

    std::int64_t int_val = 0;
    if (try_parse_int64(sv, int_val)) {
        return Value{int_val};
    }

    double float_val = 0.0;
    if (try_parse_double(sv, float_val)) {
        return Value{float_val};
    }

    return Value{String(sv)};
}

std::expected<Value, Error> from_yaml_node(const YAML::Node& node, const std::string& source_path) {
    switch (node.Type()) {
        case YAML::NodeType::Undefined:
        case YAML::NodeType::Null:
            return Value{Null{}};

        case YAML::NodeType::Scalar: {
            const std::string tag = node.Tag();
            if (tag == "!" || tag == "tag:yaml.org,2002:str") {
                return Value{String(node.Scalar())};
            }
            if (tag == "tag:yaml.org,2002:null") {
                return Value{Null{}};
            }
            if (tag == "tag:yaml.org,2002:bool") {
                try {
                    return Value{node.as<bool>()};
                } catch (const YAML::Exception& ex) {
                    return std::unexpected(Error{
                        .code = Error::Code::TypeError,
                        .message = ex.msg,
                        .path = source_path,
                        .line = ex.mark.line >= 0 ? ex.mark.line + 1 : -1,
                        .column = ex.mark.column >= 0 ? ex.mark.column + 1 : -1,
                    });
                }
            }
            if (tag == "tag:yaml.org,2002:int") {
                try {
                    return Value{node.as<std::int64_t>()};
                } catch (const YAML::Exception& ex) {
                    return std::unexpected(Error{
                        .code = Error::Code::TypeError,
                        .message = ex.msg,
                        .path = source_path,
                        .line = ex.mark.line >= 0 ? ex.mark.line + 1 : -1,
                        .column = ex.mark.column >= 0 ? ex.mark.column + 1 : -1,
                    });
                }
            }
            if (tag == "tag:yaml.org,2002:float") {
                try {
                    return Value{node.as<double>()};
                } catch (const YAML::Exception& ex) {
                    return std::unexpected(Error{
                        .code = Error::Code::TypeError,
                        .message = ex.msg,
                        .path = source_path,
                        .line = ex.mark.line >= 0 ? ex.mark.line + 1 : -1,
                        .column = ex.mark.column >= 0 ? ex.mark.column + 1 : -1,
                    });
                }
            }
            return parse_plain_scalar(node.Scalar());
        }

        case YAML::NodeType::Sequence: {
            Array arr;
            arr.reserve(node.size());
            for (const auto& item : node) {
                auto converted = from_yaml_node(item, source_path);
                if (!converted) {
                    return std::unexpected(std::move(converted.error()));
                }
                arr.push_back(std::move(*converted));
            }
            return Value{std::move(arr)};
        }

        case YAML::NodeType::Map: {
            Object obj;
            for (const auto& entry : node) {
                if (!entry.first.IsScalar()) {
                    const auto mark = entry.first.Mark();
                    return std::unexpected(Error{
                        .code = Error::Code::InvalidStructure,
                        .message = "YAML map key must be a scalar",
                        .path = source_path,
                        .line = mark.line >= 0 ? mark.line + 1 : -1,
                        .column = mark.column >= 0 ? mark.column + 1 : -1,
                    });
                }
                auto converted = from_yaml_node(entry.second, source_path);
                if (!converted) {
                    return std::unexpected(std::move(converted.error()));
                }
                obj.insert_or_assign(entry.first.Scalar(), std::move(*converted));
            }
            return Value{std::move(obj)};
        }
    }

    return std::unexpected(Error{
        .code = Error::Code::InvalidStructure,
        .message = "Unknown YAML node type",
        .path = source_path,
    });
}

struct ExactDouble {
    double value;

    friend std::ostream& operator<<(std::ostream& os, ExactDouble d) {
        if (std::isnan(d.value)) {
            return os << ".nan";
        }
        if (std::isinf(d.value)) {
            return os << (std::signbit(d.value) ? "-.inf" : ".inf");
        }
        std::array<char, 64> buf{};
        auto [ptr, ec] = std::to_chars(buf.data(), buf.data() + buf.size(), d.value);
        if (ec == std::errc{}) {
            const std::string_view sv(buf.data(), static_cast<std::size_t>(ptr - buf.data()));
            os << sv;
            // Ensure integral-valued floats keep a decimal point so they round-trip as float.
            if (sv.find('.') == std::string_view::npos &&
                sv.find('e') == std::string_view::npos &&
                sv.find('E') == std::string_view::npos) {
                os << ".0";
            }
            return os;
        }
        return os << d.value;
    }
};

bool has_line_break(std::string_view sv) noexcept {
    return sv.find_first_of("\r\n") != std::string_view::npos;
}

std::optional<std::size_t> estimate_scalar_width(const Value& value) noexcept {
    return value.visit(Overloaded{
        [](Null) -> std::optional<std::size_t> { return 4U; },
        [](bool b) -> std::optional<std::size_t> { return b ? 4U : 5U; },
        [](std::int64_t i) -> std::optional<std::size_t> {
            std::array<char, 32> buf{};
            auto [ptr, ec] = std::to_chars(buf.data(), buf.data() + buf.size(), i);
            return ec == std::errc{} ? static_cast<std::size_t>(ptr - buf.data()) : 16U;
        },
        [](double d) -> std::optional<std::size_t> {
            if (std::isnan(d)) {
                return 4U;
            }
            if (std::isinf(d)) {
                return std::signbit(d) ? 5U : 4U;
            }
            std::array<char, 64> buf{};
            auto [ptr, ec] = std::to_chars(buf.data(), buf.data() + buf.size(), d);
            if (ec != std::errc{}) {
                return 16U;
            }
            const std::string_view sv(buf.data(), static_cast<std::size_t>(ptr - buf.data()));
            std::size_t len = sv.size();
            if (sv.find('.') == std::string_view::npos &&
                sv.find('e') == std::string_view::npos &&
                sv.find('E') == std::string_view::npos) {
                len += 2U;
            }
            return len;
        },
        [](const String& s) -> std::optional<std::size_t> {
            const std::string_view sv = s;
            if (has_line_break(sv)) {
                return std::nullopt;
            }
            const bool quoted = sv.empty() || !parse_plain_scalar(sv).is_string();
            return sv.size() + (quoted ? 2U : 0U);
        },
        [](const Array&) -> std::optional<std::size_t> { return std::nullopt; },
        [](const Object&) -> std::optional<std::size_t> { return std::nullopt; },
    });
}

bool should_emit_flow_seq(const Array& arr, const YamlWriteOptions& options) noexcept {
    if (options.flow_seq_max_len == 0 || arr.empty() || arr.size() > options.flow_seq_max_len) {
        return false;
    }

    std::size_t total_width = 2U; // "[]"
    for (std::size_t i = 0; i < arr.size(); ++i) {
        auto w = estimate_scalar_width(arr[i]);
        if (!w) {
            return false;
        }
        if (i > 0) {
            total_width += 2U; // ", "
        }
        total_width += *w;
        if (options.flow_max_width > 0 && total_width > options.flow_max_width) {
            return false;
        }
    }
    return true;
}

bool should_emit_flow_map(
    const Object& obj,
    std::size_t depth,
    const YamlWriteOptions& options) noexcept {
    if (depth == 0 || options.flow_map_max_len == 0 || obj.empty() || obj.size() > options.flow_map_max_len) {
        return false;
    }

    std::size_t total_width = 2U; // "{}"
    bool first = true;
    for (const auto& [key, val] : obj) {
        if (has_line_break(key)) {
            return false;
        }
        auto val_w = estimate_scalar_width(val);
        if (!val_w) {
            return false;
        }
        if (!first) {
            total_width += 2U; // ", "
        }
        first = false;
        const bool key_quoted = key.empty() || !parse_plain_scalar(key).is_string();
        total_width += key.size() + (key_quoted ? 2U : 0U) + 2U + *val_w; // "key: val"
        if (options.flow_max_width > 0 && total_width > options.flow_max_width) {
            return false;
        }
    }
    return true;
}

void emit_string(YAML::Emitter& emitter, const std::string& str) {
    if (str.empty() || !parse_plain_scalar(str).is_string()) {
        emitter << YAML::DoubleQuoted << str;
    } else {
        emitter << str;
    }
}

void emit_value(
    YAML::Emitter& emitter,
    const Value& value,
    const YamlWriteOptions& options,
    std::size_t depth) {
    value.visit(Overloaded{
        [&](Null) { emitter << YAML::Null; },
        [&](bool b) { emitter << b; },
        [&](std::int64_t i) { emitter << i; },
        [&](double d) { emitter.WriteIntegralType(ExactDouble{d}); },
        [&](const String& s) { emit_string(emitter, s.underlying()); },
        [&](const Array& arr) {
            if (should_emit_flow_seq(arr, options)) {
                emitter << YAML::Flow;
            }
            emitter << YAML::BeginSeq;
            for (const auto& elem : arr) {
                emit_value(emitter, elem, options, depth + 1);
            }
            emitter << YAML::EndSeq;
        },
        [&](const Object& obj) {
            if (should_emit_flow_map(obj, depth, options)) {
                emitter << YAML::Flow;
            }
            emitter << YAML::BeginMap;
            for (const auto& [key, val] : obj) {
                emitter << YAML::Key;
                emit_string(emitter, key);
                emitter << YAML::Value;
                emit_value(emitter, val, options, depth + 1);
            }
            emitter << YAML::EndMap;
        },
    });
}

void write_json_string(std::ostream& os, std::string_view sv) {
    os << '"';
    for (unsigned char ch : sv) {
        switch (ch) {
            case '"':  os << "\\\""; break;
            case '\\': os << "\\\\"; break;
            case '\b': os << "\\b"; break;
            case '\f': os << "\\f"; break;
            case '\n': os << "\\n"; break;
            case '\r': os << "\\r"; break;
            case '\t': os << "\\t"; break;
            default:
                if (ch < 0x20U) {
                    os << std::format("\\u{:04x}", static_cast<unsigned int>(ch));
                } else {
                    os << static_cast<char>(ch);
                }
                break;
        }
    }
    os << '"';
}

void write_json_indent(std::ostream& os, std::size_t depth, std::size_t indent) {
    for (std::size_t i = 0; i < depth * indent; ++i) {
        os.put(' ');
    }
}

std::string join_json_key(const std::string& parent, std::string_view key) {
    if (parent.empty()) {
        return std::string(key);
    }
    return parent + "." + std::string(key);
}

std::string join_json_index(const std::string& parent, std::size_t index) {
    return parent + "[" + std::to_string(index) + "]";
}

std::expected<void, Error> emit_json_value(
    std::ostream& os,
    const Value& value,
    std::size_t depth,
    std::size_t indent,
    const std::string& path) {
    return value.visit(Overloaded{
        [&](Null) -> std::expected<void, Error> {
            os << "null";
            return {};
        },
        [&](bool b) -> std::expected<void, Error> {
            os << (b ? "true" : "false");
            return {};
        },
        [&](std::int64_t i) -> std::expected<void, Error> {
            os << i;
            return {};
        },
        [&](double d) -> std::expected<void, Error> {
            if (!std::isfinite(d)) {
                return std::unexpected(Error{
                    .code = Error::Code::UnsupportedValue,
                    .message = "JSON does not support NaN or infinite floating-point values",
                    .path = path,
                });
            }
            os << ExactDouble{d};
            return {};
        },
        [&](const String& s) -> std::expected<void, Error> {
            write_json_string(os, s);
            return {};
        },
        [&](const Array& arr) -> std::expected<void, Error> {
            if (arr.empty()) {
                os << "[]";
                return {};
            }
            os << '[';
            if (indent > 0) {
                os << '\n';
            }
            for (std::size_t i = 0; i < arr.size(); ++i) {
                if (indent > 0) {
                    write_json_indent(os, depth + 1, indent);
                }
                if (auto res = emit_json_value(os, arr[i], depth + 1, indent, join_json_index(path, i)); !res) {
                    return res;
                }
                if (i + 1 < arr.size()) {
                    os << ',';
                }
                if (indent > 0) {
                    os << '\n';
                }
            }
            if (indent > 0) {
                write_json_indent(os, depth, indent);
            }
            os << ']';
            return {};
        },
        [&](const Object& obj) -> std::expected<void, Error> {
            if (obj.empty()) {
                os << "{}";
                return {};
            }
            os << '{';
            if (indent > 0) {
                os << '\n';
            }
            std::size_t idx = 0;
            const std::size_t total = obj.size();
            for (const auto& [key, val] : obj) {
                if (indent > 0) {
                    write_json_indent(os, depth + 1, indent);
                }
                write_json_string(os, key);
                os << (indent > 0 ? ": " : ":");
                if (auto res = emit_json_value(os, val, depth + 1, indent, join_json_key(path, key)); !res) {
                    return res;
                }
                if (++idx < total) {
                    os << ',';
                }
                if (indent > 0) {
                    os << '\n';
                }
            }
            if (indent > 0) {
                write_json_indent(os, depth, indent);
            }
            os << '}';
            return {};
        },
    });
}

std::expected<void, Error> write_text_to_file(
    const std::filesystem::path& path,
    const std::string& content,
    std::string_view label) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return std::unexpected(Error{
            .code = Error::Code::FileIO,
            .message = "Failed to open file for writing",
            .path = path.string(),
        });
    }

    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    if (!out) {
        return std::unexpected(Error{
            .code = Error::Code::FileIO,
            .message = "Failed to write " + std::string(label) + " data to file",
            .path = path.string(),
        });
    }

    return {};
}

} // namespace

std::expected<Value, Error> read_yaml_file(const std::filesystem::path& path) {
    const std::string path_str = path.string();
    try {
        YAML::Node root = YAML::LoadFile(path_str);
        return from_yaml_node(root, path_str);
    } catch (const YAML::BadFile& ex) {
        return std::unexpected(Error{
            .code = Error::Code::FileIO,
            .message = ex.msg,
            .path = path_str,
        });
    } catch (const YAML::ParserException& ex) {
        return std::unexpected(Error{
            .code = Error::Code::Parse,
            .message = ex.msg,
            .path = path_str,
            .line = ex.mark.line >= 0 ? ex.mark.line + 1 : -1,
            .column = ex.mark.column >= 0 ? ex.mark.column + 1 : -1,
        });
    } catch (const YAML::Exception& ex) {
        return std::unexpected(Error{
            .code = Error::Code::Parse,
            .message = ex.msg,
            .path = path_str,
            .line = ex.mark.line >= 0 ? ex.mark.line + 1 : -1,
            .column = ex.mark.column >= 0 ? ex.mark.column + 1 : -1,
        });
    }
}

std::expected<Value, Error> parse_yaml(std::string_view content) {
    try {
        YAML::Node root = YAML::Load(std::string(content));
        return from_yaml_node(root, {});
    } catch (const YAML::ParserException& ex) {
        return std::unexpected(Error{
            .code = Error::Code::Parse,
            .message = ex.msg,
            .line = ex.mark.line >= 0 ? ex.mark.line + 1 : -1,
            .column = ex.mark.column >= 0 ? ex.mark.column + 1 : -1,
        });
    } catch (const YAML::Exception& ex) {
        return std::unexpected(Error{
            .code = Error::Code::Parse,
            .message = ex.msg,
            .line = ex.mark.line >= 0 ? ex.mark.line + 1 : -1,
            .column = ex.mark.column >= 0 ? ex.mark.column + 1 : -1,
        });
    }
}

std::expected<std::string, Error> dump_yaml(
    const Value& value,
    const YamlWriteOptions& options) {
    if (options.json) {
        return dump_json(value, JsonWriteOptions{.indent = options.indent});
    }

    YAML::Emitter emitter;
    emitter.SetIndent(options.indent);
    emit_value(emitter, value, options, 0);

    if (!emitter.good()) {
        return std::unexpected(Error{
            .code = Error::Code::InvalidStructure,
            .message = emitter.GetLastError(),
        });
    }

    std::string out(emitter.c_str(), emitter.size());
    if (!out.empty() && out.back() != '\n') {
        out.push_back('\n');
    }
    return out;
}

std::expected<void, Error> write_yaml_file(
    const std::filesystem::path& path,
    const Value& value,
    const YamlWriteOptions& options) {
    auto text = dump_yaml(value, options);
    if (!text) {
        return std::unexpected(std::move(text.error()));
    }
    return write_text_to_file(path, *text, options.json ? "JSON" : "YAML");
}

std::expected<std::string, Error> dump_json(
    const Value& value,
    const JsonWriteOptions& options) {
    std::ostringstream oss;
    if (auto res = emit_json_value(oss, value, 0, options.indent, {}); !res) {
        return std::unexpected(std::move(res.error()));
    }
    oss << '\n';
    return oss.str();
}

std::expected<void, Error> write_json_file(
    const std::filesystem::path& path,
    const Value& value,
    const JsonWriteOptions& options) {
    auto json_text = dump_json(value, options);
    if (!json_text) {
        return std::unexpected(std::move(json_text.error()));
    }
    return write_text_to_file(path, *json_text, "JSON");
}

} // namespace config
