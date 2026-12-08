#include "config/config.hpp"

#include <argy.hpp>

#include <algorithm>
#include <cctype>
#include <expected>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#endif

namespace {

bool stdout_is_tty() noexcept {
#if defined(__unix__) || defined(__APPLE__)
    return ::isatty(STDOUT_FILENO) != 0;
#else
    return false;
#endif
}

std::string available_formats_list() {
    std::string list;
    auto add = [&](config::Format fmt, std::string_view name) {
        if (config::is_format_supported(fmt)) {
            if (!list.empty()) {
                list += ", ";
            }
            list += name;
        }
    };
    add(config::Format::Yaml, "yaml, json");
    add(config::Format::Toml, "toml");
    add(config::Format::Libconfig, "libconfig");
    return list.empty() ? std::string("none") : list;
}

std::optional<config::Format> default_output_format() {
    if (config::is_format_supported(config::Format::Yaml)) {
        return config::Format::Yaml;
    }
    if (config::is_format_supported(config::Format::Toml)) {
        return config::Format::Toml;
    }
    if (config::is_format_supported(config::Format::Libconfig)) {
        return config::Format::Libconfig;
    }
    return std::nullopt;
}

std::string to_lower_ascii(std::string_view sv) {
    std::string out(sv);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return out;
}

std::optional<config::Format> parse_format_name(std::string_view name) {
    const std::string lower = to_lower_ascii(name);
    if (lower == "yaml" || lower == "yml") {
        return config::Format::Yaml;
    }
    if (lower == "json") {
        return config::Format::Json;
    }
    if (lower == "toml") {
        return config::Format::Toml;
    }
    if (lower == "libconfig" || lower == "cfg" || lower == "conf" || lower == "config" || lower == "ini") {
        return config::Format::Libconfig;
    }
    return std::nullopt;
}

std::optional<config::NullPolicy> parse_null_policy(std::string_view name) {
    const std::string lower = to_lower_ascii(name);
    if (lower == "error") {
        return config::NullPolicy::Error;
    }
    if (lower == "skip") {
        return config::NullPolicy::Skip;
    }
    if (lower == "empty") {
        return config::NullPolicy::EmptyString;
    }
    return std::nullopt;
}

struct CliOptions {
    std::string input_path = "-";
    std::optional<std::string> output_path;
    std::optional<config::Format> input_format;
    std::optional<config::Format> output_format;
    bool compact = false;
    std::size_t flow_seq_max_len = 5;
    std::size_t flow_map_max_len = 3;
    bool fallback = false;
    config::NullPolicy null_policy = config::NullPolicy::Error;
};

std::expected<config::Value, config::Error> read_input(const CliOptions& opts) {
    if (opts.input_path == "-") {
        std::ostringstream buffer;
        buffer << std::cin.rdbuf();
        const std::string content = buffer.str();

        if (opts.input_format) {
            switch (*opts.input_format) {
                case config::Format::Yaml:
                case config::Format::Json:
#if CONFIG_HAS_YAML
                    return config::parse_yaml(content);
#else
                    return std::unexpected(config::Error{
                        .code = config::Error::Code::UnsupportedValue,
                        .message = "YAML/JSON support is not enabled in this build",
                    });
#endif
                case config::Format::Toml:
#if CONFIG_HAS_TOML
                    return config::parse_toml(content);
#else
                    return std::unexpected(config::Error{
                        .code = config::Error::Code::UnsupportedValue,
                        .message = "TOML support is not enabled in this build",
                    });
#endif
                case config::Format::Libconfig:
#if CONFIG_HAS_LIBCONFIG
                    return config::parse_libconfig(content);
#else
                    return std::unexpected(config::Error{
                        .code = config::Error::Code::UnsupportedValue,
                        .message = "libconfig support is not enabled in this build",
                    });
#endif
            }
        }
        return config::parse_any(content);
    }

    if (opts.input_format) {
        return config::read_file(opts.input_path, *opts.input_format);
    }
    return config::read_file(opts.input_path, config::AutoReadOptions{
        .strict_extension = !opts.fallback,
    });
}

config::WriteOptions make_write_options(
    const CliOptions& opts,
    std::optional<config::Format> effective_format) {
    return config::WriteOptions{
        .format = opts.output_format,
        .indent = (effective_format == config::Format::Json && opts.compact) ? 0U : 2U,
        .flow_seq_max_len = opts.flow_seq_max_len,
        .flow_map_max_len = opts.flow_map_max_len,
        .null_policy = opts.null_policy,
    };
}

std::expected<void, config::Error> write_output(
    const config::Value& value,
    const CliOptions& opts) {
    const bool use_stdout = !opts.output_path.has_value() || *opts.output_path == "-";
    if (!use_stdout) {
        const auto effective_format =
            opts.output_format ? opts.output_format : config::detect_format(*opts.output_path);
        return config::write_file(
            *opts.output_path,
            value,
            make_write_options(opts, effective_format));
    }

    const auto target_format = opts.output_format ? opts.output_format : default_output_format();
    if (!target_format) {
        return std::unexpected(config::Error{
            .code = config::Error::Code::UnsupportedValue,
            .message = "No configuration format backends are enabled in this build",
        });
    }

    auto dumped = config::dump(value, *target_format, make_write_options(opts, target_format));
    if (!dumped) {
        return std::unexpected(std::move(dumped.error()));
    }

    std::cout << *dumped;
    if (!std::cout) {
        return std::unexpected(config::Error{
            .code = config::Error::Code::FileIO,
            .message = "Failed writing output to stdout",
        });
    }
    return {};
}

} // namespace

