#pragma once

#include "config/array.hpp"
#include "config/object.hpp"
#include "config/string.hpp"

#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace config {

/**
 * @brief Tag type representing a null / empty configuration value.
 */
struct Null {
    constexpr auto operator<=>(const Null&) const = default;
};

/**
 * @brief Utility for combining lambdas into a single visitor for Value::visit().
 *
 * Example:
 * @code
 * value.visit(config::Overloaded{
 *     [](config::Null) { ... },
 *     [](auto&& other) { ... },
 * });
 * @endcode
 */
template <typename... Ts>
struct Overloaded : Ts... {
    using Ts::operator()...;
};

/**
 * @brief Structured error information returned by configuration parsers and writers.
 */
struct Error {
    enum class Code {
        FileIO,
        Parse,
        InvalidStructure,
        UnsupportedValue,
        TypeError,
    };

    Code code = Code::Parse;
    std::string message{};
    std::string path{}; ///< File path or setting path associated with the error, if available.
    int line = -1;      ///< 1-based line number, or -1 if not applicable.
    int column = -1;    ///< 1-based column number, or -1 if not applicable.

    /**
     * @brief Formats the error into a human-readable diagnostic string including location details.
     * @return Formatted string such as `"path:line:column: message"` or `"message"`.
     */
    [[nodiscard]] std::string format() const;
};

/// Underlying std::variant type stored inside Value.
using ValueVariant = std::variant<
    Null,
    bool,
    std::int64_t,
    double,
    String,
    Array,
    Object
>;

/**
 * @brief Thin wrapper around std::variant representing any JSON, YAML, or libconfig value.
 *
 * Supported alternatives are Null, bool, std::int64_t, double, String, Array, and Object.
 */
class Value {
public:
    using variant_type = ValueVariant;

    Value() noexcept = default;
    Value(Null) noexcept : data_(Null{}) {}
    Value(std::nullptr_t) noexcept : data_(Null{}) {}

    /**
     * @brief Constructs a boolean Value.
     *
     * Constrained with std::same_as<bool> so pointer types (such as const char*)
     * and integers cannot implicitly convert to bool.
     */
    template <std::same_as<bool> T>
    Value(T value) noexcept : data_(value) {}

    /**
     * @brief Constructs an integer Value, widening any non-bool integral type to std::int64_t.
     */
    template <std::integral T>
        requires (!std::same_as<T, bool>)
    Value(T value) noexcept : data_(static_cast<std::int64_t>(value)) {}

    /**
     * @brief Constructs a floating-point Value, widening any floating-point type to double.
     */
    template <std::floating_point T>
    Value(T value) noexcept : data_(static_cast<double>(value)) {}

    Value(String value) noexcept : data_(std::move(value)) {}
    Value(std::string value) noexcept : data_(String(std::move(value))) {}
    Value(std::string_view value) : data_(String(value)) {}

    /**
     * @brief Constructs a String Value from a C string, or Null if @p value is nullptr.
     * @param value Null-terminated string or nullptr.
     */
    Value(const char* value)
        : data_(value ? ValueVariant{String(value)} : ValueVariant{Null{}}) {}

    Value(Array value) noexcept : data_(std::move(value)) {}
    Value(Object value) noexcept : data_(std::move(value)) {}

    /**
     * @brief Explicitly wraps an existing ValueVariant.
     *
     * Marked explicit to prevent unintended implicit conversions between ValueVariant and Value
     * during overload resolution (e.g. equality comparisons).
     */
    explicit Value(ValueVariant value) noexcept : data_(std::move(value)) {}

    /**
     * @brief Returns a reference to the underlying std::variant, preserving value category and constness.
     * @tparam Self Deduced object type (lvalue, const lvalue, or rvalue).
     * @return Forwarded reference to the wrapped ValueVariant.
     */
    template <typename Self>
    [[nodiscard]] auto&& underlying(this Self&& self) noexcept {
        return std::forward_like<Self>(self.data_);
    }

    template <typename T>
    [[nodiscard]] bool is() const noexcept {
        return std::holds_alternative<T>(data_);
    }

    [[nodiscard]] bool is_null() const noexcept { return is<Null>(); }
    [[nodiscard]] bool is_bool() const noexcept { return is<bool>(); }
    [[nodiscard]] bool is_int() const noexcept { return is<std::int64_t>(); }
    [[nodiscard]] bool is_float() const noexcept { return is<double>(); }
    [[nodiscard]] bool is_number() const noexcept { return is_int() || is_float(); }
    [[nodiscard]] bool is_string() const noexcept { return is<String>(); }
    [[nodiscard]] bool is_array() const noexcept { return is<Array>(); }
    [[nodiscard]] bool is_object() const noexcept { return is<Object>(); }

