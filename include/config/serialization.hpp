#pragma once

#include "config/value.hpp"

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

// Use Boost.Core's NVP definitions when Boost headers are available; otherwise provide
// a minimal compatible drop-in replacement with no Boost dependency.
#if !defined(CONFIG_DISABLE_BOOST_NVP) && __has_include(<boost/core/nvp.hpp>)
#include <boost/core/nvp.hpp>
#else
namespace boost {
namespace serialization {

/**
 * @brief Minimal Boost-compatible name-value pair wrapper used when Boost is absent.
 */
template <class T>
class nvp {
public:
    nvp(const char* name, T& value) noexcept
        : name_(name)
        , value_(std::addressof(value)) {}

    [[nodiscard]] const char* name() const noexcept { return name_; }
    [[nodiscard]] T& value() const noexcept { return *value_; }
    [[nodiscard]] const T& const_value() const noexcept { return *value_; }

private:
    const char* name_;
    T* value_;
};

template <class T>
[[nodiscard]] inline const nvp<T> make_nvp(const char* name, T& value) noexcept {
    return nvp<T>(name, value);
}

} // namespace serialization

using serialization::make_nvp;
using serialization::nvp;

} // namespace boost

#ifndef BOOST_NVP
#define BOOST_NVP(name) boost::make_nvp(#name, name)
#endif
#endif

namespace config {

/**
 * @brief Options controlling serialization of C++ types into config::Value.
 */
struct ToValueOptions {
    /**
     * @brief When true, empty std::optional<T> fields are omitted from generated Objects.
     *
     * Useful when targeting formats without native null values (such as TOML or libconfig).
     * When false (default), empty optionals are serialized as config::Null.
     */
    bool omit_null_optionals = false;
};

/**
 * @brief Options controlling deserialization of config::Value into C++ types.
 */
struct FromValueOptions {
    /**
     * @brief Controls behavior when a named field is absent from a config::Object.
     *
     * When true (default), missing non-optional fields retain their existing/default value.
     * When false, missing non-optional fields fail with Error::Code::InvalidStructure.
     * std::optional<T> fields are always reset to std::nullopt when absent or Null.
     */
    bool allow_missing_fields = true;

