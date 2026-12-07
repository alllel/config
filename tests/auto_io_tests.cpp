#include "config/config.hpp"
#include "test_helpers.hpp"

#include <gtest/gtest.h>

namespace {

using namespace config;
using config_test::TempDir;
using config_test::write_text_file;

TEST(AutoIoTest, CrossFormatRoundTrip) {
    TempDir tmp;

    Value doc = Object{
        {"service", Object{
            {"name", "billing"},
            {"replicas", 3},
            {"tls", true},
            {"timeout", 1.5},
            {"endpoints", Array{"/health", "/metrics"}},
        }},
    };

    Value current = doc;

#if CONFIG_HAS_YAML
    {
        const auto yaml_path = tmp.path() / "cross.yaml";
        ASSERT_TRUE(write_yaml_file(yaml_path, current).has_value());
        auto from_yaml = read_yaml_file(yaml_path);
        ASSERT_TRUE(from_yaml.has_value()) << from_yaml.error().format();
        current = std::move(*from_yaml);
    }
#endif

#if CONFIG_HAS_LIBCONFIG
    {
        const auto cfg_path = tmp.path() / "cross.cfg";
        ASSERT_TRUE(write_libconfig_file(cfg_path, current).has_value());
        auto from_cfg = read_libconfig_file(cfg_path);
        ASSERT_TRUE(from_cfg.has_value()) << from_cfg.error().format();
        current = std::move(*from_cfg);
    }
#endif

#if CONFIG_HAS_TOML
    {
        const auto toml_path = tmp.path() / "cross.toml";
        ASSERT_TRUE(write_toml_file(toml_path, current).has_value());
        auto from_toml = read_toml_file(toml_path);
        ASSERT_TRUE(from_toml.has_value()) << from_toml.error().format();
        current = std::move(*from_toml);
    }
#endif

    EXPECT_EQ(current, doc);
}

TEST(AutoIoTest, FormatDetectionAndSupportQuery) {
    EXPECT_EQ(is_format_supported(Format::Yaml), CONFIG_HAS_YAML != 0);
    EXPECT_EQ(is_format_supported(Format::Libconfig), CONFIG_HAS_LIBCONFIG != 0);
    EXPECT_EQ(is_format_supported(Format::Toml), CONFIG_HAS_TOML != 0);

    EXPECT_EQ(detect_format("a.yaml"), Format::Yaml);
    EXPECT_EQ(detect_format("a.YML"), Format::Yaml);
    EXPECT_EQ(detect_format("a.JSON"), Format::Yaml);
    EXPECT_EQ(detect_format("a.toml"), Format::Toml);
    EXPECT_EQ(detect_format("a.TOML"), Format::Toml);
    EXPECT_EQ(detect_format("a.cfg"), Format::Libconfig);
    EXPECT_EQ(detect_format("a.CONF"), Format::Libconfig);
    EXPECT_EQ(detect_format("a.libconfig"), Format::Libconfig);
    EXPECT_EQ(detect_format("a.ini"), Format::Libconfig);
    EXPECT_EQ(detect_format("a.INI"), Format::Libconfig);
    EXPECT_FALSE(detect_format("a.txt").has_value());
    EXPECT_FALSE(detect_format("no_extension").has_value());
}

TEST(AutoIoTest, ReadFileByExtensionAndProbing) {
    TempDir tmp;

    const Value expected = Object{
        {"server", Object{
            {"host", "localhost"},
            {"port", 8080},
        }},
    };

    const auto yaml_path = tmp.path() / "auto.yml";
    const auto json_path = tmp.path() / "auto.json";
    const auto cfg_path = tmp.path() / "auto.cfg";
    const auto toml_path = tmp.path() / "auto.toml";

    write_text_file(yaml_path, "server:\n  host: localhost\n  port: 8080\n");
    write_text_file(json_path, R"({"server": {"host": "localhost", "port": 8080}})");
    write_text_file(cfg_path, "server = { host = \"localhost\"; port = 8080; };\n");
    write_text_file(toml_path, "[server]\nhost = \"localhost\"\nport = 8080\n");

    const auto unknown_toml = tmp.path() / "settings_toml";
    const auto unknown_cfg = tmp.path() / "settings_cfg.dat";
    const auto unknown_yaml = tmp.path() / "settings_yaml.txt";
    const auto unknown_json = tmp.path() / "settings_json";

    write_text_file(unknown_toml, "[server]\nhost = \"localhost\"\nport = 8080\n");
    write_text_file(unknown_cfg, "server = { host = \"localhost\"; port = 8080; };\n");
    write_text_file(unknown_yaml, "server:\n  host: localhost\n  port: 8080\n");
    write_text_file(unknown_json, R"({"server": {"host": "localhost", "port": 8080}})");

#if CONFIG_HAS_YAML
    EXPECT_EQ(read_file(yaml_path), expected);
    EXPECT_EQ(read_file(json_path), expected);
    EXPECT_EQ(read_file(unknown_yaml), expected);
    EXPECT_EQ(read_file(unknown_json), expected);
    EXPECT_EQ(parse_any("server:\n  host: localhost\n  port: 8080\n"), expected);
    EXPECT_EQ(parse_any(R"({"server": {"host": "localhost", "port": 8080}})"), expected);
#else
    {
        auto r = read_file(yaml_path);
        ASSERT_FALSE(r.has_value());
        EXPECT_EQ(r.error().code, Error::Code::UnsupportedValue);
    }
#endif

#if CONFIG_HAS_LIBCONFIG
    EXPECT_EQ(read_file(cfg_path), expected);
    EXPECT_EQ(read_file(unknown_cfg), expected);
    EXPECT_EQ(parse_any("server = { host = \"localhost\"; port = 8080; };"), expected);
#else
    {
        auto r = read_file(cfg_path);
        ASSERT_FALSE(r.has_value());
        EXPECT_EQ(r.error().code, Error::Code::UnsupportedValue);
    }
#endif

#if CONFIG_HAS_TOML
    EXPECT_EQ(read_file(toml_path), expected);
    EXPECT_EQ(read_file(unknown_toml), expected);
    EXPECT_EQ(parse_any("[server]\nhost = \"localhost\"\nport = 8080\n"), expected);
#else
    {
        auto r = read_file(toml_path);
        ASSERT_FALSE(r.has_value());
        EXPECT_EQ(r.error().code, Error::Code::UnsupportedValue);
    }
#endif
}

TEST(AutoIoTest, MismatchedExtensionAndMalformedInputs) {
    TempDir tmp;

    const Value expected = Object{
        {"server", Object{
            {"host", "localhost"},
            {"port", 8080},
        }},
    };

#if CONFIG_HAS_TOML
    const auto mismatched = tmp.path() / "actually_toml.conf";
    write_text_file(mismatched, "[server]\nhost = \"localhost\"\nport = 8080\n");

    auto strict_res = read_file(mismatched);
    ASSERT_FALSE(strict_res.has_value());
#if CONFIG_HAS_LIBCONFIG
    EXPECT_EQ(strict_res.error().code, Error::Code::Parse);
#else
    EXPECT_EQ(strict_res.error().code, Error::Code::UnsupportedValue);
#endif

    auto fallback_res = read_file(mismatched, AutoReadOptions{.strict_extension = false});
    ASSERT_TRUE(fallback_res.has_value()) << fallback_res.error().format();
    EXPECT_EQ(*fallback_res, expected);
#endif

    const auto broken_unknown = tmp.path() / "broken.txt";
    write_text_file(broken_unknown, "a = [1, 2\n");
    auto broken_res = read_file(broken_unknown);
    ASSERT_FALSE(broken_res.has_value());
    EXPECT_EQ(broken_res.error().code, Error::Code::Parse);

    auto broken_cfg_like = parse_any("a = ;");
    ASSERT_FALSE(broken_cfg_like.has_value());
    EXPECT_EQ(broken_cfg_like.error().code, Error::Code::Parse);

#if CONFIG_HAS_YAML
    auto scalar_res = parse_any("hello world", AutoReadOptions{.allow_yaml_scalar_fallback = true});
    ASSERT_TRUE(scalar_res.has_value());
    EXPECT_EQ(scalar_res->as_string(), "hello world");
#endif
}

TEST(AutoIoTest, MissingFileAndDirectoryErrors) {
    TempDir tmp;

    auto missing = read_file(tmp.path() / "nonexistent_file");
    ASSERT_FALSE(missing.has_value());
    EXPECT_EQ(missing.error().code, Error::Code::FileIO);

    auto dir_res = read_file(tmp.path());
    ASSERT_FALSE(dir_res.has_value());
    EXPECT_EQ(dir_res.error().code, Error::Code::FileIO);
}

} // namespace
