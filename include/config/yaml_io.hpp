#pragma once

#include "config/features.hpp"
#include "config/value.hpp"

#if CONFIG_HAS_YAML

#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

namespace config {

/**
 * @brief Formatting options for YAML (and optional pure JSON) serialization.
 */
struct YamlWriteOptions {
    std::size_t indent = 2;           ///< Number of spaces per indentation level (0 produces compact JSON when json=true).
    bool json = false;                ///< When true, emit strict RFC 8259 JSON instead of YAML.
    std::size_t flow_seq_max_len = 5; ///< Emit scalar-only arrays with size <= this limit in bracketed flow style (`[a, b]`); 0 disables.
    std::size_t flow_map_max_len = 3; ///< Emit nested scalar-only maps with size <= this limit in braced flow style (`{a: 1, b: 2}`); 0 disables.
    std::size_t flow_max_width = 80;  ///< Approximate max line width for flow-style collections; 0 disables width limiting.
};

/**
 * @brief Formatting options for pure JSON serialization.
 */
struct JsonWriteOptions {
    std::size_t indent = 2; ///< Number of spaces per indentation level; 0 produces compact single-line JSON.
};

/**
 * @brief Reads and parses a YAML file into a Value tree using yaml-cpp.
 *
 * Quoted scalars always produce String values; unquoted plain scalars are resolved
 * according to the YAML 1.2 Core Schema (null, bool, decimal/hex/octal int64, float, or string).
 * Map keys must be scalars.
 *
 * @param path Path to the input YAML file.
 * @return Parsed Value on success, or an Error with FileIO, Parse, TypeError, or InvalidStructure code.
 */
[[nodiscard]] std::expected<Value, Error> read_yaml_file(const std::filesystem::path& path);

/**
 * @brief Parses an in-memory YAML document string into a Value tree using yaml-cpp.
 *
 * Applies the same scalar type resolution and structural validation rules as read_yaml_file().
 *
 * @param content YAML document text.
 * @return Parsed Value on success, or an Error describing parse/type/structure failure.
 */
[[nodiscard]] std::expected<Value, Error> parse_yaml(std::string_view content);

/**
 * @brief Serializes a Value tree as YAML and writes it to @p path using yaml-cpp.
 *
 * Preserves scalar types across round-trips: strings that look like YAML booleans, numbers,
 * or nulls (as well as empty strings) are double-quoted, and integral-valued doubles are emitted
 * with a trailing `.0`.
 *
 * @param path Destination file path (created or truncated).
 * @param value Root Value to serialize.
 * @param options Optional YAML formatting settings.
 * @return Empty expected on success, or an Error on serialization or file I/O failure.
 */
[[nodiscard]] std::expected<void, Error> write_yaml_file(
    const std::filesystem::path& path,
    const Value& value,
    const YamlWriteOptions& options = {});

/**
 * @brief Serializes a Value tree into a YAML string using yaml-cpp.
 *
 * Applies the same type-preserving scalar formatting rules as write_yaml_file().
 *
 * @param value Root Value to serialize.
 * @param options Optional YAML formatting settings.
 * @return YAML text on success, or an Error if emission fails.
 */
[[nodiscard]] std::expected<std::string, Error> dump_yaml(
    const Value& value,
    const YamlWriteOptions& options = {});

/**
 * @brief Serializes a Value tree as strict RFC 8259 JSON and writes it to @p path.
 *
 * Non-finite floating-point values (NaN, +/-Inf) are rejected with Error::Code::UnsupportedValue.
 *
 * @param path Destination file path (created or truncated).
 * @param value Root Value to serialize.
 * @param options Optional JSON indentation settings (`indent = 0` for compact output).
 * @return Empty expected on success, or an Error on serialization or file I/O failure.
 */
[[nodiscard]] std::expected<void, Error> write_json_file(
    const std::filesystem::path& path,
    const Value& value,
    const JsonWriteOptions& options = {});

/**
 * @brief Serializes a Value tree into a strict RFC 8259 JSON string.
 *
 * Non-finite floating-point values (NaN, +/-Inf) are rejected with Error::Code::UnsupportedValue.
 *
 * @param value Root Value to serialize.
 * @param options Optional JSON indentation settings (`indent = 0` for compact output).
 * @return JSON text on success, or an Error on failure.
 */
[[nodiscard]] std::expected<std::string, Error> dump_json(
    const Value& value,
    const JsonWriteOptions& options = {});

} // namespace config

#endif // CONFIG_HAS_YAML
