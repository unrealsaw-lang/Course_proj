#include "CatalogService.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <memory>
#include <string_view>

#include "Article.h"
#include "Book.h"
#include "CustomItem.h"
#include "FileManager.h"
#include "IdGenerator.h"
#include "InvalidDataException.h"
#include "NotFoundException.h"
#include "Publisher.h"

namespace {

constexpr double kGlossyCoverSurcharge = 150.0;
constexpr double kHardBindingSurcharge = 200.0;
constexpr double kCentsScale = 100.0;
constexpr int kMinBookPages = 49;

double roundToCents(double value) noexcept {
    return std::round(value * kCentsScale) / kCentsScale;
}

void appendNotePart(std::string &note, std::string_view part) {
    if (part.empty()) {
        return;
    }
    if (!note.empty()) {
        note += ", ";
    }
    note += part;
}

std::string buildOrderNote(const CustomOrderSpec &spec) {
    using Kind = CustomOrderSpec::Kind;
    std::string note = spec.comment;

    appendNotePart(note, std::format("Формат: {}", Item::pageFormatToString(spec.pageFormat)));
    if (spec.kind == Kind::Book || spec.kind == Kind::Custom) {
        appendNotePart(note, spec.hardBinding ? "Переплёт: Твёрдый переплёт" : "Переплёт: Мягкий переплёт");
    }
    if (spec.glossyCover) {
        appendNotePart(note, "Глянцевая обложка");
    }
    if (spec.twoSided) {
        appendNotePart(note, "Двусторонняя печать");
    }
    if (spec.colorPrint) {
        appendNotePart(note, "Цветная печать");
    }
    return note;
}

std::unique_ptr<Item> buildOrderItem(const CustomOrderSpec &spec, Publisher &publisher, std::string_view note) {
    using Kind = CustomOrderSpec::Kind;
    const int countVal = std::max(1, spec.count);
    const std::string resolvedField = spec.field.empty()
                                          ? std::string(spec.kind == Kind::Magazine ? "Периодика" : "Общее")
                                          : spec.field;

    switch (spec.kind) {
    case Kind::Book:
        return std::make_unique<Book>(
            spec.title, resolvedField, std::max(kMinBookPages, countVal), spec.year, nullptr, &publisher, spec.pageFormat);
    case Kind::Article:
        return std::make_unique<Article>(
            spec.title, resolvedField, 1, spec.year, nullptr, countVal, spec.pageFormat);
    case Kind::Magazine:
        return std::make_unique<Magazine>(
            spec.title, resolvedField, countVal, spec.year, 1, &publisher, spec.pageFormat);
    case Kind::Custom:
    default:
        return std::make_unique<CustomItem>(
            spec.title, resolvedField, countVal, spec.year,
            spec.colorPrint, spec.twoSided, std::string(note), spec.pageFormat);
    }
}

void logItemRemoved(int itemId, std::string_view title) {
    if (title.empty()) {
        FileManager::logInfo("CATALOG", std::format("Удалено издание ID={}", itemId));
    } else {
        FileManager::logInfo("CATALOG", std::format("Удалено издание ID={}: {}", itemId, title));
    }
}

} // namespace

CatalogService::CatalogService(Collection<Item *> &catalog) noexcept
    : m_catalog(catalog) {}

Item *CatalogService::findItem(int itemId) const noexcept {
    return m_catalog.findById(itemId);
}

void CatalogService::publish(Item *itemPtr, std::string_view pubName) {
    (void)pubName;
    if (itemPtr == nullptr) {
        throw InvalidDataException("указатель на издание пуст");
    }
    m_catalog += itemPtr;
    if (itemPtr->getId() > 0) {
        m_catalog.reindex();
    }
    FileManager::logInfo("CATALOG", std::format("Опубликовано издание ID={}: {}", itemPtr->getId(), itemPtr->getTitle()));
}

void CatalogService::removeItem(Item *itemPtr) {
    if (itemPtr == nullptr) {
        throw InvalidDataException("указатель на издание пуст");
    }
    const int itemId = itemPtr->getId();
    const std::string title = itemPtr->getTitle();
    if (!m_catalog.remove(itemPtr)) {
        throw NotFoundException("издание не найдено в каталоге");
    }
    logItemRemoved(itemId, title);
}

void CatalogService::removeItemById(int itemId) {
    Item *existing = findItem(itemId);
    const std::string title = (existing != nullptr) ? existing->getTitle() : "";
    if (!m_catalog.removeById(itemId)) {
        throw NotFoundException(std::format("издание с id {} не найдено", itemId));
    }
    logItemRemoved(itemId, title);
}

void CatalogService::setItemPrice(int itemId, double newPrice) {
    if (newPrice < 0.0) {
        throw InvalidDataException("стоимость не может быть отрицательной");
    }
    Item *found = findItem(itemId);
    if (found == nullptr) {
        throw NotFoundException(std::format("издание с id {} не найдено", itemId));
    }
    found->setCustomPrice(newPrice);
    FileManager::logInfo("CATALOG", std::format("Изменена цена издания ID={} -> {}", itemId, newPrice));
}

Magazine *CatalogService::createMagazine(const MagazineSpec &spec, Publisher &publisher) {
    if (spec.title.empty()) {
        throw InvalidDataException("название журнала не должно быть пустым");
    }
    if (spec.pageCount <= 0) {
        throw InvalidDataException("количество страниц должно быть положительным");
    }
    if (spec.issue <= 0) {
        throw InvalidDataException("номер выпуска должен быть положительным");
    }
    if (spec.year <= 0) {
        throw InvalidDataException("год издания должен быть положительным");
    }

    const std::string resolvedField = spec.field.empty() ? std::string("Периодика") : spec.field;
    auto mag = std::make_unique<Magazine>(spec.title, resolvedField, spec.pageCount, spec.year, spec.issue, &publisher);
    IdGenerator::generate(mag.get());
    if (spec.customPrice >= 0.0) {
        mag->setCustomPrice(spec.customPrice);
    }

    Magazine *rawMag = mag.get();
    publish(mag.release(), std::string_view{});
    FileManager::logInfo(
        "CATALOG",
        std::format("Создан и опубликован журнал ID={} «{}» (выпуск №{})", rawMag->getId(), spec.title, spec.issue));
    return rawMag;
}

double CatalogService::calculateCustomPrice(const CustomOrderSpec &spec, Publisher &publisher) const {
    using Kind = CustomOrderSpec::Kind;
    const int qty = std::max(1, spec.quantity);
    const std::string note = buildOrderNote(spec);
    const std::unique_ptr<Item> tempItem = buildOrderItem(spec, publisher, note);

    double unitPrice = tempItem->calculatePrice();
    if (spec.glossyCover) {
        unitPrice += kGlossyCoverSurcharge;
    }
    if (spec.hardBinding && (spec.kind == Kind::Book || spec.kind == Kind::Custom)) {
        unitPrice += kHardBindingSurcharge;
    }
    return roundToCents(unitPrice * static_cast<double>(qty));
}
