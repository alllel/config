#include "config/config.hpp"

#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#include <pybind11/stl/filesystem.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace py = pybind11;

namespace {

constexpr int kMaxNestingDepth = 256;

class ConfigError : public std::runtime_error {
public:
    explicit ConfigError(const config::Error& err)
        : std::runtime_error(err.format()) {}

    explicit ConfigError(const std::string& msg)
        : std::runtime_error(msg) {}
};

#if CONFIG_HAS_TOML
config::TomlNullPolicy to_toml_null_policy(config::NullPolicy policy) noexcept {
    switch (policy) {
        case config::NullPolicy::Error:       return config::TomlNullPolicy::Error;
        case config::NullPolicy::Skip:        return config::TomlNullPolicy::Skip;
        case config::NullPolicy::EmptyString: return config::TomlNullPolicy::EmptyString;
    }
    return config::TomlNullPolicy::Error;
}
#endif

#if CONFIG_HAS_LIBCONFIG
config::LibconfigNullPolicy to_libconfig_null_policy(config::NullPolicy policy) noexcept {
    switch (policy) {
        case config::NullPolicy::Error:       return config::LibconfigNullPolicy::Error;
        case config::NullPolicy::Skip:        return config::LibconfigNullPolicy::Skip;
        case config::NullPolicy::EmptyString: return config::LibconfigNullPolicy::EmptyString;
    }
    return config::LibconfigNullPolicy::Error;
}
#endif

template <typename T>
T unwrap_or_throw(std::expected<T, config::Error>&& result) {
    if (!result) {
        throw ConfigError(result.error());
    }
    return std::move(*result);
}

void unwrap_or_throw(std::expected<void, config::Error>&& result) {
    if (!result) {
        throw ConfigError(result.error());
    }
}

py::object value_to_py(const config::Value& value) {
    return value.visit(config::Overloaded{
        [](config::Null) -> py::object {
            return py::none();
        },
        [](bool b) -> py::object {
            return py::bool_(b);
        },
        [](std::int64_t i) -> py::object {
            return py::int_(i);
        },
        [](double d) -> py::object {
            return py::float_(d);
        },
        [](const config::String& s) -> py::object {
            return py::str(s.underlying());
        },
        [](const config::Array& arr) -> py::object {
            py::list out;
            for (const auto& elem : arr) {
                out.append(value_to_py(elem));
            }
            return out;
        },
        [](const config::Object& obj) -> py::object {
            py::dict out;
            for (const auto& [k, v] : obj) {
                out[py::str(k)] = value_to_py(v);
            }
            return out;
        },
    });
}

config::Value py_to_value(py::handle obj, int depth = 0) {
    if (depth > kMaxNestingDepth) {
        throw py::value_error("Maximum nesting depth exceeded (possible cyclic container)");
    }

    if (obj.is_none()) {
        return config::Value{config::Null{}};
    }

    // Must check bool before int because Python's bool is a subclass of int.
    if (py::isinstance<py::bool_>(obj)) {
        return config::Value{obj.cast<bool>()};
    }

    if (py::isinstance<py::int_>(obj)) {
        int overflow = 0;
        const long long raw = PyLong_AsLongLongAndOverflow(obj.ptr(), &overflow);
        if (overflow != 0) {
            throw py::value_error("Integer value out of 64-bit signed integer range");
        }
        if (raw == -1 && PyErr_Occurred()) {
            throw py::error_already_set();
        }
        return config::Value{static_cast<std::int64_t>(raw)};
    }

    if (py::isinstance<py::float_>(obj)) {
        return config::Value{obj.cast<double>()};
    }

    if (py::isinstance<py::str>(obj)) {
        return config::Value{config::String(obj.cast<std::string>())};
    }

    if (py::isinstance<py::list>(obj) || py::isinstance<py::tuple>(obj)) {
        py::sequence seq = py::reinterpret_borrow<py::sequence>(obj);
        config::Array arr;
        arr.reserve(seq.size());
        for (py::handle item : seq) {
            arr.push_back(py_to_value(item, depth + 1));
        }
        return config::Value{std::move(arr)};
    }

    if (py::isinstance<py::dict>(obj)) {
        py::dict d = py::reinterpret_borrow<py::dict>(obj);
        config::Object map;
        for (const auto& item : d) {
            if (!py::isinstance<py::str>(item.first)) {
                throw py::type_error("Config dict keys must be str");
            }
            map.insert_or_assign(
                item.first.cast<std::string>(),
                py_to_value(item.second, depth + 1));
        }
        return config::Value{std::move(map)};
    }

    throw py::type_error(
        "Unsupported Python type for config value: " +
        std::string(py::str(py::type::of(obj))));
}

} // namespace

