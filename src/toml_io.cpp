#include "config/toml_io.hpp"

#include <toml++/toml.hpp>

#include <cstdint>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>

namespace config {

namespace {

Value from_toml_node(const toml::node& node);

Object from_toml_table(const toml::table& tbl) {
    Object obj;
    for (const auto& [key, val] : tbl) {
        obj.insert_or_assign(std::string(key.str()), from_toml_node(val));
    }
    return obj;
}

Array from_toml_array(const toml::array& arr) {
    Array out;
    out.reserve(arr.size());
    for (const auto& elem : arr) {
        out.push_back(from_toml_node(elem));
    }
    return out;
}

Value from_toml_node(const toml::node& node) {
    return node.visit([](const auto& el) -> Value {
        using T = std::remove_cvref_t<decltype(el)>;

        if constexpr (std::is_same_v<T, toml::table>) {
            return Value{from_toml_table(el)};
        } else if constexpr (std::is_same_v<T, toml::array>) {
            return Value{from_toml_array(el)};
        } else if constexpr (std::is_same_v<T, toml::value<std::string>>) {
            return Value{String(el.get())};
        } else if constexpr (std::is_same_v<T, toml::value<std::int64_t>>) {
            return Value{el.get()};
        } else if constexpr (std::is_same_v<T, toml::value<double>>) {
            return Value{el.get()};
        } else if constexpr (std::is_same_v<T, toml::value<bool>>) {
            return Value{el.get()};
        } else if constexpr (std::is_same_v<T, toml::value<toml::date>> ||
                             std::is_same_v<T, toml::value<toml::time>> ||
                             std::is_same_v<T, toml::value<toml::date_time>>) {
            std::ostringstream oss;
            oss << el.get();
            return Value{String(oss.str())};
        } else {
            return Value{Null{}};
        }
    });
}

std::string join_key_path(const std::string& parent, std::string_view key) {
    if (parent.empty()) {
        return std::string(key);
    }
    return parent + "." + std::string(key);
}

std::string join_index_path(const std::string& parent, std::size_t index) {
    return parent + "[" + std::to_string(index) + "]";
}

std::expected<toml::table, Error> to_toml_table(
    const Object& obj,
    const TomlWriteOptions& options,
    const std::string& path);

std::expected<toml::array, Error> to_toml_array(
    const Array& arr,
    const TomlWriteOptions& options,
    const std::string& path) {
    toml::array out;

    for (std::size_t i = 0; i < arr.size(); ++i) {
        const auto elem_path = join_index_path(path, i);
        const Value& elem = arr[i];

        if (elem.is_null()) {
            switch (options.null_policy) {
                case TomlNullPolicy::Error:
                    return std::unexpected(Error{
                        .code = Error::Code::UnsupportedValue,
                        .message = "TOML does not support null values",
                        .path = elem_path,
                    });
                case TomlNullPolicy::Skip:
                    continue;
                case TomlNullPolicy::EmptyString:
                    out.push_back(std::string{});
                    continue;
            }
        }

        if (elem.is_bool()) {
            out.push_back(elem.as_bool());
        } else if (elem.is_int()) {
            out.push_back(elem.as_int());
        } else if (elem.is_float()) {
            out.push_back(elem.as_float());
        } else if (elem.is_string()) {
            out.push_back(elem.as_string().underlying());
        } else if (elem.is_array()) {
            auto sub = to_toml_array(elem.as_array(), options, elem_path);
            if (!sub) {
                return std::unexpected(std::move(sub.error()));
            }
            out.push_back(std::move(*sub));
        } else if (elem.is_object()) {
            auto sub = to_toml_table(elem.as_object(), options, elem_path);
            if (!sub) {
                return std::unexpected(std::move(sub.error()));
            }
            out.push_back(std::move(*sub));
        }
    }

    return out;
}

std::expected<toml::table, Error> to_toml_table(
    const Object& obj,
    const TomlWriteOptions& options,
    const std::string& path) {
    toml::table out;

    for (const auto& [key, val] : obj) {
        const auto entry_path = join_key_path(path, key);

        if (val.is_null()) {
            switch (options.null_policy) {
                case TomlNullPolicy::Error:
                    return std::unexpected(Error{
                        .code = Error::Code::UnsupportedValue,
                        .message = "TOML does not support null values",
                        .path = entry_path,
                    });
                case TomlNullPolicy::Skip:
                    continue;
                case TomlNullPolicy::EmptyString:
                    out.insert_or_assign(key, std::string{});
                    continue;
            }
        }

        if (val.is_bool()) {
            out.insert_or_assign(key, val.as_bool());
        } else if (val.is_int()) {
            out.insert_or_assign(key, val.as_int());
        } else if (val.is_float()) {
            out.insert_or_assign(key, val.as_float());
        } else if (val.is_string()) {
            out.insert_or_assign(key, val.as_string().underlying());
        } else if (val.is_array()) {
            auto sub = to_toml_array(val.as_array(), options, entry_path);
            if (!sub) {
                return std::unexpected(std::move(sub.error()));
            }
            out.insert_or_assign(key, std::move(*sub));
        } else if (val.is_object()) {
            auto sub = to_toml_table(val.as_object(), options, entry_path);
            if (!sub) {
                return std::unexpected(std::move(sub.error()));
            }
            out.insert_or_assign(key, std::move(*sub));
        }
    }

    return out;
}

Error make_parse_error(const toml::parse_error& ex, const std::string& source_path) {
    const auto& begin = ex.source().begin;
    return Error{
        .code = Error::Code::Parse,
        .message = std::string(ex.description()),
        .path = source_path,
        .line = begin.line > 0 ? static_cast<int>(begin.line) : -1,
        .column = begin.column > 0 ? static_cast<int>(begin.column) : -1,
    };
}

} // namespace

std::expected<Value, Error> read_toml_file(const std::filesystem::path& path) {
    const std::string path_str = path.string();
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::unexpected(Error{
            .code = Error::Code::FileIO,
            .message = "Failed to open TOML file for reading",
            .path = path_str,
        });
    }

