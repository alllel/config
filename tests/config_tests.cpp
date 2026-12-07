#include "config/config.hpp"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {

int g_failures = 0;

void check_impl(bool condition, const char* expr, int line) {
    if (!condition) {
        std::cerr << "FAIL [line " << line << "]: " << expr << '\n';
        ++g_failures;
    }
}

#define CHECK(expr) check_impl(static_cast<bool>(expr), #expr, __LINE__)

struct TempDir {
    std::filesystem::path path;

    TempDir() {
        path = std::filesystem::temp_directory_path() / "config_cpp23_tests";
        std::filesystem::create_directories(path);
    }

    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

void test_core_types() {
    using namespace config;

    // Default / Null
    Value v_null;
    CHECK(v_null.is_null());
    CHECK(v_null == Value{nullptr});
    CHECK(v_null == Value{Null{}});
    CHECK(v_null.empty());
    CHECK(v_null.size() == 0);

    // Scalars & overload disambiguation (const char* must NOT convert to bool)
    Value v_bool = true;
    CHECK(v_bool.is_bool());
    CHECK(v_bool.as_bool() == true);

    Value v_int = 42;
    CHECK(v_int.is_int());
    CHECK(v_int.is_number());
    CHECK(v_int.as_int() == 42);
    CHECK(v_int.as_number() == 42.0);

    Value v_float = 3.5;
    CHECK(v_float.is_float());
    CHECK(v_float.is_number());
    CHECK(v_float.as_float() == 3.5);
    CHECK(v_float.as_number() == 3.5);

    Value v_cstr = "hello";
    CHECK(v_cstr.is_string());
    CHECK(v_cstr.as_string() == "hello");
    CHECK(v_cstr.as_string().underlying() == std::string("hello"));

    // Thin wrapper underlying access with deducing this
    String s("world");
    s.underlying().push_back('!');
    CHECK(s == "world!");

    Array arr{1, "two", true, nullptr};
    CHECK(arr.size() == 4);
    CHECK(arr[0].as_int() == 1);
    CHECK(arr.at(1).as_string() == "two");
    CHECK(arr.underlying().size() == 4);

    Object obj{
        {"host", "localhost"},
        {"port", 8080},
        {"enabled", true},
    };
    CHECK(obj.size() == 3);
    CHECK(obj.contains("host"));
    CHECK(!obj.contains("missing"));
    CHECK(obj.at("port").as_int() == 8080);
    CHECK(obj.underlying().size() == 3);

    // Value indexing & Null -> Object auto-promotion
    Value root;
    root["server"]["host"] = "127.0.0.1";
    root["server"]["ports"] = Array{80, 443};
    CHECK(root.is_object());
    CHECK(root.contains("server"));
    CHECK(root.at("server").at("host").as_string() == "127.0.0.1");
    CHECK(root.at("server").at("ports")[1].as_int() == 443);

    // Out-of-range check
    bool threw = false;
    try {
        (void)root.at("nonexistent");
    } catch (const std::out_of_range&) {
        threw = true;
    }
    CHECK(threw);

    // Visitation via Value::visit + Overloaded
    std::string kind = v_int.visit(Overloaded{
        [](Null) -> std::string { return "null"; },
        [](bool) -> std::string { return "bool"; },
        [](std::int64_t) -> std::string { return "int"; },
        [](double) -> std::string { return "float"; },
        [](const String&) -> std::string { return "string"; },
        [](const Array&) -> std::string { return "array"; },
        [](const Object&) -> std::string { return "object"; },
    });
    CHECK(kind == "int");

    // Stream formatting
    std::ostringstream oss;
    oss << Value{Array{1, "a", true, nullptr}};
    CHECK(oss.str() == "[1, \"a\", true, null]");
}

#if CONFIG_HAS_YAML
void test_yaml_parse_and_roundtrip(const TempDir& tmp) {
    using namespace config;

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
    CHECK(parsed.has_value());
    if (!parsed) {
        std::cerr << "YAML parse error: " << parsed.error().format() << '\n';
        return;
    }

    const Value& v = *parsed;
    CHECK(v.is_object());
    CHECK(v.at("null_val").is_null());
    CHECK(v.at("tilde_null").is_null());
    CHECK(v.at("bool_true").is_bool() && v.at("bool_true").as_bool() == true);
    CHECK(v.at("bool_false").is_bool() && v.at("bool_false").as_bool() == false);
    CHECK(v.at("int_dec").is_int() && v.at("int_dec").as_int() == -42);
    CHECK(v.at("int_hex").is_int() && v.at("int_hex").as_int() == 42);
    CHECK(v.at("int_oct").is_int() && v.at("int_oct").as_int() == 42);
    CHECK(v.at("float_val").is_float() && v.at("float_val").as_float() == 3.14);
    CHECK(v.at("float_whole").is_float() && v.at("float_whole").as_float() == 1.0);
    CHECK(v.at("float_pos_inf").is_float() && std::isinf(v.at("float_pos_inf").as_float()) &&
          v.at("float_pos_inf").as_float() > 0);
    CHECK(v.at("float_neg_inf").is_float() && std::isinf(v.at("float_neg_inf").as_float()) &&
          v.at("float_neg_inf").as_float() < 0);
    CHECK(v.at("float_nan").is_float() && std::isnan(v.at("float_nan").as_float()));
    CHECK(v.at("str_plain").is_string() && v.at("str_plain").as_string() == "hello");
    CHECK(v.at("str_like_bool").is_string() && v.at("str_like_bool").as_string() == "true");
    CHECK(v.at("str_like_int").is_string() && v.at("str_like_int").as_string() == "42");
    CHECK(v.at("str_like_null").is_string() && v.at("str_like_null").as_string() == "null");
    CHECK(v.at("str_empty").is_string() && v.at("str_empty").as_string() == "");
    CHECK(v.at("str_inf_word").is_string() && v.at("str_inf_word").as_string() == "inf");
    CHECK(v.at("str_nan_word").is_string() && v.at("str_nan_word").as_string() == "nan");

    // Build a NaN-free Value for strict equality round-trip via file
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

    const auto yaml_path = tmp.path / "roundtrip.yaml";
    auto write_res = write_yaml_file(yaml_path, original);
    CHECK(write_res.has_value());

    auto read_res = read_yaml_file(yaml_path);
    CHECK(read_res.has_value());
    if (read_res) {
        CHECK(*read_res == original);
        CHECK(read_res->at("ratio").is_float());
        CHECK(read_res->at("quoted_bool").is_string());
        CHECK(read_res->at("quoted_int").is_string());
        CHECK(read_res->at("quoted_null").is_string());
        CHECK(read_res->at("empty_str").is_string());
    }

    // Pure JSON output via write_json_file, dump_json, and YamlWriteOptions{.json = true}
    Value json_doc = original;
    json_doc["escaped"] = "line1\n\"quote\"\t\\ctrl\x01";
    json_doc["empty_arr"] = Array{};
    json_doc["empty_obj"] = Object{};

    const auto json_path = tmp.path / "roundtrip.json";
    CHECK(write_json_file(json_path, json_doc).has_value());
    auto json_back = read_yaml_file(json_path);
    CHECK(json_back.has_value());
    if (json_back) {
        CHECK(*json_back == json_doc);
        CHECK(json_back->at("ratio").is_float());
        CHECK(json_back->at("escaped").as_string() == "line1\n\"quote\"\t\\ctrl\x01");
    }

    // YamlWriteOptions{.json = true} matches dump_json()
    const auto json_via_yaml_path = tmp.path / "via_yaml.json";
    CHECK(write_yaml_file(json_via_yaml_path, json_doc, YamlWriteOptions{.indent = 2, .json = true}).has_value());
    auto json_via_yaml_back = read_yaml_file(json_via_yaml_path);
    CHECK(json_via_yaml_back.has_value() && *json_via_yaml_back == json_doc);

    // Compact JSON (indent = 0)
    auto compact_json = dump_json(Object{{"a", 1}, {"b", Array{true, nullptr}}}, JsonWriteOptions{.indent = 0});
    CHECK(compact_json.has_value());
    if (compact_json) {
        CHECK(*compact_json == "{\"a\":1,\"b\":[true,null]}\n");
    }

    // Strict RFC 8259: NaN and +/-Inf are rejected with exact path
    auto nan_json = dump_json(Object{{"metrics", Object{{"bad", std::numeric_limits<double>::quiet_NaN()}}}});
    CHECK(!nan_json.has_value());
    CHECK(nan_json.error().code == Error::Code::UnsupportedValue);
    CHECK(nan_json.error().path == "metrics.bad");

    auto inf_json = dump_yaml(
        Object{{"limit", std::numeric_limits<double>::infinity()}},
        YamlWriteOptions{.json = true});
    CHECK(!inf_json.has_value());
    CHECK(inf_json.error().code == Error::Code::UnsupportedValue);
    CHECK(inf_json.error().path == "limit");

    // Error handling tests
    auto missing = read_yaml_file(tmp.path / "does_not_exist.yaml");
    CHECK(!missing.has_value());
    CHECK(missing.error().code == Error::Code::FileIO);

    auto bad_yaml = parse_yaml("a: [1, 2\n");
    CHECK(!bad_yaml.has_value());
    CHECK(bad_yaml.error().code == Error::Code::Parse);
}
#endif // CONFIG_HAS_YAML

#if CONFIG_HAS_LIBCONFIG
void test_libconfig_parse_and_roundtrip(const TempDir& tmp) {
    using namespace config;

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
    CHECK(parsed.has_value());
    if (!parsed) {
        std::cerr << "libconfig parse error: " << parsed.error().format() << '\n';
        return;
    }

    const Value& v = *parsed;
    CHECK(v.is_object());
    CHECK(v.at("name").as_string() == "service");
    CHECK(v.at("enabled").as_bool() == true);
    CHECK(v.at("port").as_int() == 8080);
    CHECK(v.at("big_id").as_int() == 5000000000LL);
    CHECK(v.at("threshold").as_float() == 0.75);
    CHECK(v.at("ports").as_array().size() == 3);
    CHECK(v.at("ports")[2].as_int() == 8080);
    CHECK(v.at("mixed")[3].at("inner").as_string() == "val");
    CHECK(v.at("nested").at("empty_list").is_array());
    CHECK(v.at("nested").at("empty_list").empty());

    // Round-trip file test including int32/int64 mixed array promotion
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

    const auto cfg_path = tmp.path / "roundtrip.cfg";
    auto write_res = write_libconfig_file(cfg_path, original);
    CHECK(write_res.has_value());
    if (!write_res) {
        std::cerr << "libconfig write error: " << write_res.error().format() << '\n';
        return;
    }

    auto read_res = read_libconfig_file(cfg_path);
    CHECK(read_res.has_value());
    if (read_res) {
        CHECK(*read_res == original);
    }

    // Null policy tests
    Value with_null = Object{
        {"keep", 1},
        {"drop_me", nullptr},
    };

    auto err_null = dump_libconfig(with_null);
    CHECK(!err_null.has_value());
    CHECK(err_null.error().code == Error::Code::UnsupportedValue);

    auto skip_null = dump_libconfig(with_null, {.null_policy = LibconfigNullPolicy::Skip});
    CHECK(skip_null.has_value());
    if (skip_null) {
        auto reparsed = parse_libconfig(*skip_null);
        CHECK(reparsed.has_value());
        CHECK(reparsed->contains("keep"));
        CHECK(!reparsed->contains("drop_me"));
    }

    auto empty_str_null = dump_libconfig(with_null, {.null_policy = LibconfigNullPolicy::EmptyString});
    CHECK(empty_str_null.has_value());
    if (empty_str_null) {
        auto reparsed = parse_libconfig(*empty_str_null);
        CHECK(reparsed.has_value());
        CHECK(reparsed->at("drop_me").as_string() == "");
    }

    // Error cases
    auto bad_root = dump_libconfig(Value{Array{1, 2, 3}});
    CHECK(!bad_root.has_value());
    CHECK(bad_root.error().code == Error::Code::InvalidStructure);

    auto nan_val = dump_libconfig(Object{{"bad", std::numeric_limits<double>::quiet_NaN()}});
    CHECK(!nan_val.has_value());
    CHECK(nan_val.error().code == Error::Code::UnsupportedValue);

    auto bad_name = dump_libconfig(Object{{"123invalid", 1}});
    CHECK(!bad_name.has_value());
    CHECK(bad_name.error().code == Error::Code::InvalidStructure);

    auto missing = read_libconfig_file(tmp.path / "missing.cfg");
    CHECK(!missing.has_value());
    CHECK(missing.error().code == Error::Code::FileIO);

    auto syntax_err = parse_libconfig("a = ;");
    CHECK(!syntax_err.has_value());
    CHECK(syntax_err.error().code == Error::Code::Parse);
    CHECK(syntax_err.error().line > 0);
}
#endif // CONFIG_HAS_LIBCONFIG

#if CONFIG_HAS_TOML
void test_toml_parse_and_roundtrip(const TempDir& tmp) {
    using namespace config;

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
    CHECK(parsed.has_value());
    if (!parsed) {
        std::cerr << "TOML parse error: " << parsed.error().format() << '\n';
        return;
    }

    const Value& v = *parsed;
    CHECK(v.is_object());
    CHECK(v.at("title").as_string() == "TOML Example");
    CHECK(v.at("enabled").as_bool() == true);
    CHECK(v.at("count").as_int() == -42);
    CHECK(v.at("big_num").as_int() == 5000000000LL);
    CHECK(v.at("pi").as_float() == 3.14159);
    CHECK(std::isinf(v.at("pos_inf").as_float()) && v.at("pos_inf").as_float() > 0);
    CHECK(std::isinf(v.at("neg_inf").as_float()) && v.at("neg_inf").as_float() < 0);
    CHECK(std::isnan(v.at("not_a_num").as_float()));
    CHECK(v.at("release_date").is_string() && v.at("release_date").as_string() == "2026-12-03");
    CHECK(v.at("release_time").is_string() && v.at("release_time").as_string() == "13:20:00");
    CHECK(v.at("created_at").is_string() && v.at("created_at").as_string() == "2026-12-03T13:20:00Z");
    CHECK(v.at("mixed")[3][1].as_int() == 4);
    CHECK(v.at("server").at("host").as_string() == "localhost");
    CHECK(v.at("products").size() == 2);
    CHECK(v.at("products")[1].at("name").as_string() == "Nail");

    // Round-trip file test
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

    const auto toml_path = tmp.path / "roundtrip.toml";
    auto write_res = write_toml_file(toml_path, original);
    CHECK(write_res.has_value());
    if (!write_res) {
        std::cerr << "TOML write error: " << write_res.error().format() << '\n';
        return;
    }

    auto read_res = read_toml_file(toml_path);
    CHECK(read_res.has_value());
    if (read_res) {
        CHECK(*read_res == original);
    }

    // Null policy tests
    Value with_null = Object{
        {"keep", 1},
        {"drop_me", nullptr},
        {"arr", Array{1, nullptr, 2}},
    };

    auto err_null = dump_toml(with_null);
    CHECK(!err_null.has_value());
    CHECK(err_null.error().code == Error::Code::UnsupportedValue);

    auto skip_null = dump_toml(with_null, {.null_policy = TomlNullPolicy::Skip});
    CHECK(skip_null.has_value());
    if (skip_null) {
        auto reparsed = parse_toml(*skip_null);
        CHECK(reparsed.has_value());
        CHECK(reparsed->contains("keep"));
        CHECK(!reparsed->contains("drop_me"));
        CHECK(reparsed->at("arr").size() == 2);
    }

    auto empty_str_null = dump_toml(with_null, {.null_policy = TomlNullPolicy::EmptyString});
    CHECK(empty_str_null.has_value());
    if (empty_str_null) {
        auto reparsed = parse_toml(*empty_str_null);
        CHECK(reparsed.has_value());
        CHECK(reparsed->at("drop_me").as_string() == "");
        CHECK(reparsed->at("arr")[1].as_string() == "");
    }

    // Error cases
    auto bad_root = dump_toml(Value{Array{1, 2, 3}});
    CHECK(!bad_root.has_value());
    CHECK(bad_root.error().code == Error::Code::InvalidStructure);

    auto missing = read_toml_file(tmp.path / "missing.toml");
    CHECK(!missing.has_value());
    CHECK(missing.error().code == Error::Code::FileIO);

    auto syntax_err = parse_toml("a = [1, 2\n");
    CHECK(!syntax_err.has_value());
    CHECK(syntax_err.error().code == Error::Code::Parse);
    CHECK(syntax_err.error().line > 0);
}
#endif // CONFIG_HAS_TOML

void test_cross_format_conversion(const TempDir& tmp) {
    using namespace config;
    (void)tmp;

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
        const auto yaml_path = tmp.path / "cross.yaml";
        CHECK(write_yaml_file(yaml_path, current).has_value());
        auto from_yaml = read_yaml_file(yaml_path);
        CHECK(from_yaml.has_value());
        if (!from_yaml) {
            return;
        }
        current = std::move(*from_yaml);
    }
#endif

#if CONFIG_HAS_LIBCONFIG
    {
        const auto cfg_path = tmp.path / "cross.cfg";
        CHECK(write_libconfig_file(cfg_path, current).has_value());
        auto from_cfg = read_libconfig_file(cfg_path);
        CHECK(from_cfg.has_value());
        if (!from_cfg) {
            return;
        }
        current = std::move(*from_cfg);
    }
#endif

#if CONFIG_HAS_TOML
    {
        const auto toml_path = tmp.path / "cross.toml";
        CHECK(write_toml_file(toml_path, current).has_value());
        auto from_toml = read_toml_file(toml_path);
        CHECK(from_toml.has_value());
        if (!from_toml) {
            return;
        }
        current = std::move(*from_toml);
    }
#endif