PYBIND11_MODULE(config_cpp, m) {
    m.doc() = "Python bindings for the C++23 config library (YAML/JSON, TOML, libconfig)";

    py::register_exception<ConfigError>(m, "ConfigError", PyExc_RuntimeError);

    py::enum_<config::Format>(m, "Format")
        .value("YAML", config::Format::Yaml)
        .value("JSON", config::Format::Json)
        .value("LIBCONFIG", config::Format::Libconfig)
        .value("TOML", config::Format::Toml);

    py::enum_<config::NullPolicy>(m, "NullPolicy")
        .value("ERROR", config::NullPolicy::Error)
        .value("SKIP", config::NullPolicy::Skip)
        .value("EMPTY_STRING", config::NullPolicy::EmptyString);

    m.attr("HAS_YAML") = py::bool_(CONFIG_HAS_YAML != 0);
    m.attr("HAS_LIBCONFIG") = py::bool_(CONFIG_HAS_LIBCONFIG != 0);
    m.attr("HAS_TOML") = py::bool_(CONFIG_HAS_TOML != 0);

    m.def("is_format_supported", &config::is_format_supported, py::arg("format"),
          "Return True if the given format backend was compiled into this build.");

    m.def("detect_format", &config::detect_format, py::arg("path"),
          "Detect configuration Format from a file extension, or return None if unrecognized.");

    m.def(
        "read_file",
        [](const std::filesystem::path& path,
           std::optional<config::Format> format,
           bool strict_extension,
           bool allow_yaml_scalar_fallback) -> py::object {
            if (format) {
                return value_to_py(unwrap_or_throw(config::read_file(path, *format)));
            }
            return value_to_py(unwrap_or_throw(config::read_file(
                path,
                config::AutoReadOptions{
                    .strict_extension = strict_extension,
                    .allow_yaml_scalar_fallback = allow_yaml_scalar_fallback,
                })));
        },
        py::arg("path"),
        py::kw_only(),
        py::arg("format") = std::nullopt,
        py::arg("strict_extension") = true,
        py::arg("allow_yaml_scalar_fallback") = false,
        "Read a configuration file (auto-detected by extension or probing) into native Python objects.");

    m.def(
        "parse_any",
        [](const std::string& content, bool allow_yaml_scalar_fallback) -> py::object {
            return value_to_py(unwrap_or_throw(config::parse_any(
                content,
                config::AutoReadOptions{
                    .strict_extension = true,
                    .allow_yaml_scalar_fallback = allow_yaml_scalar_fallback,
                })));
        },
        py::arg("content"),
        py::kw_only(),
        py::arg("allow_yaml_scalar_fallback") = false,
        "Parse a configuration string by probing enabled backends into native Python objects.");

    m.def(
        "write_file",
        [](const std::filesystem::path& path,
           py::handle data,
           std::optional<config::Format> format,
           std::size_t indent,
           std::optional<bool> json,
           std::size_t flow_seq_max_len,
           std::size_t flow_map_max_len,
           std::size_t flow_max_width,
           config::NullPolicy null_policy,
           unsigned short float_precision) {
            const config::Value val = py_to_value(data);
            std::optional<config::Format> effective_format = format;
            if (json.has_value()) {
                if (*json) {
                    if (!effective_format || *effective_format == config::Format::Yaml) {
                        effective_format = config::Format::Json;
                    }
                } else if (!effective_format && config::detect_format(path) == config::Format::Json) {
                    effective_format = config::Format::Yaml;
                }
            }

            unwrap_or_throw(config::write_file(
                path,
                val,
                config::WriteOptions{
                    .format = effective_format,
                    .indent = indent,
                    .flow_seq_max_len = flow_seq_max_len,
                    .flow_map_max_len = flow_map_max_len,
                    .flow_max_width = flow_max_width,
                    .null_policy = null_policy,
                    .float_precision = float_precision,
                }));
        },
        py::arg("path"),
        py::arg("data"),
        py::kw_only(),
        py::arg("format") = std::nullopt,
        py::arg("indent") = 2,
        py::arg("json") = std::nullopt,
        py::arg("flow_seq_max_len") = 5,
        py::arg("flow_map_max_len") = 3,
        py::arg("flow_max_width") = 80,
        py::arg("null_policy") = config::NullPolicy::Error,
        py::arg("float_precision") = 6,
        "Write native Python objects to a configuration file (format inferred from extension or explicit format=).");

    m.def(
        "dump",
        [](py::handle data,
           config::Format format,
           std::size_t indent,
           std::size_t flow_seq_max_len,
           std::size_t flow_map_max_len,
           std::size_t flow_max_width,
           config::NullPolicy null_policy,
           unsigned short float_precision) -> std::string {
            return unwrap_or_throw(config::dump(
                py_to_value(data),
                format,
                config::WriteOptions{
                    .indent = indent,
                    .flow_seq_max_len = flow_seq_max_len,
                    .flow_map_max_len = flow_map_max_len,
                    .flow_max_width = flow_max_width,
                    .null_policy = null_policy,
                    .float_precision = float_precision,
                }));
        },
        py::arg("data"),
        py::arg("format"),
        py::kw_only(),
        py::arg("indent") = 2,
        py::arg("flow_seq_max_len") = 5,
        py::arg("flow_map_max_len") = 3,
        py::arg("flow_max_width") = 80,
        py::arg("null_policy") = config::NullPolicy::Error,
        py::arg("float_precision") = 6,
        "Serialize native Python objects into a string in the specified Format.");

#if CONFIG_HAS_YAML
    m.def(
        "read_yaml_file",
        [](const std::filesystem::path& path) -> py::object {
            return value_to_py(unwrap_or_throw(config::read_yaml_file(path)));
        },
        py::arg("path"),
        "Read a YAML or JSON file into native Python objects.");

    m.def(
        "parse_yaml",
        [](const std::string& content) -> py::object {
            return value_to_py(unwrap_or_throw(config::parse_yaml(content)));
        },
        py::arg("content"),
        "Parse a YAML or JSON string into native Python objects.");

    m.def(
        "write_yaml_file",
        [](const std::filesystem::path& path,
           py::handle data,
           std::size_t indent,
           bool json,
           std::size_t flow_seq_max_len,
           std::size_t flow_map_max_len,
           std::size_t flow_max_width) {
            unwrap_or_throw(config::write_yaml_file(
                path,
                py_to_value(data),
                config::YamlWriteOptions{
                    .indent = indent,
                    .json = json,
                    .flow_seq_max_len = flow_seq_max_len,
                    .flow_map_max_len = flow_map_max_len,
                    .flow_max_width = flow_max_width,
                }));
        },
        py::arg("path"),
        py::arg("data"),
        py::kw_only(),
        py::arg("indent") = 2,
        py::arg("json") = false,
        py::arg("flow_seq_max_len") = 5,
        py::arg("flow_map_max_len") = 3,
        py::arg("flow_max_width") = 80,
        "Write native Python objects to a YAML file (or pure JSON when json=True).");

    m.def(
        "dump_yaml",
        [](py::handle data,
           std::size_t indent,
           bool json,
           std::size_t flow_seq_max_len,
           std::size_t flow_map_max_len,
           std::size_t flow_max_width) -> std::string {
            return unwrap_or_throw(config::dump_yaml(
                py_to_value(data),
                config::YamlWriteOptions{
                    .indent = indent,
                    .json = json,
                    .flow_seq_max_len = flow_seq_max_len,
                    .flow_map_max_len = flow_map_max_len,
                    .flow_max_width = flow_max_width,
                }));
        },
        py::arg("data"),
        py::kw_only(),
        py::arg("indent") = 2,
        py::arg("json") = false,
        py::arg("flow_seq_max_len") = 5,
        py::arg("flow_map_max_len") = 3,
        py::arg("flow_max_width") = 80,
        "Serialize native Python objects into a YAML string (or pure JSON when json=True).");

    m.def(
        "write_json_file",
        [](const std::filesystem::path& path, py::handle data, std::size_t indent) {
            unwrap_or_throw(config::write_json_file(
                path,
                py_to_value(data),
                config::JsonWriteOptions{.indent = indent}));
        },
        py::arg("path"),
        py::arg("data"),
        py::kw_only(),
        py::arg("indent") = 2,
        "Write native Python objects to a strict RFC 8259 JSON file (indent=0 for compact).");

    m.def(
        "dump_json",
        [](py::handle data, std::size_t indent) -> std::string {
            return unwrap_or_throw(config::dump_json(
                py_to_value(data),
                config::JsonWriteOptions{.indent = indent}));
        },
        py::arg("data"),
        py::kw_only(),
        py::arg("indent") = 2,
        "Serialize native Python objects into a strict RFC 8259 JSON string (indent=0 for compact).");
#endif

#if CONFIG_HAS_TOML
    m.def(
        "read_toml_file",
        [](const std::filesystem::path& path) -> py::object {
            return value_to_py(unwrap_or_throw(config::read_toml_file(path)));
        },
        py::arg("path"),
        "Read a TOML file into a native Python dict.");

    m.def(
        "parse_toml",
        [](const std::string& content) -> py::object {
            return value_to_py(unwrap_or_throw(config::parse_toml(content)));
        },
        py::arg("content"),
        "Parse a TOML string into a native Python dict.");

    m.def(
        "write_toml_file",
        [](const std::filesystem::path& path, py::handle data, config::NullPolicy null_policy) {
            unwrap_or_throw(config::write_toml_file(
                path,
                py_to_value(data),
                config::TomlWriteOptions{.null_policy = to_toml_null_policy(null_policy)}));
        },
        py::arg("path"),
        py::arg("data"),
        py::kw_only(),
        py::arg("null_policy") = config::NullPolicy::Error,
        "Write a native Python dict to a TOML file.");

    m.def(
        "dump_toml",
        [](py::handle data, config::NullPolicy null_policy) -> std::string {
            return unwrap_or_throw(config::dump_toml(
                py_to_value(data),
                config::TomlWriteOptions{.null_policy = to_toml_null_policy(null_policy)}));
        },
        py::arg("data"),
        py::kw_only(),
        py::arg("null_policy") = config::NullPolicy::Error,
        "Serialize a native Python dict into a TOML string.");
#endif

#if CONFIG_HAS_LIBCONFIG
    m.def(
        "read_libconfig_file",
        [](const std::filesystem::path& path) -> py::object {
            return value_to_py(unwrap_or_throw(config::read_libconfig_file(path)));
        },
        py::arg("path"),
        "Read a libconfig file into a native Python dict.");

    m.def(
        "parse_libconfig",
        [](const std::string& content) -> py::object {
            return value_to_py(unwrap_or_throw(config::parse_libconfig(content)));
        },
        py::arg("content"),
        "Parse a libconfig string into a native Python dict.");

    m.def(
        "write_libconfig_file",
        [](const std::filesystem::path& path,
           py::handle data,
           config::NullPolicy null_policy,
           unsigned short tab_width,
           unsigned short float_precision) {
            unwrap_or_throw(config::write_libconfig_file(
                path,
                py_to_value(data),
                config::LibconfigWriteOptions{
                    .null_policy = to_libconfig_null_policy(null_policy),
                    .tab_width = tab_width,
                    .float_precision = float_precision,
                }));
        },
        py::arg("path"),
        py::arg("data"),
        py::kw_only(),
        py::arg("null_policy") = config::NullPolicy::Error,
        py::arg("tab_width") = 2,
        py::arg("float_precision") = 6,
        "Write a native Python dict to a libconfig file.");

    m.def(
        "dump_libconfig",
        [](py::handle data,
           config::NullPolicy null_policy,
           unsigned short tab_width,
           unsigned short float_precision) -> std::string {
            return unwrap_or_throw(config::dump_libconfig(
                py_to_value(data),
                config::LibconfigWriteOptions{
                    .null_policy = to_libconfig_null_policy(null_policy),
                    .tab_width = tab_width,
                    .float_precision = float_precision,
                }));
        },
        py::arg("data"),
        py::kw_only(),
        py::arg("null_policy") = config::NullPolicy::Error,
        py::arg("tab_width") = 2,
        py::arg("float_precision") = 6,
        "Serialize a native Python dict into a libconfig string.");
#endif
}
