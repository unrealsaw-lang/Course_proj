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
    int pageCount = 1;
    int year = 2026;
    int issue = 1;
    double customPrice = -1.0;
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
    int count = 1;
    int year = 2026;
    int quantity = 1;
    PageFormat pageFormat = A4;
    bool hardBinding = false;
    bool glossyCover = false;
    bool colorPrint = false;
    bool twoSided = false;
    int deadlineYear = 2026;
    int deadlineMonth = 12;
    int deadlineDay = 31;
    int orderYear = 2026;
    int orderMonth = 12;
    int orderDay = 17;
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
