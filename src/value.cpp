#include "config/value.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <limits>
#include <ostream>
#include <sstream>

namespace config {

namespace {

void write_escaped_string(std::ostream& os, std::string_view sv) {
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

void write_value(std::ostream& os, const Value& value) {
    value.visit(Overloaded{
        [&](Null) { os << "null"; },
        [&](bool b) { os << (b ? "true" : "false"); },
        [&](std::int64_t i) { os << i; },
        [&](double d) {
            if (std::isnan(d)) {
                os << "NaN";
            } else if (std::isinf(d)) {
                os << (std::signbit(d) ? "-Infinity" : "Infinity");
            } else {
                std::array<char, 64> buf{};
                auto [ptr, ec] = std::to_chars(buf.data(), buf.data() + buf.size(), d);
                if (ec == std::errc{}) {
                    os.write(buf.data(), ptr - buf.data());
                } else {
                    os << d;
                }
            }
        },
        [&](const String& s) { write_escaped_string(os, s); },
        [&](const Array& arr) {
            os << '[';
            bool first = true;
            for (const auto& elem : arr) {
                if (!first) {
                    os << ", ";
                }
                first = false;
                write_value(os, elem);
            }
            os << ']';
        },
        [&](const Object& obj) {
            os << '{';
            bool first = true;
            for (const auto& [k, v] : obj) {
                if (!first) {
                    os << ", ";
                }
                first = false;
                write_escaped_string(os, k);
                os << ": ";
                write_value(os, v);
            }
            os << '}';
        },
    });
}

struct PathSegment {
    bool is_index = false;
    std::string_view key{};
    std::size_t index = 0;
};

bool is_complex_path(std::string_view path) noexcept {
    return path.find_first_of(".[") != std::string_view::npos;
}

bool parse_next_segment(std::string_view path, std::size_t& pos, PathSegment& out) noexcept {
    if (path[pos] == '.') {
        return false;
    }

    if (path[pos] == '[') {
        ++pos;
        const std::size_t close = path.find(']', pos);
        if (close == std::string_view::npos || close == pos) {
            return false;
        }
        const std::string_view idx_sv = path.substr(pos, close - pos);
        if (idx_sv.front() < '0' || idx_sv.front() > '9') {
            return false;
        }
        std::size_t idx = 0;
        auto [ptr, ec] = std::from_chars(idx_sv.data(), idx_sv.data() + idx_sv.size(), idx, 10);
        if (ec != std::errc{} || ptr != idx_sv.data() + idx_sv.size()) {
            return false;
        }
        pos = close + 1;
        if (pos < path.size()) {
            if (path[pos] == '.') {
                ++pos;
                if (pos == path.size()) {
                    return false;
                }
            } else if (path[pos] != '[') {
                return false;
            }
        }
        out = PathSegment{.is_index = true, .key = {}, .index = idx};
        return true;
    }

    const std::size_t delim = path.find_first_of(".[", pos);
    if (delim == std::string_view::npos) {
        out = PathSegment{.is_index = false, .key = path.substr(pos), .index = 0};
        pos = path.size();
        return true;
    }

    out = PathSegment{.is_index = false, .key = path.substr(pos, delim - pos), .index = 0};
    if (path[delim] == '.') {
        pos = delim + 1;
        if (pos == path.size()) {
            return false;
        }
    } else {
        pos = delim;
    }
    return true;
}

bool validate_complex_path(std::string_view path) noexcept {
    std::size_t pos = 0;
    PathSegment seg;
    while (pos < path.size()) {
        if (!parse_next_segment(path, pos, seg)) {
            return false;
        }
    }
    return true;
}

template <typename ValuePtr>
ValuePtr find_path_impl(ValuePtr root, std::string_view path) noexcept {
    if (!is_complex_path(path)) {
        if (auto* obj = root->template get_if<Object>()) {
            if (auto it = obj->find(path); it != obj->end()) {
                return &it->second;
            }
        }
        return nullptr;
    }

    // Prefer an exact literal key match on the root Object if one exists.
    if (auto* obj = root->template get_if<Object>()) {
        if (auto it = obj->find(path); it != obj->end()) {
            return &it->second;
        }
    }

    ValuePtr cur = root;
    std::size_t pos = 0;
    PathSegment seg;
    while (pos < path.size()) {
        if (!parse_next_segment(path, pos, seg)) {
            return nullptr;
        }
        if (seg.is_index) {
            auto* arr = cur->template get_if<Array>();
            if (!arr || seg.index >= arr->size()) {
                return nullptr;
            }
            cur = &(*arr)[seg.index];
        } else {
            auto* obj = cur->template get_if<Object>();
            if (!obj) {
                return nullptr;
            }
            auto it = obj->find(seg.key);
            if (it == obj->end()) {
                return nullptr;
            }
            cur = &it->second;
        }
    }
    return cur;
}

template <typename ValueRef>
ValueRef at_path_impl(ValueRef root, std::string_view path) {
    if (!is_complex_path(path)) {
        return root.as_object().at(path);
    }

    // Prefer an exact literal key match on the root Object if one exists.
    if (auto* obj = root.template get_if<Object>()) {
        if (auto it = obj->find(path); it != obj->end()) {
            return it->second;
        }
    }

    if (!validate_complex_path(path)) {
        throw std::out_of_range("config::Value::at: invalid path: " + std::string(path));
    }

    auto* cur = &root;
    std::size_t pos = 0;
    PathSegment seg;
    while (pos < path.size()) {
        (void)parse_next_segment(path, pos, seg);
        if (seg.is_index) {
            cur = &cur->as_array().at(seg.index);
        } else {
            cur = &cur->as_object().at(seg.key);
        }
    }
    return *cur;
}

std::string_view trim_ascii(std::string_view sv) noexcept {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\n' ||
                           sv.front() == '\r' || sv.front() == '\f' || sv.front() == '\v')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\n' ||
                           sv.back() == '\r' || sv.back() == '\f' || sv.back() == '\v')) {
        sv.remove_suffix(1);
    }
    return sv;
}

