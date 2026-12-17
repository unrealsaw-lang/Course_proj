#include "Magazine.h"
#include "InvalidDataException.h"
#include "Publisher.h"
#include <iomanip>
#include <sstream>

namespace {
constexpr double kMagazineBaseCost = 18.00;
constexpr double kMagazinePageRate = 0.25;
constexpr double kMagazineSpecialIssueSurcharge = 6.00;
constexpr int kMagazineSpecialIssueThreshold = 10;
} // namespace

Magazine::Magazine() : Item(), issue(1), publisher(nullptr) {}

Magazine::Magazine(int id, const std::string& title, const std::string& genre, int pages, int year,
                   int issue, Publisher* publisher, PageFormat format)
    : Item(id, title, genre, pages, year, format), issue(issue), publisher(publisher) {
    if (issue <= 0) {
        throw InvalidDataException("номер выпуска журнала должен быть больше 0");
    }
}

Magazine::Magazine(const std::string& title, const std::string& genre, int pages, int year,
                   int issue, Publisher* publisher, PageFormat format)
    : Item(title, genre, pages, year, format), issue(issue), publisher(publisher) {
    if (issue <= 0) {
        throw InvalidDataException("номер выпуска журнала должен быть больше 0");
    }
}

void Magazine::setIssue(int newIssue) {
    if (newIssue <= 0) {
        throw InvalidDataException("номер выпуска журнала должен быть больше 0");
    }
    issue = newIssue;
}

void Magazine::setPublisher(Publisher* newPublisher) {
    publisher = newPublisher;
}

double Magazine::calculatePrice() const {
    if (hasCustomPrice()) {
        return getCustomPrice();
    }
    const int p = getPages() > 0 ? getPages() : 0;
    const double surcharge = (issue > kMagazineSpecialIssueThreshold) ? kMagazineSpecialIssueSurcharge : 0.0;
    return kMagazineBaseCost
           + static_cast<double>(p) * kMagazinePageRate * getFormatMultiplier()
           + surcharge;
}

std::string Magazine::getInfo() const {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2);
    oss << "[Журнал] " << getTitle()
        << " | Выпуск №" << issue
        << " | Изд-во: " << (publisher ? publisher->getName() : "Не указано")
        << " | Рубрика: " << getGenre()
        << " | Формат: " << pageFormatToString(getPageFormat())
        << " | Стр.: " << getPages()
        << " | Год: " << getYear()
        << " | Цена: " << calculatePrice() << " BYN";
    return oss.str();
}
