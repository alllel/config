#pragma once

#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <string_view>

namespace config_test {

class TempDir {
public:
    TempDir() {
        static std::atomic<unsigned long long> counter{0};
        static const unsigned int run_id = std::random_device{}();
        std::string suffix = std::to_string(run_id) + "_" + std::to_string(++counter);
        if (const auto* info = ::testing::UnitTest::GetInstance()->current_test_info()) {
            suffix = std::string(info->test_suite_name()) + "_" + info->name() + "_" + suffix;
        }
        path_ = std::filesystem::temp_directory_path() / ("config_gtest_" + suffix);
        std::filesystem::create_directories(path_);
    }

    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
    }

    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

private:
    std::filesystem::path path_;
};

inline void write_text_file(const std::filesystem::path& path, std::string_view text) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
}

} // namespace config_test
