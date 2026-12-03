#pragma once

#include <cstddef>
#include <functional>
#include <initializer_list>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace config {

class Value;

/**
 * @brief Thin wrapper around std::map<std::string, Value, std::less<>> representing a key-value map.
 *
 * Uses a transparent comparator (std::less<>) so lookups with std::string_view do not
 * allocate temporary std::string keys. Special member functions and non-template operations
 * requiring complete Value are defined inline in config/value.hpp.
 */
class Object {
public:
    using key_type = std::string;
    using mapped_type = Value;
    using container_type = std::map<std::string, Value, std::less<>>;
    using value_type = container_type::value_type;
    using size_type = std::size_t;
    using iterator = container_type::iterator;
    using const_iterator = container_type::const_iterator;

    Object() noexcept;
    Object(const Object&);
    Object(Object&&) noexcept;
    Object& operator=(const Object&);
    Object& operator=(Object&&) noexcept;
    ~Object();

    /**
     * @brief Constructs an Object from key-value pairs.
     * @param init Key-value pairs to insert; if duplicate keys appear, later entries overwrite earlier ones.
     */
    Object(std::initializer_list<std::pair<std::string, Value>> init);

    explicit Object(container_type values) noexcept;

    /**
     * @brief Returns a reference to the underlying std::map, preserving value category and constness.
     * @tparam Self Deduced object type (lvalue, const lvalue, or rvalue).
     * @return Forwarded reference to the wrapped std::map<std::string, Value, std::less<>>.
     */
    template <typename Self>
    [[nodiscard]] auto&& underlying(this Self&& self) noexcept {
        return std::forward_like<Self>(self.data_);
    }

    /**
     * @brief Accesses or inserts the value associated with @p key.
     *
     * Performs a transparent lookup without allocating if @p key already exists.
     * If @p key is absent, inserts a default-constructed Null Value under @p key.
     *
     * @param key Key to look up or insert.
     * @return Reference to the mapped Value.
     */
    Value& operator[](std::string_view key);

    /**
     * @brief Bounds-checked transparent lookup by key, preserving value category and constness.
     * @param key Key to search for (does not allocate).
     * @return Forwarded reference to the mapped Value.
     * @throws std::out_of_range If @p key is not present in the object.
     */
    template <typename Self>
    [[nodiscard]] auto&& at(this Self&& self, std::string_view key) {
        auto it = self.data_.find(key);
        if (it == self.data_.end()) {
            throw std::out_of_range("config::Object::at: key not found: " + std::string(key));
        }
        return std::forward_like<Self>(it->second);
    }

    [[nodiscard]] bool contains(std::string_view key) const;
    [[nodiscard]] iterator find(std::string_view key);
    [[nodiscard]] const_iterator find(std::string_view key) const;

    /**
     * @brief Inserts a new key-value pair or overwrites the existing value if @p key is present.
     * @param key Entry key.
     * @param value Entry value.
     * @return Pair of iterator to the entry and a bool indicating whether insertion took place (true) or assignment occurred (false).
     */
    std::pair<iterator, bool> insert_or_assign(std::string key, Value value);

    /**
     * @brief Removes the entry with the given key using transparent lookup (no key allocation).
     * @param key Key to erase.
     * @return Number of elements removed (0 or 1).
     */
    size_type erase(std::string_view key);

    void clear() noexcept;

    [[nodiscard]] size_type size() const noexcept;
    [[nodiscard]] bool empty() const noexcept;

    [[nodiscard]] iterator begin() noexcept;
    [[nodiscard]] iterator end() noexcept;
    [[nodiscard]] const_iterator begin() const noexcept;
    [[nodiscard]] const_iterator end() const noexcept;
    [[nodiscard]] const_iterator cbegin() const noexcept;
    [[nodiscard]] const_iterator cend() const noexcept;

    friend bool operator==(const Object& lhs, const Object& rhs);

private:
    container_type data_;
};

} // namespace config

#include "config/value.hpp"
