#pragma once

#include <algorithm>
#include <cstddef>
#include <iostream>
#include <ostream>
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

    void reindex() {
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

    bool remove(const T &value) {
        for (size_type i = 0; i < m_items.size(); ++i) {
            if (m_items[i] == value) {
                m_items.erase(m_items.begin() + static_cast<std::ptrdiff_t>(i));
                reindex();
                return true;
            }
        }
        return false;
    }

    template <typename Predicate>
    size_type removeIf(Predicate pred) {
        const auto oldSize = m_items.size();
        m_items.erase(std::remove_if(m_items.begin(), m_items.end(), pred), m_items.end());
        const auto removedCount = oldSize - m_items.size();
        if (removedCount > 0) {
            reindex();
        }
        return removedCount;
    }

    bool removeById(int id) {
        if constexpr (std::is_pointer_v<T>) {
            for (size_type i = 0; i < m_items.size(); ++i) {
                if (m_items[i] != nullptr && m_items[i]->getId() == id) {
                    m_items.erase(m_items.begin() + static_cast<std::ptrdiff_t>(i));
                    reindex();
                    return true;
                }
            }
        }
        return false;
    }

    T findById(int id) const {
        if constexpr (std::is_pointer_v<T>) {
            const auto indexed = m_idToIndex.find(id);
            if (indexed != m_idToIndex.end() && indexed->second < m_items.size()) {
                T candidate = m_items[indexed->second];
                if (candidate != nullptr && candidate->getId() == id) {
                    return candidate;
                }
            }
            for (const T &item : m_items) {
                if (item != nullptr && item->getId() == id) {
                    return item;
                }
            }
            return nullptr;
        } else {
            return T{};
        }
    }

    template <typename Predicate>
    T findFirst(Predicate pred) const {
        for (const T &item : m_items) {
            if (pred(item)) {
                return item;
            }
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
        for (const T &item : m_items) {
            if (pred(item)) {
                result.push_back(item);
            }
        }
        return result;
    }

    bool contains(const T &value) const {
        return std::find(m_items.begin(), m_items.end(), value) != m_items.end();
    }

    int indexOf(const T &value) const {
        for (size_type i = 0; i < m_items.size(); ++i) {
            if (m_items[i] == value) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    T get(int index) const {
        if (index < 0 || index >= static_cast<int>(m_items.size())) {
            throw std::out_of_range("Index out of range");
        }
        return m_items[static_cast<size_type>(index)];
    }

    T &operator[](size_type index) {
        return m_items[index];
    }

    const T &operator[](size_type index) const {
        return m_items[index];
    }

    size_type size() const noexcept {
        return m_items.size();
    }

    int getSize() const noexcept {
        return static_cast<int>(m_items.size());
    }

    bool empty() const noexcept {
        return m_items.empty();
    }

    void clear() noexcept {
        m_items.clear();
        m_idToIndex.clear();
    }

    const std::vector<T> &items() const noexcept {
        return m_items;
    }

    std::vector<T> &items() noexcept {
        return m_items;
    }

    void print(std::ostream &os = std::cout) const {
        for (size_type i = 0; i < m_items.size(); ++i) {
            os << "\nObject " << i + 1 << "): ";
            if constexpr (std::is_pointer_v<T>) {
                if (m_items[i] != nullptr) {
                    os << *m_items[i];
                } else {
                    os << "nullptr";
                }
            } else {
                os << m_items[i];
            }
            os << "\n";
        }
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