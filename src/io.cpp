#include "config/io.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace config {

namespace {

std::string to_lower_ascii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return s;
}

std::string_view format_name(Format fmt) noexcept {
    switch (fmt) {
        case Format::Yaml:      return "YAML";
        case Format::Json:      return "JSON";
        case Format::Libconfig: return "libconfig";
        case Format::Toml:      return "TOML";
    }
    return "unknown";
}

[[maybe_unused]] Error make_disabled_error(Format fmt, const std::string& path = {}) {
    return Error{
        .code = Error::Code::UnsupportedValue,
        .message = std::string(format_name(fmt)) + " support is not enabled in this build",
        .path = path,
    };
}

#if CONFIG_HAS_TOML
TomlNullPolicy to_toml_null_policy(NullPolicy policy) noexcept {
    switch (policy) {
        case NullPolicy::Error:       return TomlNullPolicy::Error;
        case NullPolicy::Skip:        return TomlNullPolicy::Skip;
        case NullPolicy::EmptyString: return TomlNullPolicy::EmptyString;
    }
    return TomlNullPolicy::Error;
}
#endif

#if CONFIG_HAS_LIBCONFIG
LibconfigNullPolicy to_libconfig_null_policy(NullPolicy policy) noexcept {
    switch (policy) {
        case NullPolicy::Error:       return LibconfigNullPolicy::Error;
        case NullPolicy::Skip:        return LibconfigNullPolicy::Skip;
        case NullPolicy::EmptyString: return LibconfigNullPolicy::EmptyString;
    }
    return LibconfigNullPolicy::Error;
}
#endif

bool is_acceptable_yaml_fallback(const Value& value, const AutoReadOptions& options) noexcept {
    if (options.allow_yaml_scalar_fallback) {
        return true;
    }
    return value.is_object() || value.is_array() || value.is_null();
}

std::expected<Value, Error> parse_with_format(std::string_view content, Format fmt) {
    (void)content;
    switch (fmt) {
        case Format::Yaml:
        case Format::Json:
#if CONFIG_HAS_YAML
            return parse_yaml(content);
#else
            return std::unexpected(make_disabled_error(fmt));
#endif
        case Format::Libconfig:
#if CONFIG_HAS_LIBCONFIG
            return parse_libconfig(content);
#else
            return std::unexpected(make_disabled_error(fmt));
#endif
        case Format::Toml:
#if CONFIG_HAS_TOML
            return parse_toml(content);
#else
            return std::unexpected(make_disabled_error(fmt));
#endif
    }
    return std::unexpected(Error{
        .code = Error::Code::UnsupportedValue,
        .message = "Unknown configuration format",
    });
}

Error combine_errors(
    const std::vector<std::pair<Format, Error>>& failures,
    const std::string& path) {
    if (failures.empty()) {
        return Error{
            .code = Error::Code::UnsupportedValue,
            .message = "No configuration format backends are enabled in this build",
            .path = path,
        };
    }

    std::ostringstream oss;
    oss << "Failed to parse configuration as any supported format (";
    for (std::size_t i = 0; i < failures.size(); ++i) {
        if (i > 0) {
            oss << "; ";
        }
        oss << format_name(failures[i].first) << ": " << failures[i].second.message;
    }
    oss << ')';

    return Error{
        .code = Error::Code::Parse,
        .message = oss.str(),
        .path = path,
    };
}

constexpr std::array<Format, 3> kProbeOrder = {
    Format::Toml,
    Format::Libconfig,
    Format::Yaml,
};

} // namespace

bool is_format_supported(Format format) noexcept {
    switch (format) {
        case Format::Yaml:
        case Format::Json:      return CONFIG_HAS_YAML != 0;
        case Format::Libconfig: return CONFIG_HAS_LIBCONFIG != 0;
        case Format::Toml:      return CONFIG_HAS_TOML != 0;
    }
    return false;
}