    /**
     * @brief When true, uses lenient scalar conversions (Value::to_bool, to_int, to_number, to_string)
     *        when the stored Value type does not strictly match the target C++ scalar type.
     */
    bool lenient_scalars = false;
};

namespace detail {

template <typename T>
struct is_nvp : std::false_type {};

template <typename T>
struct is_nvp<boost::serialization::nvp<T>> : std::true_type {};

template <typename T>
inline constexpr bool is_nvp_v = is_nvp<std::remove_cvref_t<T>>::value;

template <typename T>
struct is_optional : std::false_type {};

template <typename T>
struct is_optional<std::optional<T>> : std::true_type {};

template <typename T>
inline constexpr bool is_optional_v = is_optional<std::remove_cvref_t<T>>::value;

template <typename T>
struct is_std_array : std::false_type {};

template <typename T, std::size_t N>
struct is_std_array<std::array<T, N>> : std::true_type {};

template <typename T>
inline constexpr bool is_std_array_v = is_std_array<std::remove_cvref_t<T>>::value;

template <typename T>
struct is_sequence_container : std::false_type {};

template <typename T, typename Alloc>
struct is_sequence_container<std::vector<T, Alloc>> : std::true_type {};

template <typename T, typename Alloc>
struct is_sequence_container<std::deque<T, Alloc>> : std::true_type {};

template <typename T, typename Alloc>
struct is_sequence_container<std::list<T, Alloc>> : std::true_type {};

template <typename T>
inline constexpr bool is_sequence_container_v = is_sequence_container<std::remove_cvref_t<T>>::value;

template <typename T>
struct is_set_container : std::false_type {};

template <typename T, typename Cmp, typename Alloc>
struct is_set_container<std::set<T, Cmp, Alloc>> : std::true_type {};

template <typename T, typename Hash, typename Eq, typename Alloc>
struct is_set_container<std::unordered_set<T, Hash, Eq, Alloc>> : std::true_type {};

template <typename T>
inline constexpr bool is_set_container_v = is_set_container<std::remove_cvref_t<T>>::value;

template <typename T>
struct is_string_map : std::false_type {};

template <typename V, typename Cmp, typename Alloc>
struct is_string_map<std::map<std::string, V, Cmp, Alloc>> : std::true_type {};

template <typename V, typename Hash, typename Eq, typename Alloc>
struct is_string_map<std::unordered_map<std::string, V, Hash, Eq, Alloc>> : std::true_type {};

template <typename T>
inline constexpr bool is_string_map_v = is_string_map<std::remove_cvref_t<T>>::value;

template <typename T>
struct is_pair : std::false_type {};

template <typename T1, typename T2>
struct is_pair<std::pair<T1, T2>> : std::true_type {};

template <typename T>
inline constexpr bool is_pair_v = is_pair<std::remove_cvref_t<T>>::value;

template <typename T, typename Archive>
concept HasMemberSerialize = requires(T& obj, Archive& ar, unsigned int version) {
    obj.serialize(ar, version);
};

template <typename T, typename Archive>
concept HasAdlSerialize = requires(T& obj, Archive& ar, unsigned int version) {
    serialize(ar, obj, version);
};

inline std::string join_member_path(const std::string& parent, std::string_view key) {
    if (parent.empty()) {
        return std::string(key);
    }
    return parent + "." + std::string(key);
}

inline std::string join_elem_path(const std::string& parent, std::size_t index) {
    return parent + "[" + std::to_string(index) + "]";
}

class ValueOutputArchive;
class ValueInputArchive;

template <typename T>
[[nodiscard]] Value save_to_value(const T& obj, const ToValueOptions& options);

template <typename T>
[[nodiscard]] std::expected<void, Error> load_from_value(
    const Value& value,
    T& out,
    const FromValueOptions& options,
    const std::string& path);

/**
 * @brief Boost.Serialization-compatible output archive that serializes into a config::Value.
 */
class ValueOutputArchive {
public:
    using is_saving = std::true_type;
    using is_loading = std::false_type;

    explicit ValueOutputArchive(Value& target, const ToValueOptions& options) noexcept
        : target_(target)
        , options_(options) {}

    template <typename T>
    ValueOutputArchive& operator&(const boost::serialization::nvp<T>& item) {
        return write_nvp(item);
    }

    template <typename T>
    ValueOutputArchive& operator<<(const boost::serialization::nvp<T>& item) {
        return write_nvp(item);
    }

    template <typename T>
        requires (!is_nvp_v<T>)
    ValueOutputArchive& operator&(const T& item) {
        return write_positional(item);
    }

    template <typename T>
        requires (!is_nvp_v<T>)
    ValueOutputArchive& operator<<(const T& item) {
        return write_positional(item);
    }

private:
    template <typename T>
    ValueOutputArchive& write_nvp(const boost::serialization::nvp<T>& item) {
        if (target_.is_null()) {
            target_ = Object{};
        }
        if constexpr (is_optional_v<T>) {
            if (!item.const_value().has_value() && options_.omit_null_optionals) {
                return *this;
            }
        }
        const char* key = item.name();
        target_.as_object().insert_or_assign(
            key ? std::string(key) : std::string{},
            save_to_value(item.const_value(), options_));
        return *this;
    }

    template <typename T>
    ValueOutputArchive& write_positional(const T& item) {
        if (target_.is_null()) {
            target_ = Array{};
        }
        target_.as_array().push_back(save_to_value(item, options_));
        return *this;
    }

    Value& target_;
    ToValueOptions options_;
};

/**
 * @brief Boost.Serialization-compatible input archive that deserializes from a config::Value.
 */
class ValueInputArchive {
public:
    using is_saving = std::false_type;
    using is_loading = std::true_type;

    ValueInputArchive(const Value& source, const FromValueOptions& options, std::string path) noexcept
        : source_(source)
        , options_(options)
        , path_(std::move(path)) {}

