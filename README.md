# config

A lightweight **C++23** library for representing structured configuration trees (JSON / YAML / TOML / libconfig) using thin wrappers around standard containers, with file/string I/O for **YAML** (`yaml-cpp`), **TOML** (`toml++`), and **libconfig** (`libconfig++`), plus a format-converting CLI utility (`config_convert`).

## Core Types

All types live in `namespace config`:

| Type | Underlying STL type | Header |
| --- | --- | --- |
| `Null` | empty tag struct | `config/value.hpp` |
| `String` | `std::string` | `config/string.hpp` |
| `Array` | `std::vector<Value>` | `config/array.hpp` |
| `Object` | `std::map<std::string, Value, std::less<>>` | `config/object.hpp` |
| `Value` | `std::variant<Null, bool, std::int64_t, double, String, Array, Object>` | `config/value.hpp` |

Use the umbrella header `config/config.hpp` to include all types and I/O interfaces, or include individual headers as needed. Every wrapper exposes `.underlying()` (via C++23 deducing `this`) for direct access to its STL container.

## Requirements

- C++23 compiler (GCC 14+ / Clang 17+)
- CMake 4.0+
- Optional format libraries (auto-detected via `pkg-config`; at least one is required):
  - `yaml-cpp` (YAML / JSON support)
  - `libconfig++` (libconfig support)
  - `toml++` / `tomlplusplus` (TOML support)

## Building & Testing

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

CMake options:
- `CONFIG_WITH_YAML` (`AUTO` | `ON` | `OFF`, default `AUTO`) — enable/require/disable YAML support.
- `CONFIG_WITH_LIBCONFIG` (`AUTO` | `ON` | `OFF`, default `AUTO`) — enable/require/disable libconfig support.
- `CONFIG_WITH_TOML` (`AUTO` | `ON` | `OFF`, default `AUTO`) — enable/require/disable TOML support.
- `CONFIG_BUILD_TOOLS` (default `ON` when top-level, `OFF` when fetched) — builds the `config_convert` CLI tool (fetches `argy` via `FetchContent`).
- `CONFIG_BUILD_TESTS` (default `ON` when top-level, `OFF` when fetched) — builds and registers unit tests.
- `CONFIG_BUILD_PYTHON` (default `ON` when top-level, `OFF` when fetched) — builds the `config_cpp` Python module via `pybind11` (`FetchContent`).

Enabled backends are exposed at compile time via `CONFIG_HAS_YAML`, `CONFIG_HAS_LIBCONFIG`, and `CONFIG_HAS_TOML` (`config/features.hpp`), and at runtime via `config::is_format_supported(config::Format)`.

### Using via CMake `FetchContent`

```cmake
include(FetchContent)

FetchContent_Declare(
    config
    GIT_REPOSITORY https://github.com/alllel/config.git
    GIT_TAG        main
)
FetchContent_MakeAvailable(config)

target_link_libraries(my_app PRIVATE config::config)
```

## Library Usage Examples

### Extracting Values from a Parsed Config

Suppose `app.yaml` (or `.toml` / `.cfg` / `.ini` / `.json`) contains:

```yaml
server:
  host: localhost
  port: 8080
  timeout: 2.5
  tls:
    enabled: true
  endpoints:
    - /health
    - /metrics
users:
  - name: alice
    role: admin
  - name: bob
    role: viewer
```

#### 1. Direct & Complex Path Indexing

`Value::operator[]`, `Value::at()`, `Value::find()`, and `Value::contains()` all support simple keys as well as dotted and array-indexed paths (e.g. `"server.host"`, `"server.endpoints[0]"`, `"users[1].name"`):

