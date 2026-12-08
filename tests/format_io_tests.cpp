#include "config/config.hpp"
#include "test_helpers.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>

namespace {

using namespace config;
using config_test::TempDir;

#if CONFIG_HAS_YAML

TEST(YamlIoTest, ParseScalarsAndStructures) {
    const std::string sample = R"(
null_val: null
tilde_null: ~
bool_true: true
bool_false: false
int_dec: -42
int_hex: 0x2a
int_oct: 0o52
float_val: 3.14
float_whole: 1.0
float_pos_inf: .inf
float_neg_inf: -.inf
float_nan: .nan
str_plain: hello
str_like_bool: "true"
str_like_int: "42"
str_like_null: "null"
str_empty: ""
str_inf_word: inf
str_nan_word: nan
nested:
  items:
    - 1
    - two
    - key: value
)";

    auto parsed = parse_yaml(sample);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().format();

    const Value& v = *parsed;
    ASSERT_TRUE(v.is_object());
    EXPECT_TRUE(v.at("null_val").is_null());
    EXPECT_TRUE(v.at("tilde_null").is_null());
    EXPECT_TRUE(v.at("bool_true").is_bool() && v.at("bool_true").as_bool());
    EXPECT_TRUE(v.at("bool_false").is_bool() && !v.at("bool_false").as_bool());
    EXPECT_TRUE(v.at("int_dec").is_int() && v.at("int_dec").as_int() == -42);
    EXPECT_TRUE(v.at("int_hex").is_int() && v.at("int_hex").as_int() == 42);
    EXPECT_TRUE(v.at("int_oct").is_int() && v.at("int_oct").as_int() == 42);
    EXPECT_TRUE(v.at("float_val").is_float());
    EXPECT_DOUBLE_EQ(v.at("float_val").as_float(), 3.14);
    EXPECT_TRUE(v.at("float_whole").is_float());
    EXPECT_DOUBLE_EQ(v.at("float_whole").as_float(), 1.0);
    EXPECT_TRUE(std::isinf(v.at("float_pos_inf").as_float()) && v.at("float_pos_inf").as_float() > 0);
    EXPECT_TRUE(std::isinf(v.at("float_neg_inf").as_float()) && v.at("float_neg_inf").as_float() < 0);
    EXPECT_TRUE(std::isnan(v.at("float_nan").as_float()));
    EXPECT_EQ(v.at("str_plain").as_string(), "hello");
    EXPECT_EQ(v.at("str_like_bool").as_string(), "true");
    EXPECT_EQ(v.at("str_like_int").as_string(), "42");
    EXPECT_EQ(v.at("str_like_null").as_string(), "null");
    EXPECT_EQ(v.at("str_empty").as_string(), "");
    EXPECT_EQ(v.at("str_inf_word").as_string(), "inf");
    EXPECT_EQ(v.at("str_nan_word").as_string(), "nan");
}

TEST(YamlIoTest, FileRoundTripAndErrors) {
    TempDir tmp;

    Value original = Object{
        {"app", "demo"},
        {"debug", false},
        {"workers", 4},
        {"ratio", 1.0},
        {"pi", 3.14159},
        {"nothing", nullptr},
        {"quoted_bool", "true"},
        {"quoted_int", "123"},
        {"quoted_null", "null"},
        {"empty_str", ""},
        {"tags", Array{"alpha", "beta", "42"}},
        {"mixed", Array{1, 2.5, true, nullptr, Object{{"nested", "ok"}}}},
    };

    const auto yaml_path = tmp.path() / "roundtrip.yaml";
    ASSERT_TRUE(write_yaml_file(yaml_path, original).has_value());

    auto read_res = read_yaml_file(yaml_path);
    ASSERT_TRUE(read_res.has_value()) << read_res.error().format();
    EXPECT_EQ(*read_res, original);
    EXPECT_TRUE(read_res->at("ratio").is_float());
    EXPECT_TRUE(read_res->at("quoted_bool").is_string());
    EXPECT_TRUE(read_res->at("quoted_int").is_string());
    EXPECT_TRUE(read_res->at("quoted_null").is_string());
    EXPECT_TRUE(read_res->at("empty_str").is_string());

    auto missing = read_yaml_file(tmp.path() / "does_not_exist.yaml");
    ASSERT_FALSE(missing.has_value());
    EXPECT_EQ(missing.error().code, Error::Code::FileIO);

    auto bad_yaml = parse_yaml("a: [1, 2\n");
    ASSERT_FALSE(bad_yaml.has_value());
    EXPECT_EQ(bad_yaml.error().code, Error::Code::Parse);
}