    template <typename T>
    ValueInputArchive& operator&(const boost::serialization::nvp<T>& item) {
        return read_nvp(item);
    }

    template <typename T>
    ValueInputArchive& operator>>(const boost::serialization::nvp<T>& item) {
        return read_nvp(item);
    }

    template <typename T>
        requires (!is_nvp_v<T>)
    ValueInputArchive& operator&(T& item) {
        return read_positional(item);
    }

    template <typename T>
        requires (!is_nvp_v<T>)
    ValueInputArchive& operator>>(T& item) {
        return read_positional(item);
    }

    [[nodiscard]] const std::optional<Error>& error() const noexcept { return error_; }
    [[nodiscard]] std::optional<Error>& error() noexcept { return error_; }

private:
    template <typename T>
    ValueInputArchive& read_nvp(const boost::serialization::nvp<T>& item) {
        if (error_) {
            return *this;
        }

        const auto* obj = source_.get_if<Object>();
        if (!obj) {
            error_ = Error{
                .code = Error::Code::TypeError,
                .message = "Expected an Object when deserializing named fields",
                .path = path_,
            };
            return *this;
        }

        const std::string_view key = item.name() ? std::string_view(item.name()) : std::string_view{};
        const std::string field_path = join_member_path(path_, key);
        const auto it = obj->find(key);

        if constexpr (is_optional_v<T>) {
            if (it == obj->end() || it->second.is_null()) {
                item.value().reset();
                return *this;
            }
            if (auto res = load_from_value(it->second, item.value(), options_, field_path); !res) {
                error_ = std::move(res.error());
            }
            return *this;
        } else {
            if (it == obj->end()) {
                if (!options_.allow_missing_fields) {
                    error_ = Error{
                        .code = Error::Code::InvalidStructure,
                        .message = "Missing required field",
                        .path = field_path,
                    };
                }
                return *this;
            }
            if (auto res = load_from_value(it->second, item.value(), options_, field_path); !res) {
                error_ = std::move(res.error());
            }
            return *this;
        }
    }

    template <typename T>
    ValueInputArchive& read_positional(T& item) {
        if (error_) {
            return *this;
        }

        const auto* arr = source_.get_if<Array>();
        if (!arr) {
            error_ = Error{
                .code = Error::Code::TypeError,
                .message = "Expected an Array when deserializing positional fields",
                .path = path_,
            };
            return *this;
        }

        const std::string elem_path = join_elem_path(path_, next_index_);
        if (next_index_ >= arr->size()) {
            error_ = Error{
                .code = Error::Code::InvalidStructure,
                .message = "Not enough array elements for positional field",
                .path = elem_path,
            };
            return *this;
        }

        if (auto res = load_from_value((*arr)[next_index_], item, options_, elem_path); !res) {
            error_ = std::move(res.error());
        }
        ++next_index_;
        return *this;
    }