bool iequals_ascii(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'Z') {
            ca = static_cast<char>(ca - 'A' + 'a');
        }
        if (cb >= 'A' && cb <= 'Z') {
            cb = static_cast<char>(cb - 'A' + 'a');
        }
        if (ca != cb) {
            return false;
        }
    }
    return true;
}

std::optional<std::int64_t> parse_int64_string(std::string_view raw) noexcept {
    std::string_view sv = trim_ascii(raw);
    if (sv.empty()) {
        return std::nullopt;
    }

    bool negative = false;
    if (sv.front() == '+') {
        sv.remove_prefix(1);
    } else if (sv.front() == '-') {
        negative = true;
        sv.remove_prefix(1);
    }

    if (sv.empty()) {
        return std::nullopt;
    }

    int base = 10;
    if (sv.size() > 2 && sv[0] == '0' && (sv[1] == 'x' || sv[1] == 'X')) {
        base = 16;
        sv.remove_prefix(2);
    } else if (sv.size() > 2 && sv[0] == '0' && (sv[1] == 'o' || sv[1] == 'O')) {
        base = 8;
        sv.remove_prefix(2);
    }

    if (sv.empty() || sv.front() == '+' || sv.front() == '-') {
        return std::nullopt;
    }

    std::uint64_t mag = 0;
    auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), mag, base);
    if (ec != std::errc{} || ptr != sv.data() + sv.size()) {
        return std::nullopt;
    }

    constexpr std::uint64_t kMaxPos = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    constexpr std::uint64_t kMaxNeg = kMaxPos + 1ULL;

    if (negative) {
        if (mag > kMaxNeg) {
            return std::nullopt;
        }
        if (mag == kMaxNeg) {
            return std::numeric_limits<std::int64_t>::min();
        }
        return -static_cast<std::int64_t>(mag);
    }

    if (mag > kMaxPos) {
        return std::nullopt;
    }
    return static_cast<std::int64_t>(mag);
}

std::optional<double> parse_double_string(std::string_view raw) noexcept {
    std::string_view sv = trim_ascii(raw);
    if (sv.empty()) {
        return std::nullopt;
    }

    if (iequals_ascii(sv, ".inf") || iequals_ascii(sv, "+.inf") ||
        iequals_ascii(sv, "inf") || iequals_ascii(sv, "+inf") ||
        iequals_ascii(sv, "infinity") || iequals_ascii(sv, "+infinity")) {
        return std::numeric_limits<double>::infinity();
    }
    if (iequals_ascii(sv, "-.inf") || iequals_ascii(sv, "-inf") || iequals_ascii(sv, "-infinity")) {
        return -std::numeric_limits<double>::infinity();
    }
    if (iequals_ascii(sv, ".nan") || iequals_ascii(sv, "nan")) {
        return std::numeric_limits<double>::quiet_NaN();
    }

    // Support hex/octal integer strings consistently with to_int().
    {
        std::string_view check = sv;
        if (check.front() == '+' || check.front() == '-') {
            check.remove_prefix(1);
        }
        if (check.size() > 2 && check[0] == '0' &&
            (check[1] == 'x' || check[1] == 'X' || check[1] == 'o' || check[1] == 'O')) {
            if (auto i = parse_int64_string(sv)) {
                return static_cast<double>(*i);
            }
            return std::nullopt;
        }
    }

    if (sv.front() == '+') {
        sv.remove_prefix(1);
        if (sv.empty() || sv.front() == '+' || sv.front() == '-') {
            return std::nullopt;
        }
    }

    double out = 0.0;
    auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), out);
    if (ec != std::errc{} || ptr != sv.data() + sv.size()) {
        return std::nullopt;
    }
    return out;
}

} // namespace

std::optional<bool> Value::to_bool() const noexcept {
    return visit(Overloaded{
        [](bool b) -> std::optional<bool> { return b; },
        [](std::int64_t i) -> std::optional<bool> {
            if (i == 0) {
                return false;
            }
            if (i == 1) {
                return true;
            }
            return std::nullopt;
        },
        [](const String& s) -> std::optional<bool> {
            const std::string_view sv = trim_ascii(s);
            if (iequals_ascii(sv, "true") || iequals_ascii(sv, "yes") ||
                iequals_ascii(sv, "on") || sv == "1") {
                return true;
            }
            if (iequals_ascii(sv, "false") || iequals_ascii(sv, "no") ||
                iequals_ascii(sv, "off") || sv == "0") {
                return false;
            }
            return std::nullopt;
        },
        [](const auto&) -> std::optional<bool> { return std::nullopt; },
    });
}

