#include "Item.h"
#include "InvalidDataException.h"
#include <algorithm>
#include <cctype>

Item::Item()
    : id(0), title(), genre(), pages(1), year(2026), customPrice(-1.0), pageFormat(PageFormat::A4) {}

Item::Item(int id, const std::string& title, const std::string& genre, int pages, int year, PageFormat format)
    : id(id), title(title), genre(genre), pages(pages), year(year), customPrice(-1.0), pageFormat(format) {
    if (title.empty()) {
        throw InvalidDataException("название издания не может быть пустым");
    }
    if (pages <= 0) {
        throw InvalidDataException("количество страниц должно быть больше 0");
    }
    if (year <= 0) {
        throw InvalidDataException("год издания должен быть больше 0");
    }
}

Item::Item(const std::string& title, const std::string& genre, int pages, int year, PageFormat format)
    : Item(0, title, genre, pages, year, format) {}

void Item::setTitle(const std::string& newTitle) {
    if (newTitle.empty()) {
        throw InvalidDataException("название издания не может быть пустым");
    }
    title = newTitle;
}

void Item::setGenre(const std::string& newGenre) {
    genre = newGenre;
}

void Item::setPages(int newPages) {
    if (newPages <= 0) {
        throw InvalidDataException("количество страниц должно быть больше 0");
    }
    pages = newPages;
}

void Item::setYear(int newYear) {
    if (newYear <= 0) {
        throw InvalidDataException("год издания должен быть больше 0");
    }
    year = newYear;
}

void Item::setCustomPrice(double newPrice) {
    if (newPrice < 0.0) {
        throw InvalidDataException("цена не может быть отрицательной");
    }
    customPrice = newPrice;
}

double Item::getFormatMultiplier(PageFormat format) {
    switch (format) {
    case PageFormat::A5:
        return 0.5;
    case PageFormat::A3:
        return 2.0;
    case PageFormat::A4:
    default:
        return 1.0;
    }
}

std::string Item::pageFormatToString(PageFormat format) {
    switch (format) {
    case PageFormat::A5:
        return "A5";
    case PageFormat::A3:
        return "A3";
    case PageFormat::A4:
    default:
        return "A4";
    }
}

PageFormat Item::pageFormatFromString(const std::string& value) {
    std::string upper;
    upper.reserve(value.size());
    for (unsigned char ch : value) {
        upper.push_back(static_cast<char>(std::toupper(ch)));
    }
    if (upper.find("A5") != std::string::npos || upper.find("А5") != std::string::npos) {
        return PageFormat::A5;
    }
    if (upper.find("A3") != std::string::npos || upper.find("А3") != std::string::npos) {
        return PageFormat::A3;
    }
    return PageFormat::A4;
}

void Item::addAttachment(const AttachedFile& file) {
    attachments.push_back(file);
}
