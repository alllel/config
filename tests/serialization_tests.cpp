#include "config/config.hpp"
#include "test_helpers.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace config;
using config_test::TempDir;

enum class LogMode : int {
    Quiet = 0,
    Normal = 1,
    Verbose = 2,
};

struct TlsSettings {
    bool enabled = false;
    std::optional<std::string> cert_path;

    template <class Archive>
    void serialize(Archive& ar, unsigned int /*version*/) {
        ar & BOOST_NVP(enabled);
        ar & BOOST_NVP(cert_path);
    }

    bool operator==(const TlsSettings&) const = default;
};

struct AppConfig {
    std::string name = "default-app";
    std::uint16_t port = 8080;
    double timeout = 1.5;
    LogMode mode = LogMode::Normal;
    TlsSettings tls{};
    std::vector<std::string> endpoints;
    std::vector<bool> flags;
    std::array<int, 3> retries{1, 2, 3};
    std::map<std::string, int> limits;
    std::pair<std::string, int> primary{"main", 1};

    template <class Archive>
    void serialize(Archive& ar, unsigned int /*version*/) {
        ar & BOOST_NVP(name);
        ar & boost::make_nvp("listen_port", port);
        ar & BOOST_NVP(timeout);
        ar & BOOST_NVP(mode);
        ar & BOOST_NVP(tls);
        ar & BOOST_NVP(endpoints);
        ar & BOOST_NVP(flags);
        ar & BOOST_NVP(retries);
        ar & BOOST_NVP(limits);
        ar & BOOST_NVP(primary);
    }

    bool operator==(const AppConfig&) const = default;
};

struct Point2D {
    double x = 0.0;
    double y = 0.0;

    bool operator==(const Point2D&) const = default;
};

template <class Archive>
void serialize(Archive& ar, Point2D& p, unsigned int /*version*/) {
    ar & p.x;
    ar & p.y;
}

AppConfig make_sample_config() {
    return AppConfig{
        .name = "gateway",
        .port = 9090,
        .timeout = 2.5,
        .mode = LogMode::Verbose,
        .tls = TlsSettings{.enabled = true, .cert_path = "/etc/ssl/cert.pem"},
        .endpoints = {"/health", "/metrics"},
        .flags = {true, false, true},
        .retries = {1, 5, 10},
        .limits = {{"burst", 100}, {"steady", 25}},
        .primary = {"edge", 42},
    };
}

TEST(SerializationTest, StructRoundTripAndFileIO) {
    TempDir tmp;
    const AppConfig original = make_sample_config();

    Value val = to_value(original);
    ASSERT_TRUE(val.is_object());
    EXPECT_EQ(val["name"].as_string(), "gateway");
    EXPECT_EQ(val["listen_port"].as_int(), 9090);
    EXPECT_TRUE(val["tls.enabled"].as_bool());
    EXPECT_EQ(val["tls.cert_path"].as_string(), "/etc/ssl/cert.pem");
    EXPECT_EQ(val["endpoints[1]"].as_string(), "/metrics");
    EXPECT_EQ(val["limits.burst"].as_int(), 100);

    auto restored = from_value<AppConfig>(val);
    ASSERT_TRUE(restored.has_value()) << restored.error().format();
    EXPECT_EQ(*restored, original);

#if CONFIG_HAS_YAML
    const auto yaml_path = tmp.path() / "app_cfg.yaml";
    ASSERT_TRUE(write_yaml_file(yaml_path, val).has_value());
    auto from_yaml = read_file(yaml_path);
    ASSERT_TRUE(from_yaml.has_value()) << from_yaml.error().format();
    auto parsed_cfg = from_value<AppConfig>(*from_yaml);
    ASSERT_TRUE(parsed_cfg.has_value()) << parsed_cfg.error().format();
    EXPECT_EQ(*parsed_cfg, original);
#endif
}