std::optional<Format> detect_format(const std::filesystem::path& path) {
    const std::string ext = to_lower_ascii(path.extension().string());

    if (ext == ".yaml" || ext == ".yml") {
        return Format::Yaml;
    }
    if (ext == ".json") {
        return Format::Json;
    }
    if (ext == ".toml") {
        return Format::Toml;
    }
    if (ext == ".cfg" || ext == ".conf" || ext == ".config" || ext == ".libconfig" || ext == ".ini") {
        return Format::Libconfig;
    }
    return std::nullopt;
}

std::expected<Value, Error> read_file(
    const std::filesystem::path& path,
    Format format) {
    switch (format) {
        case Format::Yaml:
        case Format::Json:
#if CONFIG_HAS_YAML
            return read_yaml_file(path);
#else
            return std::unexpected(make_disabled_error(format, path.string()));
#endif
        case Format::Libconfig:
#if CONFIG_HAS_LIBCONFIG
            return read_libconfig_file(path);
#else
            return std::unexpected(make_disabled_error(format, path.string()));
#endif
        case Format::Toml:
#if CONFIG_HAS_TOML
            return read_toml_file(path);
#else
            return std::unexpected(make_disabled_error(format, path.string()));
#endif
    }
    return std::unexpected(Error{
        .code = Error::Code::UnsupportedValue,
        .message = "Unknown configuration format",
        .path = path.string(),
    });
}

std::expected<Value, Error> read_file(
    const std::filesystem::path& path,
    const AutoReadOptions& options) {
    const std::string path_str = path.string();

    std::error_code ec;
    if (std::filesystem::is_directory(path, ec)) {
        return std::unexpected(Error{
            .code = Error::Code::FileIO,
            .message = "Path is a directory, not a file",
            .path = path_str,
        });
    }

    {
        std::ifstream probe(path, std::ios::binary);
        if (!probe) {
            return std::unexpected(Error{
                .code = Error::Code::FileIO,
                .message = "Failed to open configuration file for reading",
                .path = path_str,
            });
        }
    }

    std::vector<std::pair<Format, Error>> failures;
    const auto detected = detect_format(path);

    if (detected) {
        auto result = read_file(path, *detected);
        if (result) {
            return result;
        }
        if (options.strict_extension || result.error().code == Error::Code::FileIO) {
            return result;
        }
        failures.emplace_back(*detected, std::move(result.error()));
    }

    for (Format fmt : kProbeOrder) {
        const bool already_tried =
            detected && (fmt == *detected || (*detected == Format::Json && fmt == Format::Yaml));
        if (already_tried || !is_format_supported(fmt)) {
            continue;
        }

        auto result = read_file(path, fmt);
        if (result) {
            if (fmt == Format::Yaml && !is_acceptable_yaml_fallback(*result, options)) {
                failures.emplace_back(fmt, Error{
                    .code = Error::Code::Parse,
                    .message = "parsed only as a bare scalar",
                    .path = path_str,
                });
                continue;
            }
            return result;
        }

        if (result.error().code == Error::Code::FileIO) {
            return result;
        }
        failures.emplace_back(fmt, std::move(result.error()));
    }

    return std::unexpected(combine_errors(failures, path_str));
}

std::expected<Value, Error> parse_any(
    std::string_view content,
    const AutoReadOptions& options) {
    std::vector<std::pair<Format, Error>> failures;

    for (Format fmt : kProbeOrder) {
        if (!is_format_supported(fmt)) {
            continue;
        }

        auto result = parse_with_format(content, fmt);
        if (result) {
            if (fmt == Format::Yaml && !is_acceptable_yaml_fallback(*result, options)) {
                failures.emplace_back(fmt, Error{
                    .code = Error::Code::Parse,
                    .message = "parsed only as a bare scalar",
                });
                continue;
            }
            return result;
        }
        failures.emplace_back(fmt, std::move(result.error()));
    }

    return std::unexpected(combine_errors(failures, {}));
}

