#include "config/config.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {

using namespace config;

TEST(ValueTest, CoreTypesAndAccessors) {
    Value v_null;
    EXPECT_TRUE(v_null.is_null());
    EXPECT_EQ(v_null, Value{nullptr});
    EXPECT_EQ(v_null, Value{Null{}});
    EXPECT_TRUE(v_null.empty());
    EXPECT_EQ(v_null.size(), 0U);

    Value v_bool = true;
    EXPECT_TRUE(v_bool.is_bool());
    EXPECT_TRUE(v_bool.as_bool());

    Value v_int = 42;
    EXPECT_TRUE(v_int.is_int());
    EXPECT_TRUE(v_int.is_number());
    EXPECT_EQ(v_int.as_int(), 42);
    EXPECT_DOUBLE_EQ(v_int.as_number(), 42.0);

    Value v_float = 3.5;
    EXPECT_TRUE(v_float.is_float());
    EXPECT_TRUE(v_float.is_number());
    EXPECT_DOUBLE_EQ(v_float.as_float(), 3.5);
    EXPECT_DOUBLE_EQ(v_float.as_number(), 3.5);

    // const char* must construct String, not bool
    Value v_cstr = "hello";
    EXPECT_TRUE(v_cstr.is_string());
    EXPECT_EQ(v_cstr.as_string(), "hello");
    EXPECT_EQ(v_cstr.as_string().underlying(), std::string("hello"));

    // Thin wrapper underlying access
    String s("world");
    s.underlying().push_back('!');
    EXPECT_EQ(s, "world!");

    Array arr{1, "two", true, nullptr};
    EXPECT_EQ(arr.size(), 4U);
    EXPECT_EQ(arr[0].as_int(), 1);
    EXPECT_EQ(arr.at(1).as_string(), "two");
    EXPECT_EQ(arr.underlying().size(), 4U);

    Object obj{
        {"host", "localhost"},
        {"port", 8080},
        {"enabled", true},
    };
    EXPECT_EQ(obj.size(), 3U);
    EXPECT_TRUE(obj.contains("host"));
    EXPECT_FALSE(obj.contains("missing"));
    EXPECT_EQ(obj.at("port").as_int(), 8080);
    EXPECT_EQ(obj.underlying().size(), 3U);

    // Null -> Object promotion on operator[]
    Value root;
    root["server"]["host"] = "127.0.0.1";
    root["server"]["ports"] = Array{80, 443};
    EXPECT_TRUE(root.is_object());
    EXPECT_TRUE(root.contains("server"));
    EXPECT_EQ(root.at("server").at("host").as_string(), "127.0.0.1");
    EXPECT_EQ(root.at("server").at("ports")[1].as_int(), 443);

    EXPECT_THROW((void)root.at("nonexistent"), std::out_of_range);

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
    EXPECT_EQ(kind, "int");

    // Stream formatting
    std::ostringstream oss;
    oss << Value{Array{1, "a", true, nullptr}};
    EXPECT_EQ(oss.str(), "[1, \"a\", true, null]");
}