```cpp
#include "config/config.hpp"

#include <iostream>
#include <string>

int main() {
    auto parsed = config::read_file("app.yaml");
    if (!parsed) {
        std::cerr << parsed.error().format() << '\n';
        return 1;
    }

    const config::Value& cfg = *parsed;

    // Extract typed values with complex paths (throws std::out_of_range or std::bad_variant_access on error)
    std::string_view host = cfg["server.host"].as_string();
    std::int64_t port     = cfg["server.port"].as_int();
    double timeout        = cfg["server.timeout"].as_number(); // works for both int64_t and double
    bool tls_enabled      = cfg["server.tls.enabled"].as_bool();
    std::string_view ep0  = cfg["server.endpoints[0]"].as_string();
    std::string_view bob  = cfg["users[1].name"].as_string();

    // Equivalent chained access also works:
    auto alice = cfg.at("users")[0].at("name").as_string();

    std::cout << host << ':' << port << " tls=" << tls_enabled
              << " timeout=" << timeout << " ep0=" << ep0
              << " users=" << alice << ',' << bob << '\n';
}
```

> **Note on literal dots in keys:** If the root `Object` literally contains a key like `"a.b"`, exact literal key lookup takes precedence over splitting on `.`.

#### 2. Safe Non-Throwing Extraction with Defaults (`find` + `get_if`)

Use `find(path)` (returns `const Value*` / `Value*`, or `nullptr` if missing or invalid) together with `get_if<T>()` when keys are optional or types are untrusted:

```cpp
const config::Value& cfg = *parsed;

// Optional integer with fallback default
std::int64_t retries = 3;
if (const auto* node = cfg.find("server.retries")) {
    if (const auto* val = node->get_if<std::int64_t>()) {
        retries = *val;
    }
}

// Optional string with fallback default
std::string log_level = "info";
if (const auto* node = cfg.find("logging.level")) {
    if (const auto* s = node->get_if<config::String>()) {
        log_level = s->underlying();
    }
}

// Existence check along a full path (never throws)
if (cfg.contains("server.tls.cert_path")) {
    auto cert = cfg["server.tls.cert_path"].as_string();
}
```

#### 3. Lenient Converting Extraction (`to_bool`, `to_int`, `to_number`, `to_string`)

While `as_*()` accessors are strictly typed (throwing `std::bad_variant_access` on mismatch), `to_*()` methods return `std::optional<T>` and convert between compatible scalar types without throwing:

```cpp
// Parse numeric strings, convert bools/exact floats, or stringify scalars:
std::int64_t port = config::Value("8080").to_int().value_or(80);          // 8080
double timeout    = config::Value("2.5").to_number().value_or(1.0);       // 2.5
bool enabled      = config::Value("yes").to_bool().value_or(false);       // true
std::string text  = cfg["server.port"].to_string().value_or("unknown");   // "8080"

// Combine find() + to_*() for optional paths with defaults:
auto retries = cfg.find("server.retries")
    ? cfg.find("server.retries")->to_int().value_or(3)
    : 3;
```

#### 4. Iterating Arrays and Objects

`Array` and `Object` expose standard iterators and `.underlying()` access to `std::vector<Value>` and `std::map<std::string, Value, std::less<>>`:

```cpp
// Iterate an Array
for (const config::Value& ep : cfg["server.endpoints"].as_array()) {
    std::cout << "endpoint: " << ep.as_string() << '\n';
}

// Iterate an Object (structured bindings over std::map entries)
for (const auto& [key, val] : cfg["server"].as_object()) {
    std::cout << key << " = " << val << '\n';
}

// Iterate an array of objects
for (const config::Value& user : cfg["users"].as_array()) {
    std::cout << user["name"].as_string()
              << " (" << user["role"].as_string() << ")\n";
}
```

#### 5. Exhaustive Pattern Matching (`visit` + `Overloaded`)

```cpp
cfg["server.port"].visit(config::Overloaded{
    [](config::Null)             { std::cout << "null\n"; },
    [](bool b)                   { std::cout << "bool: " << b << '\n'; },
    [](std::int64_t i)           { std::cout << "int: " << i << '\n'; },
    [](double d)                 { std::cout << "float: " << d << '\n'; },
    [](const config::String& s)  { std::cout << "string: " << s << '\n'; },
    [](const config::Array& a)   { std::cout << "array[" << a.size() << "]\n"; },
    [](const config::Object& o)  { std::cout << "object{" << o.size() << "}\n"; },
});
```