TEST(YamlIoTest, PureJsonOutputAndStrictness) {
    TempDir tmp;

    Value json_doc = Object{
        {"app", "demo"},
        {"ratio", 1.0},
        {"nothing", nullptr},
        {"quoted_bool", "true"},
        {"escaped", "line1\n\"quote\"\t\\ctrl\x01"},
        {"empty_arr", Array{}},
        {"empty_obj", Object{}},
        {"mixed", Array{1, 2.5, true, nullptr, Object{{"nested", "ok"}}}},
    };

    const auto json_path = tmp.path() / "roundtrip.json";
    ASSERT_TRUE(write_json_file(json_path, json_doc).has_value());
    auto json_back = read_yaml_file(json_path);
    ASSERT_TRUE(json_back.has_value()) << json_back.error().format();
    EXPECT_EQ(*json_back, json_doc);
    EXPECT_TRUE(json_back->at("ratio").is_float());
    EXPECT_EQ(json_back->at("escaped").as_string(), "line1\n\"quote\"\t\\ctrl\x01");

    const auto json_via_yaml = tmp.path() / "via_yaml.json";
    ASSERT_TRUE(write_yaml_file(json_via_yaml, json_doc, YamlWriteOptions{.indent = 2, .json = true}).has_value());
    auto via_yaml_back = read_yaml_file(json_via_yaml);
    ASSERT_TRUE(via_yaml_back.has_value());
    EXPECT_EQ(*via_yaml_back, json_doc);

    auto compact_json = dump_json(Object{{"a", 1}, {"b", Array{true, nullptr}}}, JsonWriteOptions{.indent = 0});
    ASSERT_TRUE(compact_json.has_value());
    EXPECT_EQ(*compact_json, "{\"a\":1,\"b\":[true,null]}\n");

    auto nan_json = dump_json(Object{{"metrics", Object{{"bad", std::numeric_limits<double>::quiet_NaN()}}}});
    ASSERT_FALSE(nan_json.has_value());
    EXPECT_EQ(nan_json.error().code, Error::Code::UnsupportedValue);
    EXPECT_EQ(nan_json.error().path, "metrics.bad");

    auto inf_json = dump_yaml(
        Object{{"limit", std::numeric_limits<double>::infinity()}},
        YamlWriteOptions{.json = true});
    ASSERT_FALSE(inf_json.has_value());
    EXPECT_EQ(inf_json.error().code, Error::Code::UnsupportedValue);
    EXPECT_EQ(inf_json.error().path, "limit");
}

