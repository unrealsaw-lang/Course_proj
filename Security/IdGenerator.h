#pragma once

#include <cstddef>
#include <type_traits>

class Person;
class Item;
class Order;
class Publisher;

class IdGenerator {
public:
    template <typename T>
    static void generate(T *obj) {
        if (obj == nullptr) {
            return;
        }

        int id = 0;
        if constexpr (std::is_base_of_v<Person, T>) {
            personCount += 1;
            id = 10000 + static_cast<int>(personCount);
        } else if constexpr (std::is_base_of_v<Item, T>) {
            itemCount += 1;
            id = 20000 + static_cast<int>(itemCount);
        } else if constexpr (std::is_base_of_v<Order, T>) {
            orderCount += 1;
            id = 30000 + static_cast<int>(orderCount);
        } else if constexpr (std::is_base_of_v<Publisher, T>) {
            publisherCount += 1;
            id = 40000 + static_cast<int>(publisherCount);
        } else {
            static_assert(sizeof(T) == 0, "Invalid type for IdGenerator");
            return;
        }

        obj->setId(id);
    }

    template <typename T>
    static void generate(T &obj) {
        generate(&obj);
    }

private:
    static std::size_t personCount;
    static std::size_t itemCount;
    static std::size_t orderCount;
    static std::size_t publisherCount;
};