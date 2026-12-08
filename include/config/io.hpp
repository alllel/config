#pragma once

#include "config/features.hpp"
#include "config/libconfig_io.hpp"
#include "config/toml_io.hpp"
#include "config/value.hpp"
#include "config/yaml_io.hpp"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace config {

/**
 * @brief Supported configuration serialization formats.
 */
enum class Format {
    Yaml,      ///< YAML format.
    Json,      ///< Strict RFC 8259 JSON format (read via YAML backend, written as pure JSON).
    Libconfig, ///< libconfig format.
    Toml,      ///< TOML 1.0 format.
};

/**
 * @brief Controls how Null values are handled when writing formats without native null (TOML, libconfig).
 */
enum class NullPolicy {
    Error,       ///< Fail with Error::Code::UnsupportedValue if Null is encountered.
    Skip,        ///< Omit Null entries from Objects and Null elements from Arrays.
    EmptyString, ///< Serialize Null as an empty string "".
};

/**
 * @brief Options controlling automatic format detection when reading configuration files or strings.
 */
struct AutoReadOptions {
    /**
     * @brief Controls whether a recognized file extension restricts parsing to that format alone.
     *
     * When true (default), a recognized extension (e.g. `.yaml`, `.json`, `.toml`, `.cfg`) only tries
     * the corresponding parser so syntax errors are reported accurately. When false, remaining
     * formats are tried as fallbacks if the extension's parser fails.
     */
    bool strict_extension = true;

    /**
     * @brief Controls whether YAML fallback probing accepts bare scalar documents.
     *
     * YAML parses arbitrary text without structural delimiters as a plain string scalar.
     * Leaving this false (default) ensures malformed TOML or libconfig inputs fail during
     * format probing instead of being silently accepted as a single YAML string.
     */
    bool allow_yaml_scalar_fallback = false;
};

/**
 * @brief Unified formatting and format-selection options for write_file() and dump().
 */
struct WriteOptions {
    /// Target format. When std::nullopt, write_file() infers the format from the file extension.
    std::optional<Format> format = std::nullopt;

    /// Indentation width in spaces (used by YAML, JSON where 0 = compact, and libconfig tab_width).
    std::size_t indent = 2;

    /// YAML flow-style limits (ignored for non-YAML formats).
    std::size_t flow_seq_max_len = 5;
    std::size_t flow_map_max_len = 3;
    std::size_t flow_max_width = 80;

    /// Null-handling policy for formats without native null (TOML and libconfig).
    NullPolicy null_policy = NullPolicy::Error;

    /// Significant digits for floating-point values in libconfig output.
    unsigned short float_precision = 6;
};

/**
 * @brief Returns whether support for @p format was compiled into this build.
 *
 * Depends on which optional dependencies (`yaml-cpp`, `libconfig++`, `toml++`) were
 * detected or enabled at CMake configure time.
 */
[[nodiscard]] bool is_format_supported(Format format) noexcept;

/**
 * @brief Infers a configuration Format from a file's extension (case-insensitive).
 *
 * Recognized extensions:
 * - `.yaml`, `.yml` -> Format::Yaml
 * - `.json` -> Format::Json
 * - `.toml` -> Format::Toml
 * - `.cfg`, `.conf`, `.config`, `.libconfig`, `.ini` -> Format::Libconfig
 *
 * @param path File path whose extension is inspected.
 * @return Detected Format, or std::nullopt if the extension is absent or unrecognized.
 */
[[nodiscard]] std::optional<Format> detect_format(const std::filesystem::path& path);

/**
 * @brief Reads a configuration file using an explicitly specified Format.
 *
 * @param path Path to the configuration file.
 * @param format Format parser to use.
 * @return Parsed Value on success, or an Error from the chosen format parser.
 */
[[nodiscard]] std::expected<Value, Error> read_file(
    const std::filesystem::path& path,
    Format format);

/**
 * @brief Reads a configuration file by detecting its format from the extension or probing all formats.
 *
 * If the file cannot be opened, returns Error::Code::FileIO immediately without probing parsers.
 * If the extension is recognized via detect_format(), that parser is tried first; if the extension
 * is unrecognized (or @p options.strict_extension is false), remaining formats are tried in
 * strictness order (TOML, libconfig, YAML).
 *
 * @param path Path to the configuration file.
 * @param options Optional auto-detection and fallback settings.
 * @return Parsed Value on success, or an Error describing the failure(s).
 */
[[nodiscard]] std::expected<Value, Error> read_file(
    const std::filesystem::path& path,
    const AutoReadOptions& options = {});

/**
 * @brief Parses an in-memory configuration string by trying all supported formats in strictness order.
 *
 * Attempts TOML first, then libconfig, then YAML/JSON.
 *
 * @param content Raw configuration document text.
 * @param options Optional probing settings (uses @p allow_yaml_scalar_fallback).
 * @return Parsed Value on success, or an Error summarizing why each format failed.
 */
[[nodiscard]] std::expected<Value, Error> parse_any(
    std::string_view content,
    const AutoReadOptions& options = {});

/**
 * @brief Writes a Value to a file, determining the format from @p options.format or the file extension.
 *
 * If @p options.format is set, it takes precedence over the file extension; otherwise the format
 * is inferred via detect_format(@p path). Returns Error::Code::InvalidStructure if no format can be
 * determined, or Error::Code::UnsupportedValue if the selected backend is disabled in this build.
 *
 * @param path Destination file path (created or truncated).
 * @param value Root Value to serialize.
 * @param options Optional format override and formatting settings.
 * @return Empty expected on success, or an Error on failure.
 */
[[nodiscard]] std::expected<void, Error> write_file(
    const std::filesystem::path& path,
    const Value& value,
    const WriteOptions& options = {});

/**
 * @brief Writes a Value to a file using an explicitly specified Format.
 *
 * @param path Destination file path (created or truncated).
 * @param value Root Value to serialize.
 * @param format Explicit output format (overrides any file extension or options.format).
 * @param options Optional formatting settings.
 * @return Empty expected on success, or an Error on failure.
 */
[[nodiscard]] std::expected<void, Error> write_file(
    const std::filesystem::path& path,
    const Value& value,
    Format format,
    WriteOptions options = {});

/**
 * @brief Serializes a Value into an in-memory string in the specified Format.
 *
 * @param value Root Value to serialize.
 * @param format Output format.
 * @param options Optional formatting settings.
 * @return Serialized text on success, or an Error on failure.
 */
[[nodiscard]] std::expected<std::string, Error> dump(
    const Value& value,
    Format format,
    const WriteOptions& options = {});

} // namespace config
