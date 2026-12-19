#include "Book.h"
#include "InvalidDataException.h"
#include "Publisher.h"
#include <iomanip>
#include <sstream>

namespace {
constexpr double kBookBaseCost = 14.00;
constexpr double kBookPageRate = 0.22;
constexpr double kA5format = 0.50;
}

Book::Book() : Item(), author(nullptr), publisher(nullptr) {}

Book::Book(int id, const std::string& title, const std::string& genre, int pages, int year,
           Author* author, Publisher* publisher, PageFormat format)
    : Item(id, title, genre, pages, year, format), author(author), publisher(publisher) {
    if (pages <= 48) { throw InvalidDataException("книга должна содержать более 48 страниц"); }
}

Book::Book(const std::string& title, const std::string& genre, int pages, int year,
           Author* author, Publisher* publisher, PageFormat format)
    : Item(title, genre, pages, year, format), author(author), publisher(publisher) {
    if (pages <= 48) { throw InvalidDataException("книга должна содержать более 48 страниц"); }
}

void Book::setAuthor(Author* newAuthor) {
     if (!newAuthor) { throw InvalidDataException("автор должен существовать"); }
    author = newAuthor;
}

void Book::setPublisher(Publisher* newPublisher) {
     if (!newPublisher) { throw InvalidDataException("издатель должен существовать"); }
    publisher = newPublisher;
}

double Book::calculatePrice() const {
    if (hasCustomPrice()) { return getCustomPrice(); }

    const int p = getPages() > 0 ? getPages() : 0;
    return kBookBaseCost + static_cast<double>(p) * kBookPageRate * kA5format;
}

std::string Book::getInfo() const {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2);
    oss << "[Книга] " << getTitle()
        << " | Автор: " << (author ? author->getName() : "Не указан")
        << " | Изд-во: " << (publisher ? publisher->getName() : "Не указано")
        << " | Жанр: " << getGenre()
        << " | Формат: " << pageFormatToString(getPageFormat())
        << " | Стр.: " << getPages()
        << " | Год: " << getYear()
        << " | Цена: " << calculatePrice() << " BYN";
    return oss.str();
}