### Building and Modifying Values

Non-const `operator[]` automatically promotes `Null` values along a path into nested `Object`s:

```cpp
config::Value root;
root["server.host"] = "localhost";
root["server.port"] = 8080;
root["server.tls.enabled"] = true;
root["server.endpoints"] = config::Array{"/health", "/metrics"};

// Modify an existing element in place via path
root["server.endpoints[1]"] = "/ready";
```

### Reading and Writing Any Format Automatically

`config::read_file()` detects the format from the file extension (`.yaml`, `.yml`, `.json`, `.toml`, `.cfg`, `.conf`, `.config`, `.libconfig`, `.ini`), or probes all supported parsers (TOML → libconfig → YAML/JSON) when the extension is absent or unrecognized.

Symmetrically, `config::write_file()` determines the output format from `WriteOptions::format` / an explicit `Format` parameter, or infers it from the file extension (writing strict RFC 8259 JSON for `.json`), and `config::dump()` serializes to a `std::string` in any `Format`:

```cpp
auto doc = config::read_file("settings.toml");
if (!doc) {
    std::cerr << doc.error().format() << '\n';
    return 1;
}

// Allow fallback to other formats even when an extension is recognized:
auto flexible = config::read_file("ambiguous.conf", {.strict_extension = false});

// Parse an in-memory string of unknown format:
auto from_str = config::parse_any(R"({"enabled": true, "retries": 3})");

// Write to any format inferred from the file extension:
(void)config::write_file("out.yaml", *doc);
(void)config::write_file("out.json", *doc, {.indent = 0}); // compact JSON
(void)config::write_file("out.toml", *doc, {.null_policy = config::NullPolicy::Skip});
(void)config::write_file("out.cfg", *doc);

// Or override the format via options or the explicit Format overload (e.g. for custom extensions):
(void)config::write_file("payload.dat", *doc, {.format = config::Format::Json});
(void)config::write_file("payload.txt", *doc, config::Format::Yaml, {.flow_seq_max_len = 0});

// Dump to an in-memory string in any format:
if (auto text = config::dump(*doc, config::Format::Toml, {.null_policy = config::NullPolicy::Skip})) {
    std::cout << *text;
}
```

### Reading and Writing Specific Formats

```cpp
auto doc = config::read_yaml_file("input.yaml");
if (!doc) {
    std::cerr << doc.error().format() << '\n';
    return 1;
}

(*doc)["server.workers"] = 4;

// Write as TOML (skipping any Null fields, since TOML has no native null)
auto toml_res = config::write_toml_file("output.toml", *doc, {
    .null_policy = config::TomlNullPolicy::Skip,
});

// Write as libconfig (replacing Null with "")
auto cfg_res = config::write_libconfig_file("output.cfg", *doc, {
    .null_policy = config::LibconfigNullPolicy::EmptyString,
});

// Write as pure JSON (pretty-printed, or indent = 0 for compact)
auto json_res = config::write_json_file("output.json", *doc);
// Or via YamlWriteOptions:
// auto json_res = config::write_yaml_file("output.json", *doc, {.indent = 2, .json = true});

// Dump directly to std::string (by default, scalar lists <= 5 and nested scalar maps <= 3 use flow style)
if (auto yaml_text = config::dump_yaml(*doc)) {
    std::cout << *yaml_text;
}
// Or force pure block-style YAML:
auto block_yaml = config::dump_yaml(*doc, {.flow_seq_max_len = 0, .flow_map_max_len = 0});
if (auto json_text = config::dump_json(*doc, {.indent = 0})) {
    std::cout << *json_text;
}
```

### Converting Structs (`boost::serialization`-Compatible)

`config/serialization.hpp` (also included by `config/config.hpp`) provides `config::to_value()` and `config::from_value()` for structs that implement a public `serialize(Archive&, unsigned int)` method (or ADL free function). It uses `<boost/core/nvp.hpp>` when Boost headers are installed, and falls back to a built-in compatible `boost::nvp` / `BOOST_NVP` definition when Boost is not available (no Boost dependency is added):

