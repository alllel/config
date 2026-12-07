#pragma once

#include "config/features.hpp"
#include "config/value.hpp"

#if CONFIG_HAS_TOML

#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

namespace config {

/**
 * @brief Controls how Null values are handled when serializing to TOML (which has no native null type).
 */
enum class TomlNullPolicy {
    Error,       ///< Fail with Error::Code::UnsupportedValue if Null is encountered.
    Skip,        ///< Omit Null entries from Objects and Null elements from Arrays.
    EmptyString, ///< Serialize Null as an empty string "".
};

/**
 * @brief Options controlling TOML serialization.
 */
struct TomlWriteOptions {
    TomlNullPolicy null_policy = TomlNullPolicy::Error;
};

/**
 * @brief Reads and parses a TOML file into a Value tree using toml++.
 *
 * TOML tables map to Object, arrays to Array, and strings/booleans/integers/floats to their
 * corresponding Value alternatives. TOML date, time, and date-time values are converted to their
 * ISO 8601 / RFC 3339 String representation.
 *
 * @param path Path to the input TOML file.
 * @return Parsed Object Value on success, or an Error with FileIO or Parse code (including line/column).
 */
[[nodiscard]] std::expected<Value, Error> read_toml_file(const std::filesystem::path& path);

/**
 * @brief Parses an in-memory TOML document string into a Value tree using toml++.
 *
 * Applies the same type-mapping rules as read_toml_file().
 *
 * @param content TOML document text.
 * @return Parsed Object Value on success, or an Error describing the parse failure.
 */
[[nodiscard]] std::expected<Value, Error> parse_toml(std::string_view content);

/**
 * @brief Serializes a Value tree as TOML and writes it to @p path using toml++.
 *
 * Serialization rules:
 * - The root @p value must be an Object (TOML documents are always top-level tables).
 * - Null values are handled according to @p options.null_policy.
 * - All other Value types (bool, int64_t, double including NaN/Inf, String, Array, Object)
 *   are emitted natively in TOML 1.0 format.
 *
 * @param path Destination file path (created or truncated).
 * @param value Root Object Value to serialize.
 * @param options Optional null-handling settings.
 * @return Empty expected on success, or an Error on validation or file I/O failure.
 */
[[nodiscard]] std::expected<void, Error> write_toml_file(
    const std::filesystem::path& path,
    const Value& value,
    const TomlWriteOptions& options = {});

/**
 * @brief Serializes a Value tree into a TOML string using toml++.
 *
 * Applies the same validation and serialization rules as write_toml_file().
 *
 * @param value Root Object Value to serialize.
 * @param options Optional null-handling settings.
 * @return Serialized TOML text on success, or an Error on failure.
 */
[[nodiscard]] std::expected<std::string, Error> dump_toml(
    const Value& value,
    const TomlWriteOptions& options = {});

} // namespace config

#endif // CONFIG_HAS_TOML