    /**
     * @brief Extracts the stored alternative of type @p T, preserving value category and constness.
     * @tparam T One of the ValueVariant alternative types.
     * @return Forwarded reference to the held alternative.
     * @throws std::bad_variant_access If the currently held type is not @p T.
     */
    template <typename T, typename Self>
    [[nodiscard]] auto&& as(this Self&& self) {
        return std::get<T>(std::forward_like<Self>(self.data_));
    }

    /**
     * @brief Non-throwing pointer access to the stored alternative of type @p T.
     * @tparam T One of the ValueVariant alternative types.
     * @return Pointer to the held alternative, or nullptr if another type is active.
     */
    template <typename T, typename Self>
    [[nodiscard]] auto* get_if(this Self&& self) noexcept {
        return std::get_if<T>(&self.data_);
    }

    [[nodiscard]] bool as_bool() const { return std::get<bool>(data_); }
    [[nodiscard]] std::int64_t as_int() const { return std::get<std::int64_t>(data_); }
    [[nodiscard]] double as_float() const { return std::get<double>(data_); }

    /**
     * @brief Returns a numeric value as double, accepting either std::int64_t or double.
     * @return The stored double, or the stored std::int64_t converted to double.
     * @throws std::bad_variant_access If the value is neither an integer nor a floating-point number.
     */
    [[nodiscard]] double as_number() const {
        if (const auto* i = std::get_if<std::int64_t>(&data_)) {
            return static_cast<double>(*i);
        }
        return std::get<double>(data_);
    }

    template <typename Self>
    [[nodiscard]] auto&& as_string(this Self&& self) {
        return std::get<String>(std::forward_like<Self>(self.data_));
    }

    template <typename Self>
    [[nodiscard]] auto&& as_array(this Self&& self) {
        return std::get<Array>(std::forward_like<Self>(self.data_));
    }

    template <typename Self>
    [[nodiscard]] auto&& as_object(this Self&& self) {
        return std::get<Object>(std::forward_like<Self>(self.data_));
    }

    /**
     * @brief Converts this Value to bool when possible without throwing.
     *
     * Supported conversions:
     * - `bool`: returned as-is.
     * - `std::int64_t`: `0` -> `false`, `1` -> `true` (other integers return `std::nullopt`).
     * - `String`: ASCII-trimmed, case-insensitive `"true"`, `"yes"`, `"on"`, `"1"` -> `true`;
     *   `"false"`, `"no"`, `"off"`, `"0"` -> `false`.
     *
     * @return Converted bool, or std::nullopt if conversion is not possible.
     */
    [[nodiscard]] std::optional<bool> to_bool() const noexcept;

    /**
     * @brief Converts this Value to std::int64_t when possible without throwing.
     *
     * Supported conversions:
     * - `std::int64_t`: returned as-is.
     * - `bool`: `true` -> `1`, `false` -> `0`.
     * - `double`: converted if finite, integral (`std::trunc(d) == d`), and within `std::int64_t` range.
     * - `String`: ASCII-trimmed decimal (`[-+]?[0-9]+`), hex (`[-+]?0x[0-9a-fA-F]+`), or octal (`[-+]?0o[0-7]+`).
     *
     * @return Converted integer, or std::nullopt if conversion is not possible.
     */
    [[nodiscard]] std::optional<std::int64_t> to_int() const noexcept;

    /**
     * @brief Converts this Value to double when possible without throwing.
     *
     * Supported conversions:
     * - `double`: returned as-is.
     * - `std::int64_t`: converted to `double`.
     * - `bool`: `true` -> `1.0`, `false` -> `0.0`.
     * - `String`: ASCII-trimmed floating-point number (including `.inf`/`-.inf`/`.nan` and hex/octal integers).
     *
     * @return Converted number, or std::nullopt if conversion is not possible.
     */
    [[nodiscard]] std::optional<double> to_number() const noexcept;

    /**
     * @brief Converts any scalar Value (String, bool, int64_t, double) to std::string.
     *
     * Returns `std::nullopt` for `Null`, `Array`, and `Object`.
     *
     * @return String representation of the scalar value, or std::nullopt for Null/Array/Object.
     */
    [[nodiscard]] std::optional<std::string> to_string() const;

    /**
     * @brief Applies @p visitor to the currently held alternative via std::visit.
     * @param visitor Callable accepting every alternative type in ValueVariant.
     * @return Result of invoking @p visitor with the active alternative.
     */
    template <typename Visitor, typename Self>
    decltype(auto) visit(this Self&& self, Visitor&& visitor) {
        return std::visit(std::forward<Visitor>(visitor), std::forward_like<Self>(self.data_));
    }

