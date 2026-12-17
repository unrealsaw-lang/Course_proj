// CustomItem.cpp
#include "CustomItem.h"
#include <iomanip>
#include <sstream>

namespace {
constexpr double kCustomBaseCost = 8.00;
constexpr double kCustomPageRate = 0.40;
constexpr double kColorPrintMultiplier = 2.20;
constexpr double kStandardPrintMultiplier = 1.00;
constexpr double kTwoSidedFactor = 0.85;
constexpr double kOneSidedFactor = 1.00;
} // namespace

CustomItem::CustomItem()
    : Item(), colorPrint(false), twoSided(false), comment() {}

CustomItem::CustomItem(int id, const std::string& title, const std::string& genre, int pages, int year,
                       bool colorPrint, bool twoSided, const std::string& comment, PageFormat format)
    : Item(id, title, genre, pages, year, format), colorPrint(colorPrint), twoSided(twoSided), comment(comment) {}

CustomItem::CustomItem(const std::string& title, const std::string& genre, int pages, int year,
                       bool colorPrint, bool twoSided, const std::string& comment, PageFormat format)
    : Item(title, genre, pages, year, format), colorPrint(colorPrint), twoSided(twoSided), comment(comment) {}

double CustomItem::calculatePrice() const {
    if (hasCustomPrice()) {
        return getCustomPrice();
    }
    const int p = getPages() > 0 ? getPages() : 0;
    const double colorFactor = colorPrint ? kColorPrintMultiplier : kStandardPrintMultiplier;
    const double duplexFactor = twoSided ? kTwoSidedFactor : kOneSidedFactor;
    return kCustomBaseCost
        + static_cast<double>(p) * kCustomPageRate * getFormatMultiplier() * colorFactor * duplexFactor;
}

std::string CustomItem::getInfo() const {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2);
    oss << "[Инд. заказ] " << getTitle()
        << " | Тема: " << getGenre()
        << " | Формат: " << pageFormatToString(getPageFormat())
        << " | Стр.: " << getPages()
        << " | Печать: " << (colorPrint ? "Цветная" : "Ч/Б")
        << ", " << (twoSided ? "Двусторонняя" : "Односторонняя")
        << " | Цена: " << calculatePrice() << " BYN";
    if (!comment.empty()) {
        oss << " | Комментарий: " << comment;
    }
    return oss.str();
}