    CHECK(current == doc);
}

void write_text_file(const std::filesystem::path& path, std::string_view text) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
}

void test_auto_detect_io(const TempDir& tmp) {
    using namespace config;

    // Runtime feature query matches compile-time feature macros
    CHECK(is_format_supported(Format::Yaml) == (CONFIG_HAS_YAML != 0));
    CHECK(is_format_supported(Format::Libconfig) == (CONFIG_HAS_LIBCONFIG != 0));
    CHECK(is_format_supported(Format::Toml) == (CONFIG_HAS_TOML != 0));

    // Extension detection (case-insensitive)
    CHECK(detect_format("a.yaml") == Format::Yaml);
    CHECK(detect_format("a.YML") == Format::Yaml);
    CHECK(detect_format("a.JSON") == Format::Yaml);
    CHECK(detect_format("a.toml") == Format::Toml);
    CHECK(detect_format("a.TOML") == Format::Toml);
    CHECK(detect_format("a.cfg") == Format::Libconfig);
    CHECK(detect_format("a.CONF") == Format::Libconfig);
    CHECK(detect_format("a.libconfig") == Format::Libconfig);
    CHECK(detect_format("a.ini") == Format::Libconfig);
    CHECK(detect_format("a.INI") == Format::Libconfig);
    CHECK(!detect_format("a.txt").has_value());
    CHECK(!detect_format("no_extension").has_value());

    const Value expected = Object{
        {"server", Object{
            {"host", "localhost"},
            {"port", 8080},
        }},
    };

    // By recognized extension (and disabled-format error reporting)
    const auto yaml_path = tmp.path / "auto.yml";
    const auto json_path = tmp.path / "auto.json";
    const auto cfg_path = tmp.path / "auto.cfg";
    const auto toml_path = tmp.path / "auto.toml";

    write_text_file(yaml_path, "server:\n  host: localhost\n  port: 8080\n");
    write_text_file(json_path, R"({"server": {"host": "localhost", "port": 8080}})");
    write_text_file(cfg_path, "server = { host = \"localhost\"; port = 8080; };\n");
    write_text_file(toml_path, "[server]\nhost = \"localhost\"\nport = 8080\n");

#if CONFIG_HAS_YAML
    CHECK(read_file(yaml_path) == expected);
    CHECK(read_file(json_path) == expected);
#else
    {
        auto r = read_file(yaml_path);
        CHECK(!r.has_value() && r.error().code == Error::Code::UnsupportedValue);
    }
#endif

#if CONFIG_HAS_LIBCONFIG
    CHECK(read_file(cfg_path) == expected);
#else
    {
        auto r = read_file(cfg_path);
        CHECK(!r.has_value() && r.error().code == Error::Code::UnsupportedValue);
    }
#endif

#if CONFIG_HAS_TOML
    CHECK(read_file(toml_path) == expected);
#else
    {
        auto r = read_file(toml_path);
        CHECK(!r.has_value() && r.error().code == Error::Code::UnsupportedValue);
    }
#endif

    // Extensionless / unknown extension probing for enabled formats
    const auto unknown_toml = tmp.path / "settings_toml";
    const auto unknown_cfg = tmp.path / "settings_cfg.dat";
    const auto unknown_yaml = tmp.path / "settings_yaml.txt";
    const auto unknown_json = tmp.path / "settings_json";

    write_text_file(unknown_toml, "[server]\nhost = \"localhost\"\nport = 8080\n");
    write_text_file(unknown_cfg, "server = { host = \"localhost\"; port = 8080; };\n");
    write_text_file(unknown_yaml, "server:\n  host: localhost\n  port: 8080\n");
    write_text_file(unknown_json, R"({"server": {"host": "localhost", "port": 8080}})");

#if CONFIG_HAS_TOML
    CHECK(read_file(unknown_toml) == expected);
    CHECK(parse_any("[server]\nhost = \"localhost\"\nport = 8080\n") == expected);
#endif
#if CONFIG_HAS_LIBCONFIG
    CHECK(read_file(unknown_cfg) == expected);
    CHECK(parse_any("server = { host = \"localhost\"; port = 8080; };") == expected);
#endif
#if CONFIG_HAS_YAML
    CHECK(read_file(unknown_yaml) == expected);
    CHECK(read_file(unknown_json) == expected);
    CHECK(parse_any("server:\n  host: localhost\n  port: 8080\n") == expected);
    CHECK(parse_any(R"({"server": {"host": "localhost", "port": 8080}})") == expected);
#endif

    // Mismatched extension: TOML inside a .conf file
#if CONFIG_HAS_TOML
    const auto mismatched = tmp.path / "actually_toml.conf";
    write_text_file(mismatched, "[server]\nhost = \"localhost\"\nport = 8080\n");

    auto strict_res = read_file(mismatched); // strict_extension = true by default
    CHECK(!strict_res.has_value());
#if CONFIG_HAS_LIBCONFIG
    CHECK(strict_res.error().code == Error::Code::Parse);
#else
    CHECK(strict_res.error().code == Error::Code::UnsupportedValue);
#endif

    auto fallback_res = read_file(mismatched, AutoReadOptions{.strict_extension = false});
    CHECK(fallback_res.has_value());
    if (fallback_res) {
        CHECK(*fallback_res == expected);
    }
#endif

    // Malformed inputs must NOT silently parse as a bare YAML string during probing
    const auto broken_unknown = tmp.path / "broken.txt";
    write_text_file(broken_unknown, "a = [1, 2\n");
    auto broken_res = read_file(broken_unknown);
    CHECK(!broken_res.has_value());
#if CONFIG_HAS_YAML || CONFIG_HAS_LIBCONFIG || CONFIG_HAS_TOML
    CHECK(broken_res.error().code == Error::Code::Parse);
#else
    CHECK(broken_res.error().code == Error::Code::UnsupportedValue);
#endif

    auto broken_cfg_like = parse_any("a = ;");
    CHECK(!broken_cfg_like.has_value());
#if CONFIG_HAS_YAML || CONFIG_HAS_LIBCONFIG || CONFIG_HAS_TOML
    CHECK(broken_cfg_like.error().code == Error::Code::Parse);
#else
    CHECK(broken_cfg_like.error().code == Error::Code::UnsupportedValue);
#endif

    // Opting into allow_yaml_scalar_fallback accepts bare scalars when YAML is enabled
#if CONFIG_HAS_YAML
    auto scalar_res = parse_any("hello world", AutoReadOptions{.allow_yaml_scalar_fallback = true});
    CHECK(scalar_res.has_value());
    if (scalar_res) {
        CHECK(scalar_res->as_string() == "hello world");
    }
#endif

    // Missing file and directory return FileIO
    auto missing = read_file(tmp.path / "nonexistent_file");
    CHECK(!missing.has_value());
    CHECK(missing.error().code == Error::Code::FileIO);

    auto dir_res = read_file(tmp.path);
    CHECK(!dir_res.has_value());
    CHECK(dir_res.error().code == Error::Code::FileIO);
}

