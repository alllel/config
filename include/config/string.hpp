#pragma once

#include <compare>
#include <iosfwd>
#include <string>
#include <string_view>
#include <utility>

namespace config {

/**
 * @brief Thin wrapper around std::string representing a configuration string value.
 */
class String {
public:
    using container_type = std::string;
    using value_type = char;
    using size_type = std::string::size_type;
    using iterator = std::string::iterator;
    using const_iterator = std::string::const_iterator;

    String() = default;
    String(std::string value) noexcept : data_(std::move(value)) {}
    String(std::string_view value) : data_(value) {}

    /**
     * @brief Constructs a String from a null-terminated C string.
     * @param value Pointer to a null-terminated string; a null pointer produces an empty string.
     */
    String(const char* value) : data_(value ? value : "") {}

    String(size_type count, char ch) : data_(count, ch) {}

    /**
     * @brief Returns a reference to the underlying std::string, preserving value category and constness.
     * @tparam Self Deduced object type (lvalue, const lvalue, or rvalue).
     * @return Forwarded reference to the wrapped std::string.
     */
    template <typename Self>
    [[nodiscard]] auto&& underlying(this Self&& self) noexcept {
        return std::forward_like<Self>(self.data_);
    }

    operator std::string_view() const noexcept { return data_; }
    explicit operator const std::string&() const noexcept { return data_; }

    [[nodiscard]] const char* c_str() const noexcept { return data_.c_str(); }
    [[nodiscard]] const char* data() const noexcept { return data_.data(); }
    [[nodiscard]] size_type size() const noexcept { return data_.size(); }
    [[nodiscard]] bool empty() const noexcept { return data_.empty(); }

    void clear() noexcept { data_.clear(); }
    void push_back(char ch) { data_.push_back(ch); }
    void append(std::string_view sv) { data_.append(sv); }

    [[nodiscard]] iterator begin() noexcept { return data_.begin(); }
    [[nodiscard]] iterator end() noexcept { return data_.end(); }
    [[nodiscard]] const_iterator begin() const noexcept { return data_.begin(); }
    [[nodiscard]] const_iterator end() const noexcept { return data_.end(); }
    [[nodiscard]] const_iterator cbegin() const noexcept { return data_.cbegin(); }
    [[nodiscard]] const_iterator cend() const noexcept { return data_.cend(); }

    bool operator==(const String&) const = default;
    auto operator<=>(const String&) const = default;

    /**
     * @brief Exact-match equality comparisons against common string types without allocating.
     *
     * Explicit overloads for std::string_view, const char*, and std::string avoid
     * overload ambiguity with String's implicit constructors and rewritten C++20/23 candidates.
     */
    friend bool operator==(const String& lhs, std::string_view rhs) noexcept {
        return lhs.data_ == rhs;
    }
    friend bool operator==(const String& lhs, const char* rhs) noexcept {
        return rhs != nullptr && lhs.data_ == rhs;
    }
    friend bool operator==(const String& lhs, const std::string& rhs) noexcept {
        return lhs.data_ == rhs;
    }

private:
    std::string data_;
};

std::ostream& operator<<(std::ostream& os, const String& value);

} // namespace config