    const Value& source_;
    FromValueOptions options_;
    std::string path_;
    std::size_t next_index_ = 0;
    std::optional<Error> error_{};
};

template <typename T>
[[nodiscard]] Value save_to_value(const T& obj, const ToValueOptions& options) {
    using U = std::remove_cvref_t<T>;

    if constexpr (std::is_same_v<U, Value>) {
        return obj;
    } else if constexpr (std::is_same_v<U, Null> || std::is_same_v<U, Object> ||
                         std::is_same_v<U, Array> || std::is_same_v<U, String>) {
        return Value{obj};
    } else if constexpr (std::is_same_v<U, bool>) {
        return Value{obj};
    } else if constexpr (std::is_integral_v<U>) {
        return Value{static_cast<std::int64_t>(obj)};
    } else if constexpr (std::is_floating_point_v<U>) {
        return Value{static_cast<double>(obj)};
    } else if constexpr (std::is_enum_v<U>) {
        return Value{static_cast<std::int64_t>(static_cast<std::underlying_type_t<U>>(obj))};
    } else if constexpr (std::is_same_v<U, std::string> || std::is_same_v<U, std::string_view>) {
        return Value{String(obj)};
    } else if constexpr (is_optional_v<U>) {
        if (!obj.has_value()) {
            return Value{Null{}};
        }
        return save_to_value(*obj, options);
    } else if constexpr (is_sequence_container_v<U> || is_std_array_v<U> || is_set_container_v<U>) {
        Array arr;
        arr.reserve(obj.size());
        for (const auto& elem : obj) {
            if constexpr (std::is_same_v<typename U::value_type, bool>) {
                arr.push_back(Value{static_cast<bool>(elem)});
            } else {
                arr.push_back(save_to_value(elem, options));
            }
        }
        return Value{std::move(arr)};
    } else if constexpr (is_string_map_v<U>) {
        Object map_obj;
        for (const auto& [k, v] : obj) {
            map_obj.insert_or_assign(k, save_to_value(v, options));
        }
        return Value{std::move(map_obj)};
    } else if constexpr (is_pair_v<U>) {
        Array arr;
        arr.reserve(2);
        arr.push_back(save_to_value(obj.first, options));
        arr.push_back(save_to_value(obj.second, options));
        return Value{std::move(arr)};
    } else if constexpr (HasMemberSerialize<U, ValueOutputArchive>) {
        Value result;
        ValueOutputArchive ar(result, options);
        const_cast<U&>(obj).serialize(ar, 0U);
        if (result.is_null()) {
            result = Object{};
        }
        return result;
    } else if constexpr (HasAdlSerialize<U, ValueOutputArchive>) {
        Value result;
        ValueOutputArchive ar(result, options);
        serialize(ar, const_cast<U&>(obj), 0U);
        if (result.is_null()) {
            result = Object{};
        }
        return result;
    } else {
        static_assert(
            HasMemberSerialize<U, ValueOutputArchive> || HasAdlSerialize<U, ValueOutputArchive>,
            "Type T is not supported by config::to_value: provide a public serialize(Archive&, unsigned int) method or free function");
        return Value{};
    }
}

template <typename T>
[[nodiscard]] std::expected<void, Error> load_from_value(
    const Value& value,
    T& out,
    const FromValueOptions& options,
    const std::string& path) {
    using U = std::remove_cvref_t<T>;

    if constexpr (std::is_same_v<U, Value>) {
        out = value;
        return {};
    } else if constexpr (std::is_same_v<U, Null>) {
        if (!value.is_null()) {
            return std::unexpected(Error{
                .code = Error::Code::TypeError,
                .message = "Expected null value",
                .path = path,
            });
        }
        out = Null{};
        return {};
    } else if constexpr (std::is_same_v<U, Object>) {
        if (const auto* obj = value.get_if<Object>()) {
            out = *obj;
            return {};
        }
        return std::unexpected(Error{
            .code = Error::Code::TypeError,
            .message = "Expected Object value",
            .path = path,
        });
    } else if constexpr (std::is_same_v<U, Array>) {
        if (const auto* arr = value.get_if<Array>()) {
            out = *arr;
            return {};
        }
        return std::unexpected(Error{
            .code = Error::Code::TypeError,
            .message = "Expected Array value",
            .path = path,
        });
    } else if constexpr (std::is_same_v<U, String>) {
        if (const auto* s = value.get_if<String>()) {
            out = *s;
            return {};
        }
        if (options.lenient_scalars) {
            if (auto s = value.to_string()) {
                out = String(std::move(*s));
                return {};
            }
        }
        return std::unexpected(Error{
            .code = Error::Code::TypeError,
            .message = "Expected String value",
            .path = path,
        });
    } else if constexpr (std::is_same_v<U, std::string>) {
        if (const auto* s = value.get_if<String>()) {
            out = s->underlying();
            return {};
        }
        if (options.lenient_scalars) {
            if (auto s = value.to_string()) {
                out = std::move(*s);
                return {};
            }
        }
        return std::unexpected(Error{
            .code = Error::Code::TypeError,
            .message = "Expected String value",
            .path = path,
        });
    } else if constexpr (std::is_same_v<U, bool>) {
        if (const auto* b = value.get_if<bool>()) {
            out = *b;
            return {};
        }
        if (options.lenient_scalars) {
            if (auto b = value.to_bool()) {
                out = *b;
                return {};
            }
        }
        return std::unexpected(Error{
            .code = Error::Code::TypeError,
            .message = "Expected bool value",
            .path = path,
        });
    } else if constexpr (std::is_integral_v<U>) {
        std::optional<std::int64_t> parsed;
        if (const auto* i = value.get_if<std::int64_t>()) {
            parsed = *i;
        } else if (options.lenient_scalars) {
            parsed = value.to_int();
        }
        if (!parsed) {
            return std::unexpected(Error{
                .code = Error::Code::TypeError,
                .message = "Expected integer value",
                .path = path,
            });
        }
        if (!std::in_range<U>(*parsed)) {
            return std::unexpected(Error{
                .code = Error::Code::TypeError,
                .message = "Integer value out of range for target type",
                .path = path,
            });
        }
        out = static_cast<U>(*parsed);
        return {};
    } else if constexpr (std::is_floating_point_v<U>) {
        if (value.is_number()) {
            out = static_cast<U>(value.as_number());
            return {};
        }
        if (options.lenient_scalars) {
            if (auto num = value.to_number()) {
                out = static_cast<U>(*num);
                return {};
            }
        }
        return std::unexpected(Error{
            .code = Error::Code::TypeError,
            .message = "Expected numeric value",
            .path = path,
        });
    } else if constexpr (std::is_enum_v<U>) {
        using Underlying = std::underlying_type_t<U>;
        Underlying raw{};
        if (auto res = load_from_value(value, raw, options, path); !res) {
            return res;
        }
        out = static_cast<U>(raw);
        return {};
    } else if constexpr (is_optional_v<U>) {
        if (value.is_null()) {
            out.reset();
            return {};
        }
        typename U::value_type inner{};
        if (auto res = load_from_value(value, inner, options, path); !res) {
            return res;
        }
        out = std::move(inner);
        return {};
    } else if constexpr (is_sequence_container_v<U>) {
        const auto* arr = value.get_if<Array>();
        if (!arr) {
            return std::unexpected(Error{
                .code = Error::Code::TypeError,
                .message = "Expected Array value",
                .path = path,
            });
        }
        U result;
        if constexpr (requires { result.reserve(arr->size()); }) {
            result.reserve(arr->size());
        }
        for (std::size_t i = 0; i < arr->size(); ++i) {
            typename U::value_type elem{};
            if (auto res = load_from_value((*arr)[i], elem, options, join_elem_path(path, i)); !res) {
                return res;
            }
            result.push_back(std::move(elem));
        }
        out = std::move(result);
        return {};
    } else if constexpr (is_std_array_v<U>) {
        const auto* arr = value.get_if<Array>();
        if (!arr) {
            return std::unexpected(Error{
                .code = Error::Code::TypeError,
                .message = "Expected Array value",
                .path = path,
            });
        }
        if (arr->size() != out.size()) {
            return std::unexpected(Error{
                .code = Error::Code::InvalidStructure,
                .message = "Array size mismatch for std::array (expected " +
                           std::to_string(out.size()) + ", got " + std::to_string(arr->size()) + ")",
                .path = path,
            });
        }
        U result{};
        for (std::size_t i = 0; i < arr->size(); ++i) {
            if (auto res = load_from_value((*arr)[i], result[i], options, join_elem_path(path, i)); !res) {
                return res;
            }
        }
        out = std::move(result);
        return {};
    } else if constexpr (is_set_container_v<U>) {
        const auto* arr = value.get_if<Array>();
        if (!arr) {
            return std::unexpected(Error{
                .code = Error::Code::TypeError,
                .message = "Expected Array value",
                .path = path,
            });
        }
        U result;
        for (std::size_t i = 0; i < arr->size(); ++i) {
            typename U::value_type elem{};
            if (auto res = load_from_value((*arr)[i], elem, options, join_elem_path(path, i)); !res) {
                return res;
            }
            result.insert(std::move(elem));
        }
        out = std::move(result);
        return {};
    } else if constexpr (is_string_map_v<U>) {
        const auto* obj = value.get_if<Object>();
        if (!obj) {
            return std::unexpected(Error{
                .code = Error::Code::TypeError,
                .message = "Expected Object value for map",
                .path = path,
            });
        }
        U result;
        for (const auto& [k, v] : *obj) {
            typename U::mapped_type mapped{};
            if (auto res = load_from_value(v, mapped, options, join_member_path(path, k)); !res) {
                return res;
            }
            result.insert_or_assign(k, std::move(mapped));
        }
        out = std::move(result);
        return {};
    } else if constexpr (is_pair_v<U>) {
        const auto* arr = value.get_if<Array>();
        if (!arr || arr->size() != 2) {
            return std::unexpected(Error{
                .code = Error::Code::InvalidStructure,
                .message = "Expected 2-element Array for std::pair",
                .path = path,
            });
        }
        U result{};
        if (auto res = load_from_value((*arr)[0], result.first, options, join_elem_path(path, 0)); !res) {
            return res;
        }
        if (auto res = load_from_value((*arr)[1], result.second, options, join_elem_path(path, 1)); !res) {
            return res;
        }
        out = std::move(result);
        return {};
    } else if constexpr (HasMemberSerialize<U, ValueInputArchive>) {
        ValueInputArchive ar(value, options, path);
        out.serialize(ar, 0U);
        if (ar.error()) {
            return std::unexpected(std::move(*ar.error()));
        }
        return {};
    } else if constexpr (HasAdlSerialize<U, ValueInputArchive>) {
        ValueInputArchive ar(value, options, path);
        serialize(ar, out, 0U);
        if (ar.error()) {
            return std::unexpected(std::move(*ar.error()));
        }
        return {};
    } else {
        static_assert(
            HasMemberSerialize<U, ValueInputArchive> || HasAdlSerialize<U, ValueInputArchive>,
            "Type T is not supported by config::from_value: provide a public serialize(Archive&, unsigned int) method or free function");
        return {};
    }
}

} // namespace detail

/**
 * @brief Serializes a Boost.Serialization-compatible struct or standard C++ value into a config::Value.
 *
 * Supports scalars, enums, std::string, std::optional, sequence/set containers, std::array,
 * std::pair, string-keyed std::map/std::unordered_map, and user structs with a public
 * `serialize(Archive&, unsigned int)` member or ADL free function using `BOOST_NVP`
 * or `boost::make_nvp`.
 *
 * @tparam T Source C++ type.
 * @param obj Object to serialize.
 * @param options Optional serialization settings (e.g. omit_null_optionals).
 * @return Constructed config::Value tree.
 */
template <typename T>
[[nodiscard]] Value to_value(const T& obj, const ToValueOptions& options = {}) {
    return detail::save_to_value(obj, options);
}

/**
 * @brief Deserializes a config::Value into an existing C++ object or Boost.Serialization-compatible struct.
 *
 * Existing field values in @p out are preserved as defaults for missing keys when
 * `options.allow_missing_fields` is true (default).
 *
 * @tparam T Destination C++ type.
 * @param value Source config::Value tree.
 * @param out Destination object to populate.
 * @param options Optional deserialization settings (allow_missing_fields, lenient_scalars).
 * @return Empty expected on success, or an Error with dotted/indexed path on mismatch/missing field.
 */
template <typename T>
[[nodiscard]] std::expected<void, Error> from_value(
    const Value& value,
    T& out,
    const FromValueOptions& options = {}) {
    return detail::load_from_value(value, out, options, {});
}

/**
 * @brief Constructs a default-initialized @p T and deserializes @p value into it.
 *
 * @tparam T Default-initializable destination C++ type.
 * @param value Source config::Value tree.
 * @param options Optional deserialization settings.
 * @return Populated @p T on success, or an Error describing the failure and field path.
 */
template <std::default_initializable T>
[[nodiscard]] std::expected<T, Error> from_value(
    const Value& value,
    const FromValueOptions& options = {}) {
    T out{};
    if (auto res = detail::load_from_value(value, out, options, {}); !res) {
        return std::unexpected(std::move(res.error()));
    }
    return out;
}

} // namespace config