TEST(ValueTest, ComplexPathIndexing) {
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

    EXPECT_EQ(cfg["server.host"].as_string(), "localhost");
    EXPECT_EQ(cfg["server.port"].as_int(), 8080);
    EXPECT_TRUE(cfg["server.tls.enabled"].as_bool());
    EXPECT_EQ(cfg["server.endpoints[0]"].as_string(), "/health");
    EXPECT_EQ(cfg["server.endpoints[1]"].as_string(), "/metrics");
    EXPECT_EQ(cfg["products[1].name"].as_string(), "Nail");
    EXPECT_EQ(cfg["matrix[1][0]"].as_int(), 3);

    // Mutate nested element through complex path
    cfg["products[1].name"] = "Bolt";
    EXPECT_EQ(cfg.at("products[1].name").as_string(), "Bolt");

    // Const access (including numeric index 0 disambiguation)
    const Value& ccfg = cfg;
    EXPECT_EQ(ccfg["server.host"].as_string(), "localhost");
    EXPECT_EQ(ccfg["server.endpoints[0]"].as_string(), "/health");
    EXPECT_EQ(ccfg["products"][0]["name"].as_string(), "Hammer");
    EXPECT_EQ(ccfg["products"]["[0].sku"].as_int(), 100);
    EXPECT_TRUE(ccfg.contains("server.tls.enabled"));
    EXPECT_TRUE(ccfg.contains("products[1].sku"));
    EXPECT_FALSE(ccfg.contains("products[9].sku"));
    EXPECT_FALSE(ccfg.contains("server.missing.key"));

    // Non-throwing find()
    const Value* found = ccfg.find("server.port");
    ASSERT_NE(found, nullptr);
    EXPECT_EQ(found->as_int(), 8080);
    EXPECT_EQ(ccfg.find("server.port.sub"), nullptr);
    EXPECT_EQ(ccfg.find("server.endpoints[5]"), nullptr);

    Value* mut_found = cfg.find("server.port");
    ASSERT_NE(mut_found, nullptr);
    *mut_found = 9090;
    EXPECT_EQ(ccfg["server.port"].as_int(), 9090);
}

TEST(ValueTest, ComplexPathLiteralDotAndErrors) {
    Value literal_dot = Object{
        {"a.b", 123},
        {"a", Object{{"b", 456}}},
    };
    EXPECT_EQ(literal_dot["a.b"].as_int(), 123);
    EXPECT_EQ(literal_dot.at("a.b").as_int(), 123);
    ASSERT_NE(literal_dot.find("a.b"), nullptr);
    EXPECT_EQ(literal_dot.find("a.b")->as_int(), 123);

    Value cfg = Object{
        {"server", Object{{"host", "localhost"}}},
        {"matrix", Array{Array{1, 2}}},
    };
    const Value& ccfg = cfg;
    const Value snapshot = cfg;

    for (std::string_view bad :
         {".server", "server.", "server..host", "matrix[]", "matrix[-1]", "matrix[0", "matrix[0]x"}) {
        EXPECT_EQ(ccfg.find(bad), nullptr) << "path: " << bad;
        EXPECT_FALSE(ccfg.contains(bad)) << "path: " << bad;
        EXPECT_THROW((void)ccfg.at(bad), std::out_of_range) << "path: " << bad;
        EXPECT_THROW((void)cfg[bad], std::out_of_range) << "path: " << bad;
    }
    EXPECT_EQ(cfg, snapshot);
    EXPECT_THROW((void)ccfg["server.nonexistent"], std::out_of_range);
}

TEST(ValueTest, ToBoolConversions) {
    EXPECT_EQ(Value{true}.to_bool(), true);
    EXPECT_EQ(Value{false}.to_bool(), false);
    EXPECT_EQ(Value{1}.to_bool(), true);
    EXPECT_EQ(Value{0}.to_bool(), false);
    EXPECT_FALSE(Value{2}.to_bool().has_value());
    EXPECT_EQ(Value{"true"}.to_bool(), true);
    EXPECT_EQ(Value{"  YES  "}.to_bool(), true);
    EXPECT_EQ(Value{"On"}.to_bool(), true);
    EXPECT_EQ(Value{"1"}.to_bool(), true);
    EXPECT_EQ(Value{"false"}.to_bool(), false);
    EXPECT_EQ(Value{"no"}.to_bool(), false);
    EXPECT_EQ(Value{"OFF"}.to_bool(), false);
    EXPECT_EQ(Value{"0"}.to_bool(), false);
    EXPECT_FALSE(Value{"maybe"}.to_bool().has_value());
    EXPECT_FALSE(Value{nullptr}.to_bool().has_value());
    EXPECT_FALSE(Value{Array{}}.to_bool().has_value());
}