std::optional<std::int64_t> Value::to_int() const noexcept {
    return visit(Overloaded{
        [](std::int64_t i) -> std::optional<std::int64_t> { return i; },
        [](bool b) -> std::optional<std::int64_t> { return b ? 1LL : 0LL; },
        [](double d) -> std::optional<std::int64_t> {
            constexpr double kMinInt64 = -9223372036854775808.0;
            constexpr double kMaxInt64PlusOne = 9223372036854775808.0;
            if (std::isfinite(d) && std::trunc(d) == d &&
                d >= kMinInt64 && d < kMaxInt64PlusOne) {
                return static_cast<std::int64_t>(d);
            }
            return std::nullopt;
        },
        [](const String& s) -> std::optional<std::int64_t> {
            return parse_int64_string(s);
        },
        [](const auto&) -> std::optional<std::int64_t> { return std::nullopt; },
    });
}

std::optional<double> Value::to_number() const noexcept {
    return visit(Overloaded{
        [](double d) -> std::optional<double> { return d; },
        [](std::int64_t i) -> std::optional<double> { return static_cast<double>(i); },
        [](bool b) -> std::optional<double> { return b ? 1.0 : 0.0; },
        [](const String& s) -> std::optional<double> {
            return parse_double_string(s);
        },
        [](const auto&) -> std::optional<double> { return std::nullopt; },
    });
}

std::optional<std::string> Value::to_string() const {
    return visit(Overloaded{
        [](const String& s) -> std::optional<std::string> { return s.underlying(); },
        [](bool b) -> std::optional<std::string> { return b ? std::string("true") : std::string("false"); },
        [](std::int64_t i) -> std::optional<std::string> {
            std::array<char, 32> buf{};
            auto [ptr, ec] = std::to_chars(buf.data(), buf.data() + buf.size(), i);
            if (ec == std::errc{}) {
                return std::string(buf.data(), ptr);
            }
            return std::to_string(i);
        },
        [](double d) -> std::optional<std::string> {
            if (std::isnan(d)) {
                return std::string("NaN");
            }
            if (std::isinf(d)) {
                return std::signbit(d) ? std::string("-Infinity") : std::string("Infinity");
            }
            std::array<char, 64> buf{};
            auto [ptr, ec] = std::to_chars(buf.data(), buf.data() + buf.size(), d);
            if (ec == std::errc{}) {
                return std::string(buf.data(), ptr);
            }
            std::ostringstream oss;
            oss << d;
            return oss.str();
        },
        [](const auto&) -> std::optional<std::string> { return std::nullopt; },
    });
}

Value& Value::index_path(std::string_view path) {
    if (!is_complex_path(path)) {
        if (is_null()) {
            data_.emplace<Object>();
        }
        return std::get<Object>(data_)[path];
    }

    if (auto* obj = std::get_if<Object>(&data_)) {
        if (auto it = obj->find(path); it != obj->end()) {
            return it->second;
        }
    }

    if (!validate_complex_path(path)) {
        throw std::out_of_range("config::Value::operator[]: invalid path: " + std::string(path));
    }

    Value* cur = this;
    std::size_t pos = 0;
    PathSegment seg;
    while (pos < path.size()) {
        (void)parse_next_segment(path, pos, seg);
        if (seg.is_index) {
            cur = &std::get<Array>(cur->data_).at(seg.index);
        } else {
            if (cur->is_null()) {
                cur->data_.emplace<Object>();
            }
            cur = &std::get<Object>(cur->data_)[seg.key];
        }
    }
    return *cur;
}

Value& Value::at_path_mut(std::string_view path) {
    return at_path_impl<Value&>(*this, path);
}

const Value& Value::at_path_const(std::string_view path) const {
    return at_path_impl<const Value&>(*this, path);
}

Value* Value::find_path_mut(std::string_view path) noexcept {
    return find_path_impl<Value*>(this, path);
}

const Value* Value::find_path_const(std::string_view path) const noexcept {
    return find_path_impl<const Value*>(this, path);
}

std::string Error::format() const {
    std::ostringstream oss;
    if (!path.empty()) {
        oss << path;
        if (line > 0) {
            oss << ':' << line;
            if (column > 0) {
                oss << ':' << column;
            }
        }
        oss << ": ";
    } else if (line > 0) {
        oss << "line " << line;
        if (column > 0) {
            oss << ", column " << column;
        }
        oss << ": ";
    }
    oss << message;
    return oss.str();
}

std::ostream& operator<<(std::ostream& os, const String& value) {
    return os << static_cast<std::string_view>(value);
}

std::ostream& operator<<(std::ostream& os, const Value& value) {
    write_value(os, value);
    return os;
}

} // namespace config
