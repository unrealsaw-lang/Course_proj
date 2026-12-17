// Article.cpp
#include "Article.h"
#include "InvalidDataException.h"
#include <iomanip>
#include <sstream>

namespace {
constexpr double kArticleBaseCost = 12.00;
constexpr double kArticlePageRate = 0.30;
constexpr double kArticleVolumeRate = 8.00;
constexpr double kA5format = 0.50;
} // namespace

Article::Article() : Item(), author(nullptr), volumes(1) {}

Article::Article(int id, const std::string& title, const std::string& genre, int pages, int year,
                 Author* author, int volumes, PageFormat format)
    : Item(id, title, genre, pages, year, format), author(author), volumes(volumes) {
    if (volumes <= 0) {
        throw InvalidDataException("количество томов статьи должно быть больше 0");
    }
}

Article::Article(const std::string& title, const std::string& genre, int pages, int year,
                 Author* author, int volumes, PageFormat format)
    : Item(title, genre, pages, year, format), author(author), volumes(volumes) {
    if (volumes <= 0) {
        throw InvalidDataException("количество томов статьи должно быть больше 0");
    }
}

void Article::setAuthor(Author* newAuthor) {
    author = newAuthor;
}

void Article::setVolumes(int newVolumes) {
    if (newVolumes <= 0) {
        throw InvalidDataException("количество томов статьи должно быть больше 0");
    }
    volumes = newVolumes;
}

double Article::calculatePrice() const {
    if (hasCustomPrice()) {
        return getCustomPrice();
    }
    const int p = getPages() > 0 ? getPages() : 0;
    const int v = volumes > 0 ? volumes : 1;
    return kArticleBaseCost
        + static_cast<double>(p) * kArticlePageRate * getFormatMultiplier()
        + static_cast<double>(v) * kArticleVolumeRate * kA5format;
}

std::string Article::getInfo() const {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2);
    oss << "[Статья] " << getTitle()
        << " | Автор: " << (author ? author->getName() : "Не указан")
        << " | Тематика: " << getGenre()
        << " | Формат: " << pageFormatToString(getPageFormat())
        << " | Стр.: " << getPages()
        << " | Томов: " << volumes
        << " | Год: " << getYear()
        << " | Цена: " << calculatePrice() << " BYN";
    return oss.str();
}