TEST(YamlIoTest, CompactFlowFormatting) {
    Value doc = Object{
        {"vec3", Array{0.0, 1.5, -2.0}},
        {"five", Array{1, 2, 3, 4, 5}},
        {"six", Array{1, 2, 3, 4, 5, 6}},
        {"small_map", Object{{"x", 1}, {"y", 2}, {"z", 3}}},
        {"four_map", Object{{"a", 1}, {"b", 2}, {"c", 3}, {"d", 4}}},
        {"nested_arr", Array{Array{1, 2}, Array{3, 4}}},
    };

    // Defaults: flow_seq_max_len = 5, flow_map_max_len = 3
    auto default_yaml = dump_yaml(doc);
    ASSERT_TRUE(default_yaml.has_value());
    EXPECT_NE(default_yaml->find("vec3: [0.0, 1.5, -2.0]"), std::string::npos);
    EXPECT_NE(default_yaml->find("five: [1, 2, 3, 4, 5]"), std::string::npos);
    EXPECT_EQ(default_yaml->find("six: ["), std::string::npos);
    EXPECT_NE(default_yaml->find("small_map: {x: 1, y: 2, z: 3}"), std::string::npos);
    EXPECT_EQ(default_yaml->find("four_map: {"), std::string::npos);
    EXPECT_NE(default_yaml->find("- [1, 2]"), std::string::npos);

    // Round-trip preserves exact Value
    auto reparsed = parse_yaml(*default_yaml);
    ASSERT_TRUE(reparsed.has_value());
    EXPECT_EQ(*reparsed, doc);

    // Root map with <= 3 keys stays block-formatted
    Value small_root = Object{{"a", 1}, {"b", 2}};
    auto small_root_yaml = dump_yaml(small_root);
    ASSERT_TRUE(small_root_yaml.has_value());
    EXPECT_EQ(*small_root_yaml, "a: 1\nb: 2\n");

    // Width limit keeps overly wide scalar lists in block style
    Value wide = Object{{"long_items", Array{std::string(50, 'a'), std::string(50, 'b')}}};
    auto wide_yaml = dump_yaml(wide);
    ASSERT_TRUE(wide_yaml.has_value());
    EXPECT_EQ(wide_yaml->find("long_items: ["), std::string::npos);

    // Explicitly disabling flow style emits pure block style
    auto block_yaml = dump_yaml(doc, YamlWriteOptions{.flow_seq_max_len = 0, .flow_map_max_len = 0});
    ASSERT_TRUE(block_yaml.has_value());
    EXPECT_EQ(block_yaml->find("vec3: ["), std::string::npos);
    EXPECT_EQ(block_yaml->find("small_map: {"), std::string::npos);
    auto reparsed_block = parse_yaml(*block_yaml);
    ASSERT_TRUE(reparsed_block.has_value());
    EXPECT_EQ(*reparsed_block, doc);
}

#endif // CONFIG_HAS_YAML

#if CONFIG_HAS_LIBCONFIG