```cpp
#include "config/config.hpp"

#include <iostream>
#include <optional>
#include <string>
#include <vector>

struct ServerConfig {
    std::string host = "127.0.0.1";
    std::uint16_t port = 8080;
    bool tls = false;
    std::optional<std::string> cert_path;
    std::vector<std::string> endpoints;

    template <class Archive>
    void serialize(Archive& ar, unsigned int /*version*/) {
        ar & BOOST_NVP(host);
        ar & BOOST_NVP(port);
        ar & BOOST_NVP(tls);
        ar & BOOST_NVP(cert_path);
        ar & BOOST_NVP(endpoints);
    }
};

int main() {
    // Struct -> config::Value -> TOML (omitting empty std::optional fields)
    ServerConfig out{.host = "0.0.0.0", .port = 9090, .endpoints = {"/health"}};
    config::Value val = config::to_value(out, {.omit_null_optionals = true});
    (void)config::write_toml_file("server.toml", val);

    // File -> config::Value -> Struct (missing fields keep struct defaults by default)
    if (auto doc = config::read_file("server.toml")) {
        auto parsed = config::from_value<ServerConfig>(*doc);
        if (!parsed) {
            std::cerr << parsed.error().format() << '\n';
            return 1;
        }
        std::cout << parsed->host << ':' << parsed->port << '\n';
    }
}
```

`FromValueOptions` also supports `allow_missing_fields = false` (require all non-optional fields) and `lenient_scalars = true` (e.g. parse `"9090"` as `int` or `"yes"` as `bool`).

## `config_convert` CLI Utility

`config_convert` reads any supported file (or `stdin` when omitted or `-`) and writes it to an output file (or `stdout` when omitted or `-`). When an output file is given via `-o`/`--output` or as a second positional argument, `-t`/`--to` is optional and deduced from the output file extension:

```bash
# Convert directly to an output file (format deduced from extension)
./build/config_convert input.yaml output.toml
./build/config_convert input.toml -o output.json --compact
./build/config_convert input.ini -o output.yaml

# Override output format for custom extensions
./build/config_convert -t json input.yaml output.dat

# Write to stdout
./build/config_convert -t toml input.yaml
./build/config_convert -t json --compact input.toml
./build/config_convert -t libconfig input.toml
./build/config_convert -t yaml input.ini

# Read from stdin (auto-detecting input format)
printf '[server]\nhost = "localhost"\nport = 8080\n' | ./build/config_convert -t yaml
printf '[server]\nhost = "localhost"\nport = 8080\n' | ./build/config_convert -o out.json

# Handle null values when converting YAML/JSON to TOML or libconfig
printf 'a: 1\nb: null\n' | ./build/config_convert -t toml --null-policy skip

# Try all parsers if a file's extension doesn't match its content
./build/config_convert --fallback -t yaml mystery.conf
```

Run `./build/config_convert --help` for all options.

## Python Module (`config_cpp`)

When built with `-DCONFIG_BUILD_PYTHON=ON` (default at top level), CMake fetches `pybind11` and builds the `config_cpp` Python extension module (`build/config_cpp*.so`), reading and writing directly to/from native Python objects (`dict`, `list`, `str`, `int`, `float`, `bool`, `None`):

```python
import config_cpp

# Read any supported format (str or pathlib.Path) into native Python objects
data = config_cpp.read_file("input.yaml")
data["server"]["port"] = 9090

# Write back in any format (inferred by extension or explicit format-specific functions)
config_cpp.write_file("output.json", data)  # pure RFC 8259 JSON
config_cpp.write_toml_file("output.toml", data, null_policy=config_cpp.NullPolicy.SKIP)
config_cpp.write_libconfig_file("output.cfg", data)

# In-memory parsing & dumping
parsed = config_cpp.parse_any('[server]\nhost = "localhost"\nport = 8080\n')
compact_json = config_cpp.dump_json(parsed, indent=0)
```