TEST(ValueTest, ToIntConversions) {
    EXPECT_EQ(Value{42}.to_int(), 42);
    EXPECT_EQ(Value{true}.to_int(), 1);
    EXPECT_EQ(Value{false}.to_int(), 0);
    EXPECT_EQ(Value{42.0}.to_int(), 42);
    EXPECT_EQ(Value{-7.0}.to_int(), -7);
    EXPECT_FALSE(Value{3.5}.to_int().has_value());
    EXPECT_FALSE(Value{std::numeric_limits<double>::infinity()}.to_int().has_value());
    EXPECT_EQ(Value{" -42 "}.to_int(), -42);
    EXPECT_EQ(Value{"+123"}.to_int(), 123);
    EXPECT_EQ(Value{"0x2a"}.to_int(), 42);
    EXPECT_EQ(Value{"-0x2A"}.to_int(), -42);
    EXPECT_EQ(Value{"0o52"}.to_int(), 42);
    EXPECT_EQ(Value{"-9223372036854775808"}.to_int(), std::numeric_limits<std::int64_t>::min());
    EXPECT_EQ(Value{"9223372036854775807"}.to_int(), std::numeric_limits<std::int64_t>::max());
    EXPECT_FALSE(Value{"9223372036854775808"}.to_int().has_value());
    EXPECT_FALSE(Value{"42abc"}.to_int().has_value());
    EXPECT_FALSE(Value{"+-42"}.to_int().has_value());
    EXPECT_FALSE(Value{nullptr}.to_int().has_value());
}

TEST(ValueTest, ToNumberConversions) {
    EXPECT_EQ(Value{3.25}.to_number(), 3.25);
    EXPECT_EQ(Value{42}.to_number(), 42.0);
    EXPECT_EQ(Value{true}.to_number(), 1.0);
    EXPECT_EQ(Value{" 3.5 "}.to_number(), 3.5);
    EXPECT_EQ(Value{"+2.5e1"}.to_number(), 25.0);
    EXPECT_EQ(Value{"-42"}.to_number(), -42.0);
    EXPECT_EQ(Value{"0x20"}.to_number(), 32.0);

    auto pos_inf = Value{".inf"}.to_number();
    ASSERT_TRUE(pos_inf.has_value());
    EXPECT_TRUE(std::isinf(*pos_inf) && *pos_inf > 0);

    auto neg_inf = Value{"-.inf"}.to_number();
    ASSERT_TRUE(neg_inf.has_value());
    EXPECT_TRUE(std::isinf(*neg_inf) && *neg_inf < 0);

    auto nan_val = Value{".nan"}.to_number();
    ASSERT_TRUE(nan_val.has_value());
    EXPECT_TRUE(std::isnan(*nan_val));

    EXPECT_FALSE(Value{"not_a_number"}.to_number().has_value());
    EXPECT_FALSE(Value{"3.14xyz"}.to_number().has_value());
    EXPECT_FALSE(Value{Object{}}.to_number().has_value());
}

TEST(ValueTest, ToStringConversions) {
    EXPECT_EQ(Value{"hello"}.to_string(), "hello");
    EXPECT_EQ(Value{true}.to_string(), "true");
    EXPECT_EQ(Value{false}.to_string(), "false");
    EXPECT_EQ(Value{-42}.to_string(), "-42");
    EXPECT_EQ(Value{3.5}.to_string(), "3.5");
    EXPECT_EQ(Value{std::numeric_limits<double>::quiet_NaN()}.to_string(), "NaN");
    EXPECT_EQ(Value{std::numeric_limits<double>::infinity()}.to_string(), "Infinity");
    EXPECT_EQ(Value{-std::numeric_limits<double>::infinity()}.to_string(), "-Infinity");
    EXPECT_FALSE(Value{nullptr}.to_string().has_value());
    EXPECT_FALSE((Value{Array{1, 2}}.to_string().has_value()));
    EXPECT_FALSE((Value{Object{{"a", 1}}}.to_string().has_value()));
}

} // namespace