    try {
        toml::table root = toml::parse(in, path_str);
        return Value{from_toml_table(root)};
    } catch (const toml::parse_error& ex) {
        return std::unexpected(make_parse_error(ex, path_str));
    }
}

std::expected<Value, Error> parse_toml(std::string_view content) {
    try {
        toml::table root = toml::parse(content);
        return Value{from_toml_table(root)};
    } catch (const toml::parse_error& ex) {
        return std::unexpected(make_parse_error(ex, {}));
    }
}

std::expected<std::string, Error> dump_toml(
    const Value& value,
    const TomlWriteOptions& options) {
    if (!value.is_object()) {
        return std::unexpected(Error{
            .code = Error::Code::InvalidStructure,
            .message = "TOML root value must be an Object",
        });
    }

    auto tbl = to_toml_table(value.as_object(), options, {});
    if (!tbl) {
        return std::unexpected(std::move(tbl.error()));
    }

    std::ostringstream oss;
    oss << *tbl;
    std::string out = oss.str();
    if (!out.empty() && out.back() != '\n') {
        out.push_back('\n');
    }
    return out;
}

std::expected<void, Error> write_toml_file(
    const std::filesystem::path& path,
    const Value& value,
    const TomlWriteOptions& options) {
    auto toml_text = dump_toml(value, options);
    if (!toml_text) {
        return std::unexpected(std::move(toml_text.error()));
    }

    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return std::unexpected(Error{
            .code = Error::Code::FileIO,
            .message = "Failed to open TOML file for writing",
            .path = path.string(),
        });
    }

    out.write(toml_text->data(), static_cast<std::streamsize>(toml_text->size()));
    if (!out) {
        return std::unexpected(Error{
            .code = Error::Code::FileIO,
            .message = "Failed to write TOML data to file",
            .path = path.string(),
        });
    }

    return {};
}

} // namespace config
