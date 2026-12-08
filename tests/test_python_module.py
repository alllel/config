import json
import math
import pathlib
import tempfile
import unittest

import config_cpp


class ConfigPythonModuleTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.tmp_dir = pathlib.Path(self._tmp.name)

    def tearDown(self):
        self._tmp.cleanup()

    def test_feature_introspection_and_detect_format(self):
        self.assertEqual(
            config_cpp.is_format_supported(config_cpp.Format.YAML),
            config_cpp.HAS_YAML,
        )
        self.assertEqual(
            config_cpp.is_format_supported(config_cpp.Format.JSON),
            config_cpp.HAS_YAML,
        )
        self.assertEqual(
            config_cpp.is_format_supported(config_cpp.Format.TOML),
            config_cpp.HAS_TOML,
        )
        self.assertEqual(
            config_cpp.is_format_supported(config_cpp.Format.LIBCONFIG),
            config_cpp.HAS_LIBCONFIG,
        )
        self.assertEqual(config_cpp.detect_format("a.yaml"), config_cpp.Format.YAML)
        self.assertEqual(config_cpp.detect_format("a.json"), config_cpp.Format.JSON)
        self.assertEqual(config_cpp.detect_format("a.toml"), config_cpp.Format.TOML)
        self.assertEqual(config_cpp.detect_format("a.ini"), config_cpp.Format.LIBCONFIG)
        self.assertIsNone(config_cpp.detect_format("a.txt"))

    def test_yaml_and_json_roundtrip(self):
        if not config_cpp.HAS_YAML:
            self.skipTest("YAML backend disabled")

        data = {
            "app": "py-demo",
            "enabled": True,
            "disabled": False,
            "count": -42,
            "ratio": 1.0,
            "pi": 3.14159,
            "empty": None,
            "quoted_bool": "true",
            "quoted_int": "123",
            "tags": ["a", "b", None, 7],
            "nested": {"host": "localhost", "ports": (80, 443)},
        }
        expected = dict(data)
        expected["nested"] = {"host": "localhost", "ports": [80, 443]}

        yaml_path = self.tmp_dir / "sample.yaml"
        config_cpp.write_yaml_file(yaml_path, data)
        loaded = config_cpp.read_yaml_file(yaml_path)
        self.assertEqual(loaded, expected)
        # Ensure bool and int types remain distinct
        self.assertIs(type(loaded["enabled"]), bool)
        self.assertIs(type(loaded["count"]), int)
        self.assertIs(type(loaded["ratio"]), float)
        self.assertIsNone(loaded["empty"])

        # Pure JSON via write_json_file and write_file(.json)
        json_path = self.tmp_dir / "sample.json"
        config_cpp.write_file(json_path, data)
        parsed_by_stdlib = json.loads(json_path.read_text(encoding="utf-8"))
        self.assertEqual(parsed_by_stdlib, expected)
        self.assertEqual(config_cpp.read_file(json_path), expected)

        compact = config_cpp.dump_json({"a": 1, "b": [True, None]}, indent=0)
        self.assertEqual(compact, '{"a":1,"b":[true,null]}\n')
        self.assertEqual(
            config_cpp.dump({"a": 1, "b": [True, None]}, config_cpp.Format.JSON, indent=0),
            compact,
        )

        # Explicit Format.JSON on unrecognized extension
        custom_json = self.tmp_dir / "payload.dat"
        config_cpp.write_file(custom_json, data, format=config_cpp.Format.JSON, indent=0)
        self.assertEqual(json.loads(custom_json.read_text(encoding="utf-8")), expected)

        # YAML flow compactness defaults (seq <= 5, nested map <= 3) and overrides
        flow_yaml = config_cpp.dump_yaml({"vec": [1, 2, 3], "pt": {"x": 1, "y": 2}})
        self.assertIn("vec: [1, 2, 3]", flow_yaml)
        self.assertIn("pt: {x: 1, y: 2}", flow_yaml)
        block_yaml = config_cpp.dump_yaml(
            {"vec": [1, 2, 3], "pt": {"x": 1, "y": 2}},
            flow_seq_max_len=0,
            flow_map_max_len=0,
        )
        self.assertNotIn("vec: [", block_yaml)
        self.assertNotIn("pt: {", block_yaml)

        with self.assertRaises(config_cpp.ConfigError):
            config_cpp.dump_json({"bad": float("nan")})

    def test_toml_roundtrip_and_null_policies(self):
        if not config_cpp.HAS_TOML:
            self.skipTest("TOML backend disabled")

        data = {
            "server": {
                "host": "127.0.0.1",
                "port": 8080,
                "tls": True,
                "timeout": 2.5,
                "endpoints": ["/health", "/metrics"],
            }
        }

        toml_path = self.tmp_dir / "sample.toml"
        config_cpp.write_toml_file(toml_path, data)
        self.assertEqual(config_cpp.read_toml_file(toml_path), data)
        self.assertEqual(config_cpp.read_file(str(toml_path)), data)

        with_null = {"keep": 1, "drop": None}
        with self.assertRaises(config_cpp.ConfigError):
            config_cpp.dump_toml(with_null)

        skipped = config_cpp.parse_toml(
            config_cpp.dump_toml(with_null, null_policy=config_cpp.NullPolicy.SKIP)
        )
        self.assertEqual(skipped, {"keep": 1})

        empty_str = config_cpp.parse_toml(
            config_cpp.dump_toml(with_null, null_policy=config_cpp.NullPolicy.EMPTY_STRING)
        )
        self.assertEqual(empty_str, {"keep": 1, "drop": ""})

    def test_libconfig_roundtrip_and_null_policies(self):
        if not config_cpp.HAS_LIBCONFIG:
            self.skipTest("libconfig backend disabled")

        data = {
            "title": "demo",
            "active": True,
            "port": 8080,
            "big": 5_000_000_000,
            "rate": 0.5,
            "mixed": [1, "two", False, {"inner": 9}],
        }

        cfg_path = self.tmp_dir / "sample.ini"
        config_cpp.write_file(cfg_path, data)
        loaded = config_cpp.read_libconfig_file(cfg_path)
        self.assertEqual(loaded, data)
        self.assertEqual(config_cpp.read_file(cfg_path), data)

        with_null = {"keep": 1, "drop": None}
        with self.assertRaises(config_cpp.ConfigError):
            config_cpp.dump_libconfig(with_null)

        skipped = config_cpp.parse_libconfig(
            config_cpp.dump_libconfig(with_null, null_policy=config_cpp.NullPolicy.SKIP)
        )
        self.assertEqual(skipped, {"keep": 1})

    def test_parse_any_and_cross_format(self):
        expected = {"server": {"host": "localhost", "port": 8080}}
        if config_cpp.HAS_TOML:
            self.assertEqual(
                config_cpp.parse_any('[server]\nhost = "localhost"\nport = 8080\n'),
                expected,
            )
        if config_cpp.HAS_LIBCONFIG:
            self.assertEqual(
                config_cpp.parse_any('server = { host = "localhost"; port = 8080; };'),
                expected,
            )
        if config_cpp.HAS_YAML:
            self.assertEqual(
                config_cpp.parse_any("server:\n  host: localhost\n  port: 8080\n"),
                expected,
            )

    def test_python_conversion_and_io_errors(self):
        # Missing file raises ConfigError
        with self.assertRaises(config_cpp.ConfigError):
            config_cpp.read_file(self.tmp_dir / "nonexistent.yaml")

        # Non-string dict keys raise TypeError
        with self.assertRaises(TypeError):
            config_cpp.write_file(self.tmp_dir / "bad.yaml", {1: "a"})

        # Unsupported Python object raises TypeError
        with self.assertRaises(TypeError):
            config_cpp.write_file(self.tmp_dir / "bad.yaml", {"s": {1, 2, 3}})

        # Integer overflow beyond int64 raises ValueError
        with self.assertRaises(ValueError):
            config_cpp.write_file(self.tmp_dir / "bad.yaml", {"huge": 1 << 80})

        # Cyclic container raises ValueError instead of crashing
        cyclic = []
        cyclic.append(cyclic)
        with self.assertRaises(ValueError):
            config_cpp.write_file(self.tmp_dir / "bad.yaml", {"loop": cyclic})

        # Unknown extension without explicit format raises ConfigError
        with self.assertRaises(config_cpp.ConfigError):
            config_cpp.write_file(self.tmp_dir / "out.unknown", {"a": 1})


if __name__ == "__main__":
    unittest.main()
