#pragma once

/**
 * @file features.hpp
 * @brief Compile-time feature detection macros for optional format backends.
 *
 * When building via CMake, `CONFIG_HAS_YAML`, `CONFIG_HAS_LIBCONFIG`, and `CONFIG_HAS_TOML`
 * are defined publicly on the `config::config` target according to detected/configured
 * libraries. When headers are included outside CMake, defaults fall back to `__has_include`.
 */

#ifndef CONFIG_HAS_YAML
#  if __has_include(<yaml-cpp/yaml.h>)
#    define CONFIG_HAS_YAML 1
#  else
#    define CONFIG_HAS_YAML 0
#  endif
#endif

#ifndef CONFIG_HAS_LIBCONFIG
#  if __has_include(<libconfig.h++>)
#    define CONFIG_HAS_LIBCONFIG 1
#  else
#    define CONFIG_HAS_LIBCONFIG 0
#  endif
#endif

#ifndef CONFIG_HAS_TOML
#  if __has_include(<toml++/toml.hpp>)
#    define CONFIG_HAS_TOML 1
#  else
#    define CONFIG_HAS_TOML 0
#  endif
#endif
