#include "config/config.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <expected>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

namespace {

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

struct CliOptions {
    std::optional<std::string> input_path;
    std::optional<std::string> output_path;
    std::optional<config::Format> input_format;
    std::optional<config::Format> output_format;
    bool compact = false;
    std::size_t flow_seq_max_len = 5;
    std::size_t flow_map_max_len = 3;
    bool fallback = false;
    config::NullPolicy null_policy = config::NullPolicy::Error;
    bool show_help = false;
};

void print_usage(std::ostream& os, std::string_view prog_name) {
    os << "Usage: " << prog_name << " [options] [input [output]]\n\n"
       << "Reads a configuration file (or stdin if omitted or '-') and writes it to\n"
       << "an output file (or stdout if omitted or '-') in the target format.\n"
       << "When an output file is specified and -t/--to is omitted, the output format\n"
       << "is deduced from the output file extension.\n\n"
       << "Enabled formats in this build: " << available_formats_list() << "\n\n"
       << "Options:\n"
       << "  -o, --output <file>     Output file path (use '-' for stdout)\n"
       << "  -t, --to <format>       Output format: yaml, json, toml, libconfig\n"
       << "                          Aliases: yml -> yaml; cfg, conf, ini -> libconfig\n"
       << "                          (optional when output file has a recognized extension)\n"
       << "  -f, --from <format>     Force input format instead of auto-detecting\n"
       << "      --compact           Emit compact single-line output when writing JSON\n"
       << "      --flow-seq-len <n>  Max scalar YAML sequence length for [a, b] style (default: 5, 0=block)\n"
       << "      --flow-map-len <n>  Max nested scalar YAML map size for {a: 1} style (default: 3, 0=block)\n"
       << "      --block             Disable YAML flow style (equivalent to --flow-seq-len 0 --flow-map-len 0)\n"
       << "      --fallback          Try remaining formats if extension-based parsing fails\n"
       << "      --null-policy <p>   Null handling for toml/libconfig output: error, skip, empty\n"
       << "                          (default: error)\n"
       << "  -h, --help              Show this help message\n";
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

std::optional<std::size_t> parse_size(std::string_view sv) {
    if (sv.empty() || sv.front() < '0' || sv.front() > '9') {
        return std::nullopt;
    }
    std::size_t out = 0;
    auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), out, 10);
    if (ec != std::errc{} || ptr != sv.data() + sv.size()) {
        return std::nullopt;
    }
    return out;
}