    /**
     * @brief Accesses or inserts a Value using a key or complex path (e.g. `"server.host"` or `"servers[0].host"`).
     *
     * If this Value is an Object containing @p path as a literal key, that entry is returned directly.
     * Otherwise @p path is split on `.` and `[index]` segments. Missing or Null key segments along
     * the path are automatically promoted to Objects.
     *
     * @param path Key or dotted/indexed path.
     * @return Reference to the resolved Value.
     * @throws std::out_of_range If @p path is syntactically invalid or an array index is out of bounds.
     * @throws std::bad_variant_access If a segment requires an Object or Array on an incompatible Value type.
     */
    Value& operator[](std::string_view path) {
        return index_path(path);
    }

    /**
     * @brief Const key or complex path lookup (e.g. `"server.host"` or `"servers[0].host"`).
     *
     * Equivalent to calling at(@p path) on a const Value.
     *
     * @param path Key or dotted/indexed path.
     * @return Const reference to the resolved Value.
     * @throws std::out_of_range If @p path is invalid or any key/index is not found.
     * @throws std::bad_variant_access If a segment requires an Object or Array on an incompatible Value type.
     */
    const Value& operator[](std::string_view path) const {
        return at_path_const(path);
    }

    /**
     * @brief Bounds-checked lookup by key or complex path (e.g. `"server.host"`, `"items[0].name"`).
     *
     * Checks for an exact literal key match on the root Object before splitting along `.` and `[index]`.
     *
     * @param path Key or dotted/indexed path.
     * @return Forwarded reference to the resolved Value.
     * @throws std::bad_variant_access If a segment traverses a non-Object / non-Array Value.
     * @throws std::out_of_range If @p path is invalid or any key/index is missing.
     */
    template <typename Self>
    [[nodiscard]] auto&& at(this Self&& self, std::string_view path) {
        if constexpr (std::is_const_v<std::remove_reference_t<Self>>) {
            return std::forward_like<Self>(self.at_path_const(path));
        } else {
            return std::forward_like<Self>(self.at_path_mut(path));
        }
    }

    /**
     * @brief Non-throwing lookup by key or complex path (e.g. `"server.host"`, `"items[0].name"`).
     *
     * Checks for an exact literal key match on the root Object before splitting along `.` and `[index]`.
     *
     * @param path Key or dotted/indexed path.
     * @return Pointer to the resolved Value, or nullptr if @p path is invalid, missing, or hits a type mismatch.
     */
    template <typename Self>
    [[nodiscard]] auto* find(this Self&& self, std::string_view path) noexcept {
        if constexpr (std::is_const_v<std::remove_reference_t<Self>>) {
            return self.find_path_const(path);
        } else {
            return self.find_path_mut(path);
        }
    }

    /**
     * @brief Unchecked Array element access by index, preserving value category and constness.
     * @param index Zero-based element index (must be less than the array's size).
     * @return Forwarded reference to the element at @p index.
     * @throws std::bad_variant_access If this Value is not an Array.
     */
    template <typename Self>
    [[nodiscard]] auto&& operator[](this Self&& self, std::size_t index) {
        return std::get<Array>(std::forward_like<Self>(self.data_))[index];
    }

    /**
     * @brief Bounds-checked Array element access by index, preserving value category and constness.
     * @param index Zero-based element index.
     * @return Forwarded reference to the element at @p index.
     * @throws std::bad_variant_access If this Value is not an Array.
     * @throws std::out_of_range If @p index >= array size.
     */
    template <typename Self>
    [[nodiscard]] auto&& at(this Self&& self, std::size_t index) {
        return std::get<Array>(std::forward_like<Self>(self.data_)).at(index);
    }

    /**
     * @brief Checks whether a key or complex path (e.g. `"server.host"`, `"items[0]"`) resolves to a Value.
     * @param path Key or dotted/indexed path to look up.
     * @return True if @p path exists; false otherwise (never throws).
     */
    [[nodiscard]] bool contains(std::string_view path) const noexcept {
        return find_path_const(path) != nullptr;
    }

    /**
     * @brief Returns the logical size of the value.
     * @return Element/entry/character count for Array, Object, or String; 0 for Null; 1 for bool/int/float.
     */
    [[nodiscard]] std::size_t size() const noexcept {
        if (const auto* arr = std::get_if<Array>(&data_)) {
            return arr->size();
        }
        if (const auto* obj = std::get_if<Object>(&data_)) {
            return obj->size();
        }
        if (const auto* str = std::get_if<String>(&data_)) {
            return str->size();
        }
        return is_null() ? 0U : 1U;
    }

