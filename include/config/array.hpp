#pragma once

#include <cstddef>
#include <initializer_list>
#include <utility>
#include <vector>

namespace config {

class Value;

/**
 * @brief Thin wrapper around std::vector<Value> representing an ordered sequence.
 *
 * Special member functions and non-template operations that require Value to be complete
 * are defined inline in config/value.hpp immediately after Value's definition.
 */
class Array {
public:
    using container_type = std::vector<Value>;
    using value_type = Value;
    using size_type = std::size_t;
    using iterator = container_type::iterator;
    using const_iterator = container_type::const_iterator;

    Array() noexcept;
    Array(const Array&);
    Array(Array&&) noexcept;
    Array& operator=(const Array&);
    Array& operator=(Array&&) noexcept;
    ~Array();

    Array(std::initializer_list<Value> init);
    explicit Array(container_type values) noexcept;

    /**
     * @brief Returns a reference to the underlying std::vector<Value>, preserving value category and constness.
     * @tparam Self Deduced object type (lvalue, const lvalue, or rvalue).
     * @return Forwarded reference to the wrapped std::vector<Value>.
     */
    template <typename Self>
    [[nodiscard]] auto&& underlying(this Self&& self) noexcept {
        return std::forward_like<Self>(self.data_);
    }

    /**
     * @brief Unchecked element access by index, preserving value category and constness.
     * @param index Zero-based element index (must be less than size()).
     * @return Forwarded reference to the element at @p index.
     */
    template <typename Self>
    [[nodiscard]] auto&& operator[](this Self&& self, size_type index) {
        return std::forward_like<Self>(self.data_[index]);
    }

    /**
     * @brief Bounds-checked element access by index, preserving value category and constness.
     * @param index Zero-based element index.
     * @return Forwarded reference to the element at @p index.
     * @throws std::out_of_range If @p index >= size().
     */
    template <typename Self>
    [[nodiscard]] auto&& at(this Self&& self, size_type index) {
        return std::forward_like<Self>(self.data_.at(index));
    }

    template <typename Self>
    [[nodiscard]] auto&& front(this Self&& self) {
        return std::forward_like<Self>(self.data_.front());
    }

    template <typename Self>
    [[nodiscard]] auto&& back(this Self&& self) {
        return std::forward_like<Self>(self.data_.back());
    }

    void push_back(const Value& value);
    void push_back(Value&& value);

    /**
     * @brief Constructs a Value element in place at the end of the array.
     * @tparam Args Argument types forwarded to Value's constructor.
     * @param args Arguments forwarded to construct the new element.
     * @return Reference to the newly inserted Value.
     */
    template <typename... Args>
    Value& emplace_back(Args&&... args) {
        return data_.emplace_back(std::forward<Args>(args)...);
    }

    void pop_back();
    void clear() noexcept;
    void reserve(size_type capacity);

    [[nodiscard]] size_type size() const noexcept;
    [[nodiscard]] bool empty() const noexcept;

    [[nodiscard]] iterator begin() noexcept;
    [[nodiscard]] iterator end() noexcept;
    [[nodiscard]] const_iterator begin() const noexcept;
    [[nodiscard]] const_iterator end() const noexcept;
    [[nodiscard]] const_iterator cbegin() const noexcept;
    [[nodiscard]] const_iterator cend() const noexcept;

    friend bool operator==(const Array& lhs, const Array& rhs);

private:
    container_type data_;
};

} // namespace config

#include "config/value.hpp"
