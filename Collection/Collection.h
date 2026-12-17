#pragma once

#include <algorithm>
#include <cstddef>
#include <format>
#include <ostream>
#include <ranges>
#include <stdexcept>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

template <typename T>
class Collection {

public:
    using value_type = T;
    using container_type = std::vector<T>;
    using iterator = typename container_type::iterator;
    using const_iterator = typename container_type::const_iterator;
    using size_type = typename container_type::size_type;

    Collection() = default;
    ~Collection() = default;

    void reindex() noexcept {
        m_idToIndex.clear();
        if constexpr (std::is_pointer_v<T>) {
            for (size_type i = 0; i < m_items.size(); ++i) {
                if (m_items[i] != nullptr && m_items[i]->getId() > 0) {
                    m_idToIndex[m_items[i]->getId()] = i;
                }
            }
        }
    }

    bool add(const T &value) {
        if constexpr (std::is_pointer_v<T>) {
            if (value == nullptr) {
                return false;
            }
        }
        if (contains(value)) {
            return false;
        }
        m_items.push_back(value);
        if constexpr (std::is_pointer_v<T>) {
            if (value->getId() > 0) {
                m_idToIndex[value->getId()] = m_items.size() - 1;
            }
        }
        return true;
    }

    Collection &operator+=(const T &value) {
        add(value);
        return *this;
    }

    bool remove(const T &value) {
        const auto it = std::ranges::find(m_items, value);
        if (it == m_items.end()) {
            return false;
        }
        m_items.erase(it);
        reindex();
        return true;
    }

    Collection &operator-=(const T &value) {
        remove(value);
        return *this;
    }

    template <typename Predicate>
    size_type removeIf(Predicate pred) {
        const auto removed = std::ranges::remove_if(m_items, pred);
        if (removed.empty()) {
            return 0;
        }
        const auto count = static_cast<size_type>(std::ranges::distance(removed));
        m_items.erase(removed.begin(), removed.end());
        reindex();
        return count;
    }

    bool removeById(int id) {
        if constexpr (!std::is_pointer_v<T>) {
            return false;
        } else {
            const auto it = std::ranges::find_if(m_items, [id](const T &item) {
                return item != nullptr && item->getId() == id;
            });
            if (it == m_items.end()) {
                return false;
            }
            m_items.erase(it);
            reindex();
            return true;
        }
    }

    T findById(int id) const {
        if constexpr (!std::is_pointer_v<T>) {
            return T{};
        } else {
            if (const auto indexed = m_idToIndex.find(id);
                indexed != m_idToIndex.end() && indexed->second < m_items.size()) {
                if (const auto candidate = m_items[indexed->second];
                    candidate != nullptr && candidate->getId() == id) {
                    return candidate;
                }
            }
            const auto it = std::ranges::find_if(m_items, [id](const T &item) {
                return item != nullptr && item->getId() == id;
            });
            return (it != m_items.end()) ? *it : nullptr;
        }
    }

    template <typename Predicate>
    T findFirst(Predicate pred) const {
        const auto it = std::ranges::find_if(m_items, pred);
        if (it != m_items.end()) {
            return *it;
        }
        if constexpr (std::is_pointer_v<T>) {
            return nullptr;
        } else {
            return T{};
        }
    }

    template <typename Predicate>
    std::vector<T> filter(Predicate pred) const {
        std::vector<T> result;
        for (const auto &item : m_items) {
            if (pred(item)) {
                result.push_back(item);
            }
        }
        return result;
    }

    bool contains(const T &value) const {
        return std::ranges::find(m_items, value) != m_items.end();
    }

    T get(int index) const {
        if (index < 0 || static_cast<size_type>(index) >= m_items.size()) {
            throw std::out_of_range("Index out of range");
        }
        return m_items[static_cast<size_type>(index)];
    }

    T &operator[](size_type index) noexcept {
        return m_items[index];
    }

    const T &operator[](size_type index) const noexcept {
        return m_items[index];
    }

    size_type size() const noexcept { return m_items.size(); }
    bool empty() const noexcept { return m_items.empty(); }

    void clear() noexcept {
        m_items.clear();
        m_idToIndex.clear();
    }

    const std::vector<T> &items() const noexcept { return m_items; }
    std::vector<T> &items() noexcept { return m_items; }

    friend std::ostream &operator<<(std::ostream &os, const Collection<T> &col) {
        os << std::format("[Collection size={}]\n", col.m_items.size());
        for (size_type i = 0; i < col.m_items.size(); ++i) {
            os << std::format("  #{}: ", i + 1);
            if constexpr (std::is_pointer_v<T>) {
                if (col.m_items[i] != nullptr) {
                    os << *col.m_items[i];
                } else {
                    os << "nullptr";
                }
            } else {
                os << col.m_items[i];
            }
            os << '\n';
        }
        return os;
    }

    iterator begin() noexcept { return m_items.begin(); }
    iterator end() noexcept { return m_items.end(); }
    const_iterator begin() const noexcept { return m_items.begin(); }
    const_iterator end() const noexcept { return m_items.end(); }
    const_iterator cbegin() const noexcept { return m_items.cbegin(); }
    const_iterator cend() const noexcept { return m_items.cend(); }

private:
    std::vector<T> m_items;
    std::unordered_map<int, size_type> m_idToIndex;
};