int main(int argc, char* argv[]) {
    const std::string prog_name = (argc > 0 && argv[0] != nullptr) ? argv[0] : "config_convert";

    Argy::CliParser cli(argc, argv, stdout_is_tty());
    cli.setHelpDescription(
        "Reads a configuration file (or stdin if omitted or '-') and writes it to\n"
        "an output file (or stdout if omitted or '-') in the target format.\n"
        "When an output file is specified and -t/--to is omitted, the output format\n"
        "is deduced from the output file extension.\n\n"
        "Enabled formats in this build: " + available_formats_list());
    cli.setHelpFooter(
        "Format aliases: yml -> yaml; cfg, conf, config, ini -> libconfig.");

    CliOptions opts;
    try {
        cli.addString("input", "Input configuration file (use '-' for stdin)", std::string("-"));
        cli.addString("output_file", "Output configuration file (optional; defaults to stdout)", std::string(""));

        cli.addString({"-o", "--output"}, "Output file path (use '-' for stdout)", std::string(""));
        cli.addString({"-t", "--to"}, "Output format: yaml, json, toml, libconfig", std::string(""))
            .validate([](const std::string&, const std::string& val) {
                if (!val.empty() && !parse_format_name(val).has_value()) {
                    throw Argy::InvalidValueException("Unknown output format: " + val);
                }
            });
        cli.addString({"-f", "--from"}, "Force input format instead of auto-detecting", std::string(""))
            .validate([](const std::string&, const std::string& val) {
                if (!val.empty() && !parse_format_name(val).has_value()) {
                    throw Argy::InvalidValueException("Unknown input format: " + val);
                }
            });
        cli.addBool({"--compact"}, "Emit compact single-line output when writing JSON");
        cli.addInt({"--flow-seq-len"}, "Max scalar YAML sequence length for [a, b] style (0 = block)", 5)
            .validate([](const std::string& name, int val) {
                if (val < 0) {
                    throw Argy::OutOfRangeException("Argument '" + name + "' must be >= 0");
                }
            });
        cli.addInt({"--flow-map-len"}, "Max nested scalar YAML map size for {a: 1} style (0 = block)", 3)
            .validate([](const std::string& name, int val) {
                if (val < 0) {
                    throw Argy::OutOfRangeException("Argument '" + name + "' must be >= 0");
                }
            });
        cli.addBool({"--block"}, "Disable YAML flow style (--flow-seq-len 0 --flow-map-len 0)");
        cli.addBool({"--fallback"}, "Try remaining formats if extension-based parsing fails");
        cli.addString({"--null-policy"}, "Null handling for toml/libconfig output: error, skip, empty", std::string("error"))
            .validate([](const std::string&, const std::string& val) {
                if (!parse_null_policy(val).has_value()) {
                    throw Argy::InvalidValueException(
                        "Unknown null policy: " + val + " (expected: error, skip, empty)");
                }
            });

        auto args = cli.parse();

        opts.input_path = args.getString("input");

        const std::string opt_out = args.getString("output");
        const std::string pos_out = args.getString("output_file");
        if (!opt_out.empty() && !pos_out.empty()) {
            throw Argy::InvalidValueException(
                "Output file specified more than once (use either -o/--output or positional output_file)");
        }
        if (!opt_out.empty()) {
            opts.output_path = opt_out;
        } else if (!pos_out.empty()) {
            opts.output_path = pos_out;
        }

        if (const std::string from_str = args.getString("from"); !from_str.empty()) {
            opts.input_format = parse_format_name(from_str);
        }
        if (const std::string to_str = args.getString("to"); !to_str.empty()) {
            opts.output_format = parse_format_name(to_str);
        }

        opts.compact = args.getBool("compact");
        opts.fallback = args.getBool("fallback");
        opts.flow_seq_max_len = static_cast<std::size_t>(args.getInt("flow-seq-len"));
        opts.flow_map_max_len = static_cast<std::size_t>(args.getInt("flow-map-len"));
        if (args.getBool("block")) {
            opts.flow_seq_max_len = 0;
            opts.flow_map_max_len = 0;
        }
        opts.null_policy = *parse_null_policy(args.getString("null-policy"));
    } catch (const Argy::Exception& ex) {
        std::cerr << "error: " << ex.what() << "\n\n";
        cli.printHelp(prog_name);
        return 2;
    }

    auto value = read_input(opts);
    if (!value) {
        std::cerr << "error: " << value.error().format() << '\n';
        return 1;
    }

    if (auto status = write_output(*value, opts); !status) {
        std::cerr << "error: " << status.error().format() << '\n';
        return 1;
    }

    return 0;
}
