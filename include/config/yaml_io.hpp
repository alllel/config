#pragma once

#include "config/value.hpp"

#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

namespace config {

/**
 * @brief Formatting options for YAML serialization.
 */
struct YamlWriteOptions {
    std::size_t indent = 2; ///< Number of spaces per indentation level.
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

} // namespace config