std::expected<CliOptions, std::string> parse_args(int argc, char* argv[]) {
    CliOptions opts;
    bool positional_only = false;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];

        auto require_value = [&](std::string_view flag_name, std::string_view inline_val, bool has_inline)
            -> std::expected<std::string_view, std::string> {
            if (has_inline) {
                return inline_val;
            }
            if (i + 1 >= argc) {
                return std::unexpected("Missing argument for option " + std::string(flag_name));
            }
            return std::string_view(argv[++i]);
        };

        if (!positional_only && arg == "--") {
            positional_only = true;
            continue;
        }

        if (!positional_only && (arg == "-h" || arg == "--help")) {
            opts.show_help = true;
            return opts;
        }

        if (!positional_only && arg == "--fallback") {
            opts.fallback = true;
            continue;
        }

        if (!positional_only && arg == "--compact") {
            opts.compact = true;
            continue;
        }

        if (!positional_only && arg == "--block") {
            opts.flow_seq_max_len = 0;
            opts.flow_map_max_len = 0;
            continue;
        }

        if (!positional_only && (arg == "--flow-seq-len" || arg.starts_with("--flow-seq-len="))) {
            const bool has_inline = arg.starts_with("--flow-seq-len=");
            auto val = require_value("--flow-seq-len", has_inline ? arg.substr(15) : std::string_view{}, has_inline);
            if (!val) {
                return std::unexpected(std::move(val.error()));
            }
            auto parsed = parse_size(*val);
            if (!parsed) {
                return std::unexpected("Invalid integer for --flow-seq-len: " + std::string(*val));
            }
            opts.flow_seq_max_len = *parsed;
            continue;
        }

        if (!positional_only && (arg == "--flow-map-len" || arg.starts_with("--flow-map-len="))) {
            const bool has_inline = arg.starts_with("--flow-map-len=");
            auto val = require_value("--flow-map-len", has_inline ? arg.substr(15) : std::string_view{}, has_inline);
            if (!val) {
                return std::unexpected(std::move(val.error()));
            }
            auto parsed = parse_size(*val);
            if (!parsed) {
                return std::unexpected("Invalid integer for --flow-map-len: " + std::string(*val));
            }
            opts.flow_map_max_len = *parsed;
            continue;
        }

        if (!positional_only && (arg == "-o" || arg == "--output" || arg.starts_with("--output="))) {
            const bool has_inline = arg.starts_with("--output=");
            auto val = require_value("--output", has_inline ? arg.substr(9) : std::string_view{}, has_inline);
            if (!val) {
                return std::unexpected(std::move(val.error()));
            }
            if (opts.output_path.has_value()) {
                return std::unexpected("Output file specified more than once");
            }
            opts.output_path = std::string(*val);
            continue;
        }

        if (!positional_only && (arg == "-t" || arg == "--to" || arg.starts_with("--to="))) {
            const bool has_inline = arg.starts_with("--to=");
            auto val = require_value("--to", has_inline ? arg.substr(5) : std::string_view{}, has_inline);
            if (!val) {
                return std::unexpected(std::move(val.error()));
            }
            auto fmt = parse_format_name(*val);
            if (!fmt) {
                return std::unexpected("Unknown output format: " + std::string(*val));
            }
            opts.output_format = *fmt;
            continue;
        }

        if (!positional_only && (arg == "-f" || arg == "--from" || arg.starts_with("--from="))) {
            const bool has_inline = arg.starts_with("--from=");
            auto val = require_value("--from", has_inline ? arg.substr(7) : std::string_view{}, has_inline);
            if (!val) {
                return std::unexpected(std::move(val.error()));
            }
            auto fmt = parse_format_name(*val);
            if (!fmt) {
                return std::unexpected("Unknown input format: " + std::string(*val));
            }
            opts.input_format = *fmt;
            continue;
        }

        if (!positional_only && (arg == "--null-policy" || arg.starts_with("--null-policy="))) {
            const bool has_inline = arg.starts_with("--null-policy=");
            auto val = require_value(
                "--null-policy",
                has_inline ? arg.substr(14) : std::string_view{},
                has_inline);
            if (!val) {
                return std::unexpected(std::move(val.error()));
            }
            auto policy = parse_null_policy(*val);
            if (!policy) {
                return std::unexpected("Unknown null policy: " + std::string(*val));
            }
            opts.null_policy = *policy;
            continue;
        }

        if (!positional_only && arg.size() > 1 && arg.front() == '-') {
            return std::unexpected("Unknown option: " + std::string(arg));
        }

        if (!opts.input_path.has_value()) {
            opts.input_path = std::string(arg);
        } else if (!opts.output_path.has_value()) {
            opts.output_path = std::string(arg);
        } else {
            return std::unexpected("Unexpected extra argument: " + std::string(arg));
        }
    }

    return opts;
}

std::expected<config::Value, config::Error> read_input(const CliOptions& opts) {
    const bool use_stdin = !opts.input_path.has_value() || *opts.input_path == "-";
    if (use_stdin) {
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
        return config::read_file(*opts.input_path, *opts.input_format);
    }
    return config::read_file(*opts.input_path, config::AutoReadOptions{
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
    const std::string_view prog_name = (argc > 0 && argv[0] != nullptr) ? argv[0] : "config_convert";

    auto parsed_opts = parse_args(argc, argv);
    if (!parsed_opts) {
        std::cerr << "error: " << parsed_opts.error() << "\n\n";
        print_usage(std::cerr, prog_name);
        return 2;
    }

    const CliOptions& opts = *parsed_opts;
    if (opts.show_help) {
        print_usage(std::cout, prog_name);
        return 0;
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
