#include "config/config.hpp"

#include <algorithm>
#include <cctype>
#include <expected>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

namespace {

enum class NullPolicyArg {
    Error,
    Skip,
    EmptyString,
};

struct CliOptions {
    std::optional<std::string> input_path;
    std::optional<config::Format> input_format;
    config::Format output_format = config::Format::Yaml;
    bool fallback = false;
    NullPolicyArg null_policy = NullPolicyArg::Error;
    bool show_help = false;
};

void print_usage(std::ostream& os, std::string_view prog_name) {
    os << "Usage: " << prog_name << " [options] [file]\n\n"
       << "Reads a configuration file (or stdin if omitted or '-') and outputs it to stdout\n"
       << "in the specified format.\n\n"
       << "Options:\n"
       << "  -t, --to <format>       Output format: yaml, toml, libconfig (default: yaml)\n"
       << "                          Aliases: yml, json -> yaml; cfg, conf, ini -> libconfig\n"
       << "  -f, --from <format>     Force input format instead of auto-detecting\n"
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
    if (lower == "yaml" || lower == "yml" || lower == "json") {
        return config::Format::Yaml;
    }
    if (lower == "toml") {
        return config::Format::Toml;
    }
    if (lower == "libconfig" || lower == "cfg" || lower == "conf" || lower == "config" || lower == "ini") {
        return config::Format::Libconfig;
    }
    return std::nullopt;
}

std::optional<NullPolicyArg> parse_null_policy(std::string_view name) {
    const std::string lower = to_lower_ascii(name);
    if (lower == "error") {
        return NullPolicyArg::Error;
    }
    if (lower == "skip") {
        return NullPolicyArg::Skip;
    }
    if (lower == "empty") {
        return NullPolicyArg::EmptyString;
    }
    return std::nullopt;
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

        if (opts.input_path.has_value()) {
            return std::unexpected("Unexpected extra argument: " + std::string(arg));
        }
        opts.input_path = std::string(arg);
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
                case config::Format::Yaml:      return config::parse_yaml(content);
                case config::Format::Toml:      return config::parse_toml(content);
                case config::Format::Libconfig: return config::parse_libconfig(content);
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

std::expected<std::string, config::Error> format_output(
    const config::Value& value,
    const CliOptions& opts) {
    switch (opts.output_format) {
        case config::Format::Yaml:
            return config::dump_yaml(value);

        case config::Format::Toml: {
            config::TomlWriteOptions toml_opts;
            switch (opts.null_policy) {
                case NullPolicyArg::Error:       toml_opts.null_policy = config::TomlNullPolicy::Error; break;
                case NullPolicyArg::Skip:        toml_opts.null_policy = config::TomlNullPolicy::Skip; break;
                case NullPolicyArg::EmptyString: toml_opts.null_policy = config::TomlNullPolicy::EmptyString; break;
            }
            return config::dump_toml(value, toml_opts);
        }

        case config::Format::Libconfig: {
            config::LibconfigWriteOptions cfg_opts;
            switch (opts.null_policy) {
                case NullPolicyArg::Error:       cfg_opts.null_policy = config::LibconfigNullPolicy::Error; break;
                case NullPolicyArg::Skip:        cfg_opts.null_policy = config::LibconfigNullPolicy::Skip; break;
                case NullPolicyArg::EmptyString: cfg_opts.null_policy = config::LibconfigNullPolicy::EmptyString; break;
            }
            return config::dump_libconfig(value, cfg_opts);
        }
    }

    return std::unexpected(config::Error{
        .code = config::Error::Code::UnsupportedValue,
        .message = "Unsupported output format",
    });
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

    auto output = format_output(*value, opts);
    if (!output) {
        std::cerr << "error: " << output.error().format() << '\n';
        return 1;
    }

    std::cout << *output;
    if (!std::cout) {
        std::cerr << "error: failed writing output to stdout\n";
        return 1;
    }

    return 0;
}