TEST(LibconfigIoTest, ParseAndFileRoundTrip) {
    TempDir tmp;

    const std::string sample = R"(
name = "service";
enabled = true;
port = 8080;
big_id = 5000000000L;
threshold = 0.75;
ports = [80, 443, 8080];
mixed = (1, "two", true, { inner = "val"; });
nested = {
  host = "localhost";
  empty_list = ();
};
)";

    auto parsed = parse_libconfig(sample);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().format();

    const Value& v = *parsed;
    ASSERT_TRUE(v.is_object());
    EXPECT_EQ(v.at("name").as_string(), "service");
    EXPECT_TRUE(v.at("enabled").as_bool());
    EXPECT_EQ(v.at("port").as_int(), 8080);
    EXPECT_EQ(v.at("big_id").as_int(), 5000000000LL);
    EXPECT_DOUBLE_EQ(v.at("threshold").as_float(), 0.75);
    EXPECT_EQ(v.at("ports").as_array().size(), 3U);
    EXPECT_EQ(v.at("ports")[2].as_int(), 8080);
    EXPECT_EQ(v.at("mixed")[3].at("inner").as_string(), "val");
    EXPECT_TRUE(v.at("nested").at("empty_list").is_array());
    EXPECT_TRUE(v.at("nested").at("empty_list").empty());

    Value original = Object{
        {"title", "ConfigTest"},
        {"active", true},
        {"count", 10},
        {"large", std::int64_t{9'000'000'000LL}},
        {"rate", 2.25},
        {"int_arr", Array{1, 2, 3}},
        {"promoted_int64_arr", Array{1, std::int64_t{5'000'000'000LL}}},
        {"str_arr", Array{"a", "b"}},
        {"empty_arr", Array{}},
        {"hetero", Array{1, "x", false, Object{{"k", 99}}}},
        {"db", Object{{"host", "db.local"}, {"port", 5432}}},
    };

    const auto cfg_path = tmp.path() / "roundtrip.cfg";
    ASSERT_TRUE(write_libconfig_file(cfg_path, original).has_value());

    auto read_res = read_libconfig_file(cfg_path);
    ASSERT_TRUE(read_res.has_value()) << read_res.error().format();
    EXPECT_EQ(*read_res, original);
}

TEST(LibconfigIoTest, NullPoliciesAndErrors) {
    TempDir tmp;

    Value with_null = Object{
        {"keep", 1},
        {"drop_me", nullptr},
    };

    auto err_null = dump_libconfig(with_null);
    ASSERT_FALSE(err_null.has_value());
    EXPECT_EQ(err_null.error().code, Error::Code::UnsupportedValue);

    auto skip_null = dump_libconfig(with_null, {.null_policy = LibconfigNullPolicy::Skip});
    ASSERT_TRUE(skip_null.has_value());
    auto reparsed_skip = parse_libconfig(*skip_null);
    ASSERT_TRUE(reparsed_skip.has_value());
    EXPECT_TRUE(reparsed_skip->contains("keep"));
    EXPECT_FALSE(reparsed_skip->contains("drop_me"));

    auto empty_str_null = dump_libconfig(with_null, {.null_policy = LibconfigNullPolicy::EmptyString});
    ASSERT_TRUE(empty_str_null.has_value());
    auto reparsed_empty = parse_libconfig(*empty_str_null);
    ASSERT_TRUE(reparsed_empty.has_value());
    EXPECT_EQ(reparsed_empty->at("drop_me").as_string(), "");

    auto bad_root = dump_libconfig(Value{Array{1, 2, 3}});
    ASSERT_FALSE(bad_root.has_value());
    EXPECT_EQ(bad_root.error().code, Error::Code::InvalidStructure);

    auto nan_val = dump_libconfig(Object{{"bad", std::numeric_limits<double>::quiet_NaN()}});
    ASSERT_FALSE(nan_val.has_value());
    EXPECT_EQ(nan_val.error().code, Error::Code::UnsupportedValue);

    auto bad_name = dump_libconfig(Object{{"123invalid", 1}});
    ASSERT_FALSE(bad_name.has_value());
    EXPECT_EQ(bad_name.error().code, Error::Code::InvalidStructure);

    auto missing = read_libconfig_file(tmp.path() / "missing.cfg");
    ASSERT_FALSE(missing.has_value());
    EXPECT_EQ(missing.error().code, Error::Code::FileIO);

    auto syntax_err = parse_libconfig("a = ;");
    ASSERT_FALSE(syntax_err.has_value());
    EXPECT_EQ(syntax_err.error().code, Error::Code::Parse);
    EXPECT_GT(syntax_err.error().line, 0);
}

#endif // CONFIG_HAS_LIBCONFIG

#if CONFIG_HAS_TOML

TEST(TomlIoTest, ParseAndFileRoundTrip) {
    TempDir tmp;

    const std::string sample = R"(
title = "TOML Example"
enabled = true
count = -42
big_num = 5000000000
pi = 3.14159
pos_inf = inf
neg_inf = -inf
not_a_num = nan
release_date = 2026-12-03
release_time = 13:20:00
created_at = 2026-12-03T13:20:00Z
tags = ["alpha", "beta"]
mixed = [1, "two", true, [3, 4]]

[server]
host = "localhost"
port = 8080

[[products]]
name = "Hammer"
sku = 738594937

[[products]]
name = "Nail"
sku = 284758393
)";

    auto parsed = parse_toml(sample);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().format();

    const Value& v = *parsed;
    ASSERT_TRUE(v.is_object());
    EXPECT_EQ(v.at("title").as_string(), "TOML Example");
    EXPECT_TRUE(v.at("enabled").as_bool());
    EXPECT_EQ(v.at("count").as_int(), -42);
    EXPECT_EQ(v.at("big_num").as_int(), 5000000000LL);
    EXPECT_DOUBLE_EQ(v.at("pi").as_float(), 3.14159);
    EXPECT_TRUE(std::isinf(v.at("pos_inf").as_float()) && v.at("pos_inf").as_float() > 0);
    EXPECT_TRUE(std::isinf(v.at("neg_inf").as_float()) && v.at("neg_inf").as_float() < 0);
    EXPECT_TRUE(std::isnan(v.at("not_a_num").as_float()));
    EXPECT_EQ(v.at("release_date").as_string(), "2026-12-03");
    EXPECT_EQ(v.at("release_time").as_string(), "13:20:00");
    EXPECT_EQ(v.at("created_at").as_string(), "2026-12-03T13:20:00Z");
    EXPECT_EQ(v.at("mixed")[3][1].as_int(), 4);
    EXPECT_EQ(v.at("server").at("host").as_string(), "localhost");
    EXPECT_EQ(v.at("products").size(), 2U);
    EXPECT_EQ(v.at("products")[1].at("name").as_string(), "Nail");

    Value original = Object{
        {"app", "toml_demo"},
        {"active", false},
        {"workers", 8},
        {"large", std::int64_t{9'000'000'000LL}},
        {"ratio", 1.25},
        {"empty_arr", Array{}},
        {"hetero", Array{1, "x", true, Object{{"nested", 7}}}},
        {"db", Object{{"host", "db.local"}, {"port", 5432}}},
    };

    const auto toml_path = tmp.path() / "roundtrip.toml";
    ASSERT_TRUE(write_toml_file(toml_path, original).has_value());

    auto read_res = read_toml_file(toml_path);
    ASSERT_TRUE(read_res.has_value()) << read_res.error().format();
    EXPECT_EQ(*read_res, original);
}

TEST(TomlIoTest, NullPoliciesAndErrors) {
    TempDir tmp;

    Value with_null = Object{
        {"keep", 1},
        {"drop_me", nullptr},
        {"arr", Array{1, nullptr, 2}},
    };

    auto err_null = dump_toml(with_null);
    ASSERT_FALSE(err_null.has_value());
    EXPECT_EQ(err_null.error().code, Error::Code::UnsupportedValue);

    auto skip_null = dump_toml(with_null, {.null_policy = TomlNullPolicy::Skip});
    ASSERT_TRUE(skip_null.has_value());
    auto reparsed_skip = parse_toml(*skip_null);
    ASSERT_TRUE(reparsed_skip.has_value());
    EXPECT_TRUE(reparsed_skip->contains("keep"));
    EXPECT_FALSE(reparsed_skip->contains("drop_me"));
    EXPECT_EQ(reparsed_skip->at("arr").size(), 2U);

    auto empty_str_null = dump_toml(with_null, {.null_policy = TomlNullPolicy::EmptyString});
    ASSERT_TRUE(empty_str_null.has_value());
    auto reparsed_empty = parse_toml(*empty_str_null);
    ASSERT_TRUE(reparsed_empty.has_value());
    EXPECT_EQ(reparsed_empty->at("drop_me").as_string(), "");
    EXPECT_EQ(reparsed_empty->at("arr")[1].as_string(), "");

    auto bad_root = dump_toml(Value{Array{1, 2, 3}});
    ASSERT_FALSE(bad_root.has_value());
    EXPECT_EQ(bad_root.error().code, Error::Code::InvalidStructure);

    auto missing = read_toml_file(tmp.path() / "missing.toml");
    ASSERT_FALSE(missing.has_value());
    EXPECT_EQ(missing.error().code, Error::Code::FileIO);

    auto syntax_err = parse_toml("a = [1, 2\n");
    ASSERT_FALSE(syntax_err.has_value());
    EXPECT_EQ(syntax_err.error().code, Error::Code::Parse);
    EXPECT_GT(syntax_err.error().line, 0);
}

#endif // CONFIG_HAS_TOML

} // namespace
