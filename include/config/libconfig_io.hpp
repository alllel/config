#pragma once

#include "config/features.hpp"
#include "config/value.hpp"

#if CONFIG_HAS_LIBCONFIG

#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

namespace config {

/**
 * @brief Controls how Null values are handled when serializing to libconfig (which lacks a native null type).
 */
enum class LibconfigNullPolicy {
    Error,       ///< Fail with Error::Code::UnsupportedValue if Null is encountered.
    Skip,        ///< Omit Null entries from Objects and Null elements from Arrays.
    EmptyString, ///< Serialize Null as an empty string "".
};

/**
 * @brief Formatting and compatibility options for libconfig serialization.
 */
struct LibconfigWriteOptions {
    LibconfigNullPolicy null_policy = LibconfigNullPolicy::Error;
    unsigned short tab_width = 2;       ///< Indentation width in spaces.
    unsigned short float_precision = 6; ///< Significant digits for floating-point values.
};

/**
 * @brief Reads and parses a libconfig file into a Value tree using libconfig++.
 *
 * Groups map to Object, both libconfig arrays (`[...]`) and lists (`(...)`) map to Array,
 * and both 32-bit and 64-bit integers map to std::int64_t.
 *
 * @param path Path to the input libconfig file.
 * @return Parsed Object Value on success, or an Error with FileIO or Parse code (including line number).
 */
[[nodiscard]] std::expected<Value, Error> read_libconfig_file(const std::filesystem::path& path);

/**
 * @brief Parses an in-memory libconfig document string into a Value tree using libconfig++.
 *
 * @param content libconfig document text.
 * @return Parsed Object Value on success, or an Error describing the parse failure.
 */
[[nodiscard]] std::expected<Value, Error> parse_libconfig(std::string_view content);

/**
 * @brief Serializes a Value tree as libconfig and writes it to @p path using libconfig++.
 *
 * Serialization rules:
 * - The root @p value must be an Object (libconfig roots are always groups).
 * - Non-empty Arrays whose effective elements share a single scalar type are emitted as libconfig
 *   arrays (`[...]`), promoting all integers to 64-bit if any element exceeds 32-bit int range.
 * - Empty, heterogeneous, or nested Arrays are emitted as libconfig lists (`(...)`).
 * - Non-finite floating-point values (NaN, +/-Inf) return Error::Code::UnsupportedValue.
 * - Null values are handled according to @p options.null_policy.
 *
 * @param path Destination file path.
 * @param value Root Object Value to serialize.
 * @param options Optional formatting and null-handling settings.
 * @return Empty expected on success, or an Error on validation or file I/O failure.
 */
[[nodiscard]] std::expected<void, Error> write_libconfig_file(
    const std::filesystem::path& path,
    const Value& value,
    const LibconfigWriteOptions& options = {});

/**
 * @brief Serializes a Value tree into a libconfig string using libconfig++.
 *
 * Applies the same validation and type-mapping rules as write_libconfig_file().
 *
 * @param value Root Object Value to serialize.
 * @param options Optional formatting and null-handling settings.
 * @return Serialized libconfig text on success, or an Error on failure.
 */
[[nodiscard]] std::expected<std::string, Error> dump_libconfig(
    const Value& value,
    const LibconfigWriteOptions& options = {});

} // namespace config

#endif // CONFIG_HAS_LIBCONFIG