void test_complex_path_indexing() {
    using namespace config;

    // Auto-creating nested objects via dotted path
    Value cfg;
    cfg["server.host"] = "localhost";
    cfg["server.port"] = 8080;
    cfg["server.tls.enabled"] = true;
    cfg["server.endpoints"] = Array{"/health", "/metrics"};
    cfg["products"] = Array{
        Object{{"name", "Hammer"}, {"sku", 100}},
        Object{{"name", "Nail"}, {"sku", 200}},
    };
    cfg["matrix"] = Array{
        Array{1, 2},
        Array{3, 4},
    };

    // Mutable and const indexing via complex paths
    CHECK(cfg["server.host"].as_string() == "localhost");
    CHECK(cfg["server.port"].as_int() == 8080);
    CHECK(cfg["server.tls.enabled"].as_bool() == true);
    CHECK(cfg["server.endpoints[0]"].as_string() == "/health");
    CHECK(cfg["server.endpoints[1]"].as_string() == "/metrics");
    CHECK(cfg["products[1].name"].as_string() == "Nail");
    CHECK(cfg["matrix[1][0]"].as_int() == 3);

    // Mutate nested element through complex path
    cfg["products[1].name"] = "Bolt";
    CHECK(cfg.at("products[1].name").as_string() == "Bolt");

    // Const access (including const operator[] and numeric index 0 disambiguation)
    const Value& ccfg = cfg;
    CHECK(ccfg["server.host"].as_string() == "localhost");
    CHECK(ccfg["server.endpoints[0]"].as_string() == "/health");
    CHECK(ccfg["products"][0]["name"].as_string() == "Hammer");
    CHECK(ccfg["products"]["[0].sku"].as_int() == 100);
    CHECK(ccfg.contains("server.tls.enabled"));
    CHECK(ccfg.contains("products[1].sku"));
    CHECK(!ccfg.contains("products[9].sku"));
    CHECK(!ccfg.contains("server.missing.key"));

    // Non-throwing find()
    const Value* found = ccfg.find("server.port");
    CHECK(found != nullptr && found->as_int() == 8080);
    CHECK(ccfg.find("server.port.sub") == nullptr);
    CHECK(ccfg.find("server.endpoints[5]") == nullptr);

    Value* mut_found = cfg.find("server.port");
    CHECK(mut_found != nullptr);
    *mut_found = 9090;
    CHECK(ccfg["server.port"].as_int() == 9090);

    // Exact literal key with a dot takes precedence
    Value literal_dot = Object{
        {"a.b", 123},
        {"a", Object{{"b", 456}}},
    };
    CHECK(literal_dot["a.b"].as_int() == 123);
    CHECK(literal_dot.at("a.b").as_int() == 123);
    CHECK(literal_dot.find("a.b") != nullptr && literal_dot.find("a.b")->as_int() == 123);

    // Malformed paths fail cleanly without mutating
    const Value snapshot = cfg;
    for (std::string_view bad : {".server", "server.", "server..host", "matrix[]", "matrix[-1]", "matrix[0", "matrix[0]x"}) {
        CHECK(ccfg.find(bad) == nullptr);
        CHECK(!ccfg.contains(bad));

        bool threw_at = false;
        try {
            (void)ccfg.at(bad);
        } catch (const std::out_of_range&) {
            threw_at = true;
        }
        CHECK(threw_at);

        bool threw_idx = false;
        try {
            (void)cfg[bad];
        } catch (const std::out_of_range&) {
            threw_idx = true;
        }
        CHECK(threw_idx);
    }
    CHECK(cfg == snapshot);

    // Const operator[] throws std::out_of_range on missing key
    bool threw_missing = false;
    try {
        (void)ccfg["server.nonexistent"];
    } catch (const std::out_of_range&) {
        threw_missing = true;
    }
    CHECK(threw_missing);
}

