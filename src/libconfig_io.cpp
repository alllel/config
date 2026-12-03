#include "config/libconfig_io.hpp"

#include <libconfig.h++>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <optional>
#include <string>

namespace config {

namespace {

bool fits_in_int(std::int64_t value) noexcept {
    return value >= static_cast<std::int64_t>(std::numeric_limits<int>::min()) &&
           value <= static_cast<std::int64_t>(std::numeric_limits<int>::max());
}

Value from_setting(const libconfig::Setting& setting) {
    using Type = libconfig::Setting::Type;

    switch (setting.getType()) {
        case Type::TypeNone:
            return Value{Null{}};

        case Type::TypeBoolean:
            return Value{static_cast<bool>(setting)};

        case Type::TypeInt:
            return Value{static_cast<std::int64_t>(static_cast<int>(setting))};

        case Type::TypeInt64:
            return Value{static_cast<std::int64_t>(static_cast<long long>(setting))};

        case Type::TypeFloat:
            return Value{static_cast<double>(setting)};

        case Type::TypeString: {
            const char* str = setting.c_str();
            return Value{String(str ? str : "")};
        }

        case Type::TypeArray:
        case Type::TypeList: {
            Array arr;
            const int len = setting.getLength();
            arr.reserve(static_cast<std::size_t>(len));
            for (int i = 0; i < len; ++i) {
                arr.push_back(from_setting(setting[i]));
            }
            return Value{std::move(arr)};
        }

        case Type::TypeGroup: {
            Object obj;
            const int len = setting.getLength();
            for (int i = 0; i < len; ++i) {
                const libconfig::Setting& child = setting[i];
                const char* name = child.getName();
                obj.insert_or_assign(name ? name : "", from_setting(child));
            }
            return Value{std::move(obj)};
        }
    }

    return Value{Null{}};
}

std::string join_setting_path(const std::string& parent, std::string_view key) {
    if (parent.empty()) {
        return std::string(key);
    }
    return parent + "." + std::string(key);
}

std::string join_index_path(const std::string& parent, std::size_t index) {
    return parent + "[" + std::to_string(index) + "]";
}

/// If all effective elements of an array share a single libconfig scalar type,
/// returns that scalar Type so the array can be emitted as TypeArray ([ ... ]).
/// Otherwise returns std::nullopt (emit as TypeList ( ... )).
std::optional<libconfig::Setting::Type> detect_homogeneous_array_type(
    const Array& arr,
    const LibconfigWriteOptions& options) {
    using Type = libconfig::Setting::Type;

    std::optional<Type> detected;
    bool saw_int64 = false;

    for (const auto& elem : arr) {
        if (elem.is_null()) {
            if (options.null_policy == LibconfigNullPolicy::Skip) {
                continue;
            }
            if (options.null_policy == LibconfigNullPolicy::EmptyString) {
                if (!detected) {
                    detected = Type::TypeString;
                } else if (*detected != Type::TypeString) {
                    return std::nullopt;
                }
                continue;
            }
            // LibconfigNullPolicy::Error will be reported during element emission.
            return std::nullopt;
        }

        Type elem_type = Type::TypeNone;
        if (elem.is_bool()) {
            elem_type = Type::TypeBoolean;
        } else if (elem.is_int()) {
            elem_type = Type::TypeInt;
            if (!fits_in_int(elem.as_int())) {
                saw_int64 = true;
            }
        } else if (elem.is_float()) {
            elem_type = Type::TypeFloat;
        } else if (elem.is_string()) {
            elem_type = Type::TypeString;
        } else {
            // Nested Array or Object cannot be placed inside a libconfig TypeArray.
            return std::nullopt;
        }

        if (!detected) {
            detected = elem_type;
        } else if (*detected != elem_type) {
            return std::nullopt;
        }
    }

    if (!detected) {
        return std::nullopt;
    }
    if (*detected == Type::TypeInt && saw_int64) {
        return Type::TypeInt64;
    }
    return detected;
}

std::expected<void, Error> populate_group(
    libconfig::Setting& group,
    const Object& obj,
    const LibconfigWriteOptions& options,
    const std::string& path);

std::expected<void, Error> write_value_into_setting(
    libconfig::Setting& parent,
    const std::string* key_name,
    const Value& value,
    const LibconfigWriteOptions& options,
    const std::string& path,
    std::optional<libconfig::Setting::Type> forced_scalar_type = std::nullopt) {
    using Type = libconfig::Setting::Type;

    auto add_child = [&](Type type) -> libconfig::Setting& {
        if (key_name != nullptr) {
            return parent.add(*key_name, type);
        }
        return parent.add(type);
    };

    if (value.is_null()) {
        switch (options.null_policy) {
            case LibconfigNullPolicy::Error:
                return std::unexpected(Error{
                    .code = Error::Code::UnsupportedValue,
                    .message = "libconfig does not support null values",
                    .path = path,
                });
            case LibconfigNullPolicy::Skip:
                return {};
            case LibconfigNullPolicy::EmptyString:
                add_child(Type::TypeString) = "";
                return {};
        }
    }

    if (value.is_bool()) {
        add_child(Type::TypeBoolean) = value.as_bool();
        return {};
    }

    if (value.is_int()) {
        const std::int64_t int_val = value.as_int();
        const Type target_type = forced_scalar_type.value_or(
            fits_in_int(int_val) ? Type::TypeInt : Type::TypeInt64);
        if (target_type == Type::TypeInt) {
            add_child(Type::TypeInt) = static_cast<int>(int_val);
        } else {
            add_child(Type::TypeInt64) = static_cast<long long>(int_val);
        }
        return {};
    }

    if (value.is_float()) {
        const double d = value.as_float();
        if (!std::isfinite(d)) {
            return std::unexpected(Error{
                .code = Error::Code::UnsupportedValue,
                .message = "libconfig does not support NaN or infinite floating-point values",
                .path = path,
            });
        }
        add_child(Type::TypeFloat) = d;
        return {};
    }

    if (value.is_string()) {
        add_child(Type::TypeString) = value.as_string().underlying();
        return {};
    }

    if (value.is_array()) {
        const auto& arr = value.as_array();
        const auto homogeneous_type = detect_homogeneous_array_type(arr, options);
        libconfig::Setting& seq = add_child(homogeneous_type ? Type::TypeArray : Type::TypeList);

        for (std::size_t i = 0; i < arr.size(); ++i) {
            auto status = write_value_into_setting(
                seq,
                nullptr,
                arr[i],
                options,
                join_index_path(path, i),
                homogeneous_type);
            if (!status) {
                return status;
            }
        }
        return {};
    }

    if (value.is_object()) {
        libconfig::Setting& child_group = add_child(Type::TypeGroup);
        return populate_group(child_group, value.as_object(), options, path);
    }

    return std::unexpected(Error{
        .code = Error::Code::UnsupportedValue,
        .message = "Unsupported value type for libconfig",
        .path = path,
    });
}

std::expected<void, Error> populate_group(
    libconfig::Setting& group,
    const Object& obj,
    const LibconfigWriteOptions& options,
    const std::string& path) {
    for (const auto& [key, val] : obj) {
        auto status = write_value_into_setting(
            group,
            &key,
            val,
            options,
            join_setting_path(path, key));
        if (!status) {
            return status;
        }
    }
    return {};
}

std::expected<void, Error> build_config(
    libconfig::Config& cfg,
    const Value& value,
    const LibconfigWriteOptions& options) {
    if (!value.is_object()) {
        return std::unexpected(Error{
            .code = Error::Code::InvalidStructure,
            .message = "libconfig root value must be an Object",
        });
    }

    cfg.setTabWidth(options.tab_width);
    cfg.setFloatPrecision(options.float_precision);

    try {
        return populate_group(cfg.getRoot(), value.as_object(), options, {});
    } catch (const libconfig::SettingNameException& ex) {
        return std::unexpected(Error{
            .code = Error::Code::InvalidStructure,
            .message = std::string("Invalid libconfig setting name: ") + ex.what(),
            .path = ex.getPath() ? ex.getPath() : "",
        });
    } catch (const libconfig::SettingException& ex) {
        return std::unexpected(Error{
            .code = Error::Code::InvalidStructure,
            .message = ex.what(),
            .path = ex.getPath() ? ex.getPath() : "",
        });
    } catch (const libconfig::ConfigException& ex) {
        return std::unexpected(Error{
            .code = Error::Code::InvalidStructure,
            .message = ex.what(),
        });
    }
}

} // namespace

std::expected<Value, Error> read_libconfig_file(const std::filesystem::path& path) {
    const std::string path_str = path.string();
    libconfig::Config cfg;
    try {
        cfg.readFile(path_str.c_str());
        return from_setting(cfg.getRoot());
    } catch (const libconfig::FileIOException& ex) {
        return std::unexpected(Error{
            .code = Error::Code::FileIO,
            .message = ex.what(),
            .path = path_str,
        });
    } catch (const libconfig::ParseException& ex) {
        return std::unexpected(Error{
            .code = Error::Code::Parse,
            .message = ex.getError() ? ex.getError() : ex.what(),
            .path = ex.getFile() ? ex.getFile() : path_str,
            .line = ex.getLine(),
        });
    } catch (const libconfig::ConfigException& ex) {
        return std::unexpected(Error{
            .code = Error::Code::Parse,
            .message = ex.what(),
            .path = path_str,
        });
    }
}

std::expected<Value, Error> parse_libconfig(std::string_view content) {
    libconfig::Config cfg;
    try {
        std::string text(content);
        cfg.readString(text.c_str());
        return from_setting(cfg.getRoot());
    } catch (const libconfig::ParseException& ex) {
        return std::unexpected(Error{
            .code = Error::Code::Parse,
            .message = ex.getError() ? ex.getError() : ex.what(),
            .line = ex.getLine(),
        });
    } catch (const libconfig::ConfigException& ex) {
        return std::unexpected(Error{
            .code = Error::Code::Parse,
            .message = ex.what(),
        });
    }
}

std::expected<std::string, Error> dump_libconfig(
    const Value& value,
    const LibconfigWriteOptions& options) {
    libconfig::Config cfg;
    if (auto status = build_config(cfg, value, options); !status) {
        return std::unexpected(std::move(status.error()));
    }

    char* raw_buf = nullptr;
    std::size_t raw_size = 0;

    auto free_buf = [](char* ptr) { std::free(ptr); };
    auto close_file = [](std::FILE* fp) {
        if (fp != nullptr) {
            std::fclose(fp);
        }
    };

    std::unique_ptr<std::FILE, decltype(close_file)> stream(
        open_memstream(&raw_buf, &raw_size),
        close_file);
    if (!stream) {
        return std::unexpected(Error{
            .code = Error::Code::FileIO,
            .message = "Failed to open memory stream for libconfig output",
        });
    }

    try {
        cfg.write(stream.get());
    } catch (const libconfig::ConfigException& ex) {
        stream.reset();
        std::unique_ptr<char, decltype(free_buf)> buf_guard(raw_buf, free_buf);
        return std::unexpected(Error{
            .code = Error::Code::FileIO,
            .message = ex.what(),
        });
    }

    stream.reset();
    std::unique_ptr<char, decltype(free_buf)> buf_guard(raw_buf, free_buf);
    if (!buf_guard) {
        return std::string{};
    }
    return std::string(buf_guard.get(), raw_size);
}

std::expected<void, Error> write_libconfig_file(
    const std::filesystem::path& path,
    const Value& value,
    const LibconfigWriteOptions& options) {
    libconfig::Config cfg;
    if (auto status = build_config(cfg, value, options); !status) {
        return std::unexpected(std::move(status.error()));
    }

    const std::string path_str = path.string();
    try {
        cfg.writeFile(path_str.c_str());
        return {};
    } catch (const libconfig::FileIOException& ex) {
        return std::unexpected(Error{
            .code = Error::Code::FileIO,
            .message = ex.what(),
            .path = path_str,
        });
    } catch (const libconfig::ConfigException& ex) {
        return std::unexpected(Error{
            .code = Error::Code::FileIO,
            .message = ex.what(),
            .path = path_str,
        });
    }
}

} // namespace config
