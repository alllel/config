#pragma once

#include "config/features.hpp"
#include "config/libconfig_io.hpp"
#include "config/toml_io.hpp"
#include "config/value.hpp"
#include "config/yaml_io.hpp"

#include <expected>
#include <filesystem>
#include <optional>
#include <string_view>

namespace config {

/**
 * @brief Supported configuration serialization formats.
 */
enum class Format {
    Yaml,      ///< YAML (also covers JSON documents).
    Libconfig, ///< libconfig format.
    Toml,      ///< TOML 1.0 format.
};

/**
 * @brief Options controlling automatic format detection when reading configuration files or strings.
 */
struct AutoReadOptions {
    /**
     * @brief Controls whether a recognized file extension restricts parsing to that format alone.
     *
     * When true (default), a recognized extension (e.g. `.yaml`, `.toml`, `.cfg`) only tries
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
 * - `.yaml`, `.yml`, `.json` -> Format::Yaml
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

} // namespace config