void test_value_conversions() {
    using namespace config;

    // to_bool()
    CHECK(Value{true}.to_bool() == true);
    CHECK(Value{false}.to_bool() == false);
    CHECK(Value{1}.to_bool() == true);
    CHECK(Value{0}.to_bool() == false);
    CHECK(!Value{2}.to_bool().has_value());
    CHECK(Value{"true"}.to_bool() == true);
    CHECK(Value{"  YES  "}.to_bool() == true);
    CHECK(Value{"On"}.to_bool() == true);
    CHECK(Value{"1"}.to_bool() == true);
    CHECK(Value{"false"}.to_bool() == false);
    CHECK(Value{"no"}.to_bool() == false);
    CHECK(Value{"OFF"}.to_bool() == false);
    CHECK(Value{"0"}.to_bool() == false);
    CHECK(!Value{"maybe"}.to_bool().has_value());
    CHECK(!Value{nullptr}.to_bool().has_value());
    CHECK(!Value{Array{}}.to_bool().has_value());

    // to_int()
    CHECK(Value{42}.to_int() == 42);
    CHECK(Value{true}.to_int() == 1);
    CHECK(Value{false}.to_int() == 0);
    CHECK(Value{42.0}.to_int() == 42);
    CHECK(Value{-7.0}.to_int() == -7);
    CHECK(!Value{3.5}.to_int().has_value());
    CHECK(!Value{std::numeric_limits<double>::infinity()}.to_int().has_value());
    CHECK(Value{" -42 "}.to_int() == -42);
    CHECK(Value{"+123"}.to_int() == 123);
    CHECK(Value{"0x2a"}.to_int() == 42);
    CHECK(Value{"-0x2A"}.to_int() == -42);
    CHECK(Value{"0o52"}.to_int() == 42);
    CHECK(Value{"-9223372036854775808"}.to_int() == std::numeric_limits<std::int64_t>::min());
    CHECK(Value{"9223372036854775807"}.to_int() == std::numeric_limits<std::int64_t>::max());
    CHECK(!Value{"9223372036854775808"}.to_int().has_value());
    CHECK(!Value{"42abc"}.to_int().has_value());
    CHECK(!Value{"+-42"}.to_int().has_value());
    CHECK(!Value{nullptr}.to_int().has_value());

    // to_number()
    CHECK(Value{3.25}.to_number() == 3.25);
    CHECK(Value{42}.to_number() == 42.0);
    CHECK(Value{true}.to_number() == 1.0);
    CHECK(Value{" 3.5 "}.to_number() == 3.5);
    CHECK(Value{"+2.5e1"}.to_number() == 25.0);
    CHECK(Value{"-42"}.to_number() == -42.0);
    CHECK(Value{"0x20"}.to_number() == 32.0);
    CHECK(Value{".inf"}.to_number().has_value() && std::isinf(*Value{".inf"}.to_number()) && *Value{".inf"}.to_number() > 0);
    CHECK(Value{"-.inf"}.to_number().has_value() && std::isinf(*Value{"-.inf"}.to_number()) && *Value{"-.inf"}.to_number() < 0);
    CHECK(Value{".nan"}.to_number().has_value() && std::isnan(*Value{".nan"}.to_number()));
    CHECK(!Value{"not_a_number"}.to_number().has_value());
    CHECK(!Value{"3.14xyz"}.to_number().has_value());
    CHECK(!Value{Object{}}.to_number().has_value());

    // to_string()
    CHECK(Value{"hello"}.to_string() == "hello");
    CHECK(Value{true}.to_string() == "true");
    CHECK(Value{false}.to_string() == "false");
    CHECK(Value{-42}.to_string() == "-42");
    CHECK(Value{3.5}.to_string() == "3.5");
    CHECK(Value{std::numeric_limits<double>::quiet_NaN()}.to_string() == "NaN");
    CHECK(Value{std::numeric_limits<double>::infinity()}.to_string() == "Infinity");
    CHECK(Value{-std::numeric_limits<double>::infinity()}.to_string() == "-Infinity");
    CHECK(!Value{nullptr}.to_string().has_value());
    CHECK(!(Value{Array{1, 2}}.to_string().has_value()));
    CHECK(!(Value{Object{{"a", 1}}}.to_string().has_value()));
}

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