TEST(SerializationTest, OmitNullOptionals) {
    TempDir tmp;
    AppConfig no_cert = make_sample_config();
    no_cert.tls.cert_path = std::nullopt;

    Value val_with_null = to_value(no_cert);
    EXPECT_TRUE(val_with_null["tls.cert_path"].is_null());

    Value val_omitted = to_value(no_cert, ToValueOptions{.omit_null_optionals = true});
    EXPECT_FALSE(val_omitted.contains("tls.cert_path"));

#if CONFIG_HAS_TOML
    const auto toml_path = tmp.path() / "app_cfg.toml";
    ASSERT_TRUE(write_toml_file(toml_path, val_omitted).has_value());
    auto from_toml = read_file(toml_path);
    ASSERT_TRUE(from_toml.has_value()) << from_toml.error().format();
    auto parsed_cfg = from_value<AppConfig>(*from_toml);
    ASSERT_TRUE(parsed_cfg.has_value()) << parsed_cfg.error().format();
    EXPECT_EQ(*parsed_cfg, no_cert);
#endif
}

TEST(SerializationTest, MissingFieldsPolicy) {
    Value partial = Object{
        {"listen_port", 443},
        {"tls", Object{{"enabled", true}}},
    };

    AppConfig with_defaults;
    with_defaults.name = "keep-me";
    ASSERT_TRUE(from_value(partial, with_defaults).has_value());
    EXPECT_EQ(with_defaults.name, "keep-me");
    EXPECT_EQ(with_defaults.port, 443U);
    EXPECT_TRUE(with_defaults.tls.enabled);
    EXPECT_FALSE(with_defaults.tls.cert_path.has_value());

    auto strict_missing = from_value<AppConfig>(partial, FromValueOptions{.allow_missing_fields = false});
    ASSERT_FALSE(strict_missing.has_value());
    EXPECT_EQ(strict_missing.error().code, Error::Code::InvalidStructure);
    EXPECT_EQ(strict_missing.error().path, "name");
}

TEST(SerializationTest, LenientScalarsAndValidationErrors) {
    Value stringy = Object{
        {"listen_port", "8443"},
        {"timeout", "3.5"},
        {"tls", Object{{"enabled", "yes"}}},
    };

    auto strict_types = from_value<AppConfig>(stringy);
    ASSERT_FALSE(strict_types.has_value());
    EXPECT_EQ(strict_types.error().code, Error::Code::TypeError);
    EXPECT_EQ(strict_types.error().path, "listen_port");

    auto lenient_types = from_value<AppConfig>(stringy, FromValueOptions{.lenient_scalars = true});
    ASSERT_TRUE(lenient_types.has_value()) << lenient_types.error().format();
    EXPECT_EQ(lenient_types->port, 8443U);
    EXPECT_DOUBLE_EQ(lenient_types->timeout, 3.5);
    EXPECT_TRUE(lenient_types->tls.enabled);

    // Integral range checking (uint16_t rejects out-of-range values)
    Value bad_port = Object{{"listen_port", 70000}};
    auto range_err = from_value<AppConfig>(bad_port);
    ASSERT_FALSE(range_err.has_value());
    EXPECT_EQ(range_err.error().code, Error::Code::TypeError);
    EXPECT_EQ(range_err.error().path, "listen_port");

    // std::array size mismatch
    Value bad_retries = Object{{"retries", Array{1, 2}}};
    auto size_err = from_value<AppConfig>(bad_retries);
    ASSERT_FALSE(size_err.has_value());
    EXPECT_EQ(size_err.error().code, Error::Code::InvalidStructure);
    EXPECT_EQ(size_err.error().path, "retries");
}

TEST(SerializationTest, PositionalFreeSerialize) {
    Point2D pt{.x = 1.5, .y = -2.25};
    Value pt_val = to_value(pt);
    ASSERT_TRUE(pt_val.is_array());
    EXPECT_EQ(pt_val.size(), 2U);

    auto pt_back = from_value<Point2D>(pt_val);
    ASSERT_TRUE(pt_back.has_value()) << pt_back.error().format();
    EXPECT_EQ(*pt_back, pt);
}

} // namespace