std::expected<std::string, Error> dump(
    const Value& value,
    Format format,
    const WriteOptions& options) {
    (void)value;
    (void)options;
    switch (format) {
        case Format::Yaml:
#if CONFIG_HAS_YAML
            return dump_yaml(value, YamlWriteOptions{
                .indent = options.indent,
                .json = false,
                .flow_seq_max_len = options.flow_seq_max_len,
                .flow_map_max_len = options.flow_map_max_len,
                .flow_max_width = options.flow_max_width,
            });
#else
            return std::unexpected(make_disabled_error(format));
#endif
        case Format::Json:
#if CONFIG_HAS_YAML
            return dump_json(value, JsonWriteOptions{
                .indent = options.indent,
            });
#else
            return std::unexpected(make_disabled_error(format));
#endif
        case Format::Toml:
#if CONFIG_HAS_TOML
            return dump_toml(value, TomlWriteOptions{
                .null_policy = to_toml_null_policy(options.null_policy),
            });
#else
            return std::unexpected(make_disabled_error(format));
#endif
        case Format::Libconfig:
#if CONFIG_HAS_LIBCONFIG
            return dump_libconfig(value, LibconfigWriteOptions{
                .null_policy = to_libconfig_null_policy(options.null_policy),
                .tab_width = static_cast<unsigned short>(std::min<std::size_t>(options.indent, 15U)),
                .float_precision = options.float_precision,
            });
#else
            return std::unexpected(make_disabled_error(format));
#endif
    }

    return std::unexpected(Error{
        .code = Error::Code::UnsupportedValue,
        .message = "Unknown configuration format",
    });
}

std::expected<void, Error> write_file(
    const std::filesystem::path& path,
    const Value& value,
    const WriteOptions& options) {
    (void)value;
    const auto target_fmt = options.format ? options.format : detect_format(path);
    if (!target_fmt) {
        return std::unexpected(Error{
            .code = Error::Code::InvalidStructure,
            .message = "Cannot infer output format from file extension '" +
                       path.extension().string() + "'; specify format explicitly",
            .path = path.string(),
        });
    }

    switch (*target_fmt) {
        case Format::Yaml:
#if CONFIG_HAS_YAML
            return write_yaml_file(path, value, YamlWriteOptions{
                .indent = options.indent,
                .json = false,
                .flow_seq_max_len = options.flow_seq_max_len,
                .flow_map_max_len = options.flow_map_max_len,
                .flow_max_width = options.flow_max_width,
            });
#else
            return std::unexpected(make_disabled_error(*target_fmt, path.string()));
#endif
        case Format::Json:
#if CONFIG_HAS_YAML
            return write_json_file(path, value, JsonWriteOptions{
                .indent = options.indent,
            });
#else
            return std::unexpected(make_disabled_error(*target_fmt, path.string()));
#endif
        case Format::Toml:
#if CONFIG_HAS_TOML
            return write_toml_file(path, value, TomlWriteOptions{
                .null_policy = to_toml_null_policy(options.null_policy),
            });
#else
            return std::unexpected(make_disabled_error(*target_fmt, path.string()));
#endif
        case Format::Libconfig:
#if CONFIG_HAS_LIBCONFIG
            return write_libconfig_file(path, value, LibconfigWriteOptions{
                .null_policy = to_libconfig_null_policy(options.null_policy),
                .tab_width = static_cast<unsigned short>(std::min<std::size_t>(options.indent, 15U)),
                .float_precision = options.float_precision,
            });
#else
            return std::unexpected(make_disabled_error(*target_fmt, path.string()));
#endif
    }

    return std::unexpected(Error{
        .code = Error::Code::UnsupportedValue,
        .message = "Unknown configuration format",
        .path = path.string(),
    });
}

std::expected<void, Error> write_file(
    const std::filesystem::path& path,
    const Value& value,
    Format format,
    WriteOptions options) {
    options.format = format;
    return write_file(path, value, options);
}

} // namespace config
