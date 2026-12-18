#pragma once

#include <string>
#include <string_view>

#include "Collection.h"
#include "Item.h"
#include "Magazine.h"

class Publisher;

struct MagazineSpec {
    std::string title;
    std::string field;
    int pageCount;
    int year = 2026;
    int issue;
    double customPrice;
};

struct CustomOrderSpec {
    using enum PageFormat;

    enum class Kind {
        Book = 0,
        Article = 1,
        Magazine = 2,
        Custom = 3
    };

    Kind kind = Kind::Book;
    std::string title;
    std::string field;
    std::string comment;
    int count;
    int year = 2026;
    int quantity;
    PageFormat pageFormat = A5;
    bool hardBinding;
    bool glossyCover;
    bool colorPrint;
    bool twoSided;
    int deadlineYear;
    int deadlineMonth;
    int deadlineDay;
    int orderYear = 2026;
    int orderMonth;
    int orderDay;
};

class CatalogService {
public:
    explicit CatalogService(Collection<Item *> &catalog) noexcept;

    Item *findItem(int itemId) const noexcept;
    void publish(Item *itemPtr, std::string_view pubName);
    void removeItem(Item *itemPtr);
    void removeItemById(int itemId);
    void setItemPrice(int itemId, double newPrice);
    Magazine *createMagazine(const MagazineSpec &spec, Publisher &publisher);
    double calculateCustomPrice(const CustomOrderSpec &spec, Publisher &publisher) const;

private:
    Collection<Item *> &m_catalog;
};