void test_boost_serialization_conversion(const TempDir& tmp) {
    using namespace config;

    AppConfig original{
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

    // to_value -> check structure -> from_value round-trip
    Value val = to_value(original);
    CHECK(val.is_object());
    CHECK(val["name"].as_string() == "gateway");
    CHECK(val["listen_port"].as_int() == 9090);
    CHECK(val["tls.enabled"].as_bool() == true);
    CHECK(val["tls.cert_path"].as_string() == "/etc/ssl/cert.pem");
    CHECK(val["endpoints[1]"].as_string() == "/metrics");
    CHECK(val["limits.burst"].as_int() == 100);

    auto restored = from_value<AppConfig>(val);
    CHECK(restored.has_value());
    if (restored) {
        CHECK(*restored == original);
    }

    // Round-trip through YAML file
    (void)tmp;
#if CONFIG_HAS_YAML
    const auto yaml_path = tmp.path / "app_cfg.yaml";
    CHECK(write_yaml_file(yaml_path, val).has_value());
    auto from_yaml = read_file(yaml_path);
    CHECK(from_yaml.has_value());
    if (from_yaml) {
        auto parsed_cfg = from_value<AppConfig>(*from_yaml);
        CHECK(parsed_cfg.has_value());
        if (parsed_cfg) {
            CHECK(*parsed_cfg == original);
        }
    }
#endif

    // omit_null_optionals allows direct TOML round-trip even when optional is empty
    AppConfig no_cert = original;
    no_cert.tls.cert_path = std::nullopt;

    Value val_with_null = to_value(no_cert);
    CHECK(val_with_null["tls.cert_path"].is_null());

    Value val_omitted = to_value(no_cert, ToValueOptions{.omit_null_optionals = true});
    CHECK(!val_omitted.contains("tls.cert_path"));

#if CONFIG_HAS_TOML
    const auto toml_path = tmp.path / "app_cfg.toml";
    CHECK(write_toml_file(toml_path, val_omitted).has_value());
    auto from_toml = read_file(toml_path);
    CHECK(from_toml.has_value());
    if (from_toml) {
        auto parsed_cfg = from_value<AppConfig>(*from_toml);
        CHECK(parsed_cfg.has_value());
        if (parsed_cfg) {
            CHECK(*parsed_cfg == no_cert);
        }
    }
#endif

    // Missing fields: allow_missing_fields = true preserves defaults; false fails with path
    Value partial = Object{
        {"listen_port", 443},
        {"tls", Object{{"enabled", true}}},
    };

    AppConfig with_defaults;
    with_defaults.name = "keep-me";
    CHECK(from_value(partial, with_defaults).has_value());
    CHECK(with_defaults.name == "keep-me");
    CHECK(with_defaults.port == 443);
    CHECK(with_defaults.tls.enabled == true);
    CHECK(!with_defaults.tls.cert_path.has_value());

    auto strict_missing = from_value<AppConfig>(partial, FromValueOptions{.allow_missing_fields = false});
    CHECK(!strict_missing.has_value());
    CHECK(strict_missing.error().code == Error::Code::InvalidStructure);
    CHECK(strict_missing.error().path == "name");

    // Lenient scalar conversions vs strict type checking
    Value stringy = Object{
        {"listen_port", "8443"},
        {"timeout", "3.5"},
        {"tls", Object{{"enabled", "yes"}}},
    };
    auto strict_types = from_value<AppConfig>(stringy);
    CHECK(!strict_types.has_value());
    CHECK(strict_types.error().code == Error::Code::TypeError);
    CHECK(strict_types.error().path == "listen_port");

    auto lenient_types = from_value<AppConfig>(stringy, FromValueOptions{.lenient_scalars = true});
    CHECK(lenient_types.has_value());
    if (lenient_types) {
        CHECK(lenient_types->port == 8443);
        CHECK(lenient_types->timeout == 3.5);
        CHECK(lenient_types->tls.enabled == true);
    }

    // Integral range checking (uint16_t rejects out-of-range values)
    Value bad_port = Object{{"listen_port", 70000}};
    auto range_err = from_value<AppConfig>(bad_port);
    CHECK(!range_err.has_value());
    CHECK(range_err.error().code == Error::Code::TypeError);
    CHECK(range_err.error().path == "listen_port");

    // std::array size mismatch
    Value bad_retries = Object{{"retries", Array{1, 2}}};
    auto size_err = from_value<AppConfig>(bad_retries);
    CHECK(!size_err.has_value());
    CHECK(size_err.error().code == Error::Code::InvalidStructure);
    CHECK(size_err.error().path == "retries");

    // Non-intrusive free serialize() using positional fields (no NVP -> Array)
    Point2D pt{.x = 1.5, .y = -2.25};
    Value pt_val = to_value(pt);
    CHECK(pt_val.is_array());
    CHECK(pt_val.size() == 2);
    auto pt_back = from_value<Point2D>(pt_val);
    CHECK(pt_back.has_value());
    if (pt_back) {
        CHECK(*pt_back == pt);
    }
}

} // namespace

int main() {
    TempDir tmp;

    test_core_types();
#if CONFIG_HAS_YAML
    test_yaml_parse_and_roundtrip(tmp);
#endif
#if CONFIG_HAS_LIBCONFIG
    test_libconfig_parse_and_roundtrip(tmp);
#endif
#if CONFIG_HAS_TOML
    test_toml_parse_and_roundtrip(tmp);
#endif
    test_cross_format_conversion(tmp);
    test_auto_detect_io(tmp);
    test_complex_path_indexing();
    test_value_conversions();
    test_boost_serialization_conversion(tmp);

    if (g_failures > 0) {
        std::cerr << g_failures << " check(s) failed.\n";
        return 1;
    }

    std::cout << "All config tests passed!\n";
    return 0;
}