    /**
     * @brief Returns whether the value is empty.
     * @return True for Null or empty Array/Object/String; false for non-empty containers and scalars.
     */
    [[nodiscard]] bool empty() const noexcept {
        if (const auto* arr = std::get_if<Array>(&data_)) {
            return arr->empty();
        }
        if (const auto* obj = std::get_if<Object>(&data_)) {
            return obj->empty();
        }
        if (const auto* str = std::get_if<String>(&data_)) {
            return str->empty();
        }
        return is_null();
    }

    friend bool operator==(const Value& lhs, const Value& rhs);

private:
    Value& index_path(std::string_view path);
    Value& at_path_mut(std::string_view path);
    const Value& at_path_const(std::string_view path) const;
    Value* find_path_mut(std::string_view path) noexcept;
    const Value* find_path_const(std::string_view path) const noexcept;

    ValueVariant data_;
};

// --- Inline definitions for Array and Object (now that Value is complete) ---

inline Array::Array() noexcept = default;
inline Array::Array(const Array&) = default;
inline Array::Array(Array&&) noexcept = default;
inline Array& Array::operator=(const Array&) = default;
inline Array& Array::operator=(Array&&) noexcept = default;
inline Array::~Array() = default;

inline Array::Array(std::initializer_list<Value> init) : data_(init) {}
inline Array::Array(container_type values) noexcept : data_(std::move(values)) {}

inline void Array::push_back(const Value& value) { data_.push_back(value); }
inline void Array::push_back(Value&& value) { data_.push_back(std::move(value)); }
inline void Array::pop_back() { data_.pop_back(); }
inline void Array::clear() noexcept { data_.clear(); }
inline void Array::reserve(size_type capacity) { data_.reserve(capacity); }
inline Array::size_type Array::size() const noexcept { return data_.size(); }
inline bool Array::empty() const noexcept { return data_.empty(); }
inline Array::iterator Array::begin() noexcept { return data_.begin(); }
inline Array::iterator Array::end() noexcept { return data_.end(); }
inline Array::const_iterator Array::begin() const noexcept { return data_.begin(); }
inline Array::const_iterator Array::end() const noexcept { return data_.end(); }
inline Array::const_iterator Array::cbegin() const noexcept { return data_.cbegin(); }
inline Array::const_iterator Array::cend() const noexcept { return data_.cend(); }

inline Object::Object() noexcept = default;
inline Object::Object(const Object&) = default;
inline Object::Object(Object&&) noexcept = default;
inline Object& Object::operator=(const Object&) = default;
inline Object& Object::operator=(Object&&) noexcept = default;
inline Object::~Object() = default;

inline Object::Object(std::initializer_list<std::pair<std::string, Value>> init) {
    for (const auto& [k, v] : init) {
        data_.insert_or_assign(k, v);
    }
}

inline Object::Object(container_type values) noexcept : data_(std::move(values)) {}

inline Value& Object::operator[](std::string_view key) {
    if (auto it = data_.find(key); it != data_.end()) {
        return it->second;
    }
    auto [it, _] = data_.emplace(std::string(key), Value{});
    return it->second;
}

inline bool Object::contains(std::string_view key) const { return data_.contains(key); }
inline Object::iterator Object::find(std::string_view key) { return data_.find(key); }
inline Object::const_iterator Object::find(std::string_view key) const { return data_.find(key); }

inline std::pair<Object::iterator, bool> Object::insert_or_assign(std::string key, Value value) {
    return data_.insert_or_assign(std::move(key), std::move(value));
}

inline Object::size_type Object::erase(std::string_view key) {
    if (auto it = data_.find(key); it != data_.end()) {
        data_.erase(it);
        return 1;
    }
    return 0;
}

inline void Object::clear() noexcept { data_.clear(); }
inline Object::size_type Object::size() const noexcept { return data_.size(); }
inline bool Object::empty() const noexcept { return data_.empty(); }
inline Object::iterator Object::begin() noexcept { return data_.begin(); }
inline Object::iterator Object::end() noexcept { return data_.end(); }
inline Object::const_iterator Object::begin() const noexcept { return data_.begin(); }
inline Object::const_iterator Object::end() const noexcept { return data_.end(); }
inline Object::const_iterator Object::cbegin() const noexcept { return data_.cbegin(); }
inline Object::const_iterator Object::cend() const noexcept { return data_.cend(); }

inline bool operator==(const Array& lhs, const Array& rhs) {
    return lhs.data_ == rhs.data_;
}

inline bool operator==(const Object& lhs, const Object& rhs) {
    return lhs.data_ == rhs.data_;
}

inline bool operator==(const Value& lhs, const Value& rhs) {
    return lhs.data_ == rhs.data_;
}

/**
 * @brief Formats a Value in compact JSON-style notation for debugging and logging.
 */
std::ostream& operator<<(std::ostream& os, const Value& value);

} // namespace config
