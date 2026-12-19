#include "WorkStorage.h"

#include <algorithm>
#include <format>
#include <memory>
#include <ranges>
#include <string_view>
#include <utility>

#include <QJsonObject>

#include "Article.h"
#include "AttachmentService.h"
#include "Author.h"
#include "Book.h"
#include "FileManager.h"
#include "IdGenerator.h"
#include "InvalidDataException.h"
#include "Magazine.h"
#include "Publisher.h"

namespace {

    constexpr int kMinBookPages = 49;
    constexpr int kDefaultArticlePages = 1;
    constexpr int kDefaultMagazineIssue = 1;
    constexpr int kDefaultWorkYear = 2026;
    constexpr std::string_view kTag = "WORK_STORAGE";

    QJsonObject workToJson(const StoredWork &work) {
        QJsonObject obj;
        obj[QStringLiteral("id")] = work.id;
        obj[QStringLiteral("type")] = QString::fromStdString(work.type);
        obj[QStringLiteral("title")] = QString::fromStdString(work.title);
        obj[QStringLiteral("genre")] = QString::fromStdString(work.genre);
        obj[QStringLiteral("pages")] = work.pages;
        obj[QStringLiteral("year")] = work.year;
        if (work.type == "Article") {
            obj[QStringLiteral("volumes")] = work.volumes;
        }
        else if (work.type == "Magazine") {
            obj[QStringLiteral("issue")] = work.issue;
        }
        obj[QStringLiteral("price")] = work.price;
        obj[QStringLiteral("pageFormat")] = QString::fromStdString(Item::pageFormatToString(work.pageFormat));
        obj[QStringLiteral("authorLogin")] = QString::fromStdString(work.authorLogin);
        obj[QStringLiteral("attachments")] = Storage::attachmentsToJson(work.attachments);
        return obj;
    }

    StoredWork workFromJson(const QJsonObject &obj) {
        StoredWork w;
        w.id = obj.value(QStringLiteral("id")).toInt(0);
        w.type = obj.value(QStringLiteral("type")).toString(QStringLiteral("Book")).toStdString();
        w.title = obj.value(QStringLiteral("title")).toString().trimmed().toStdString();
        w.genre = obj.value(QStringLiteral("genre")).toString(QStringLiteral("Общее")).trimmed().toStdString();
        w.pages = obj.value(QStringLiteral("pages")).toInt(kDefaultArticlePages);
        w.year = obj.value(QStringLiteral("year")).toInt(kDefaultWorkYear);

        const int legacyExtra = obj.value(QStringLiteral("extraInt")).toInt(kDefaultMagazineIssue);
        w.volumes = obj.value(QStringLiteral("volumes")).toInt(w.type == "Article" ? legacyExtra : 1);
        w.issue = obj.value(QStringLiteral("issue")).toInt(w.type == "Magazine" ? legacyExtra : kDefaultMagazineIssue);

        w.price = obj.value(QStringLiteral("price")).toDouble(-1.0);
        w.pageFormat = Item::pageFormatFromString(obj.value(QStringLiteral("pageFormat")).toString().toStdString());
        w.authorLogin = obj.value(QStringLiteral("authorLogin")).toString().trimmed().toStdString();
        w.attachments = Storage::attachmentsFromJson(obj);
        return w;
    }

    bool writeWorksList(const std::vector<StoredWork> &list, bool logErrors) {
        return Storage::writeJsonArray(
            WorkStorage::getWorksFilePath(),
            list,
            workToJson,
            kTag,
            "Не удалось открыть works.json для записи",
            "Не удалось сохранить works.json",
            logErrors);
    }

    Author *resolveAuthor(Publisher &publisher, std::string_view authorLogin) {
        if (authorLogin.empty()) {
            return nullptr;
        }
        const auto &authors = publisher.getAuthors();
        const auto it = std::ranges::find_if(authors, [authorLogin](const Author *a) {
            return a != nullptr && a->getAuth() != nullptr && a->getAuth()->getLogin() == authorLogin;
        });
        return (it != authors.end()) ? *it : nullptr;
    }

    std::unique_ptr<Item> buildStoredItem(const StoredWork &work, Author *author, Publisher &publisher) {
        const std::string genre = work.genre.empty() ? std::string("Общее") : work.genre;
        const int pages = std::max(kDefaultArticlePages, work.pages);
        const int year = (work.year > 0) ? work.year : kDefaultWorkYear;

        if (work.type == "Article") {
            const int volumes = std::max(1, work.volumes);
            return std::make_unique<Article>(work.title, genre, pages, year, author, volumes, work.pageFormat);
        }
        if (work.type == "Magazine") {
            const int issue = std::max(kDefaultMagazineIssue, work.issue);
            return std::make_unique<Magazine>(work.title, genre, pages, year, issue, &publisher, work.pageFormat);
        }
        return std::make_unique<Book>(
            work.title, genre, std::max(kMinBookPages, pages), year, author, &publisher, work.pageFormat);
    }

    StoredWork makeStoredWork(const Item &item) {
        StoredWork w;
        w.id = item.getId();
        w.title = item.getTitle();
        w.genre = item.getGenre();
        w.pages = item.getPages();
        w.year = item.getYear();
        w.price = item.hasCustomPrice() ? item.getCustomPrice() : -1.0;
        w.pageFormat = item.getPageFormat();
        w.attachments = item.getAttachments();

        if (const auto *book = dynamic_cast<const Book *>(&item)) {
            w.type = "Book";
            w.authorLogin = Storage::loginOfPerson(book->getAuthor());
        }
        else if (const auto *art = dynamic_cast<const Article *>(&item)) {
            w.type = "Article";
            w.volumes = art->getVolumes();
            w.authorLogin = Storage::loginOfPerson(art->getAuthor());
        }
        else if (const auto *mag = dynamic_cast<const Magazine *>(&item)) {
            w.type = "Magazine";
            w.issue = mag->getIssue();
        }
        else {
            w.type = "Custom";
        }
        return w;
    }

}

std::string WorkStorage::getWorksFilePath() {
    return Storage::resolveDataFilePath("works.json");
}

std::vector<StoredWork> WorkStorage::loadAllWorks() {
    return Storage::loadJsonArray<StoredWork>(
        getWorksFilePath(),
        kTag,
        "Не удалось открыть файл произведений:",
        "Ошибка парсинга works.json:",
        workFromJson,
        [](const StoredWork &w) { return !w.title.empty(); });
}

bool WorkStorage::saveWork(const StoredWork &work) {
    if (work.title.empty()) {
        return false;
    }
    std::vector<StoredWork> list = loadAllWorks();
    int maxId = 0;
    for (const StoredWork &item : list) {
        maxId = std::max(maxId, item.id);
    }

    Storage::upsertByKey(
        list,
        work,
        [&work](const StoredWork &existing) {
            if (work.id > 0 && existing.id == work.id) {
                return true;
            }
            return existing.title == work.title && existing.authorLogin == work.authorLogin;
        },
        [](const StoredWork &existing, const StoredWork &incoming) {
            StoredWork merged = incoming;
            if (merged.id <= 0) {
                merged.id = existing.id;
            }
            if (merged.attachments.empty() && !existing.attachments.empty()) {
                merged.attachments = existing.attachments;
            }
            return merged;
        });

    if (list.back().id <= 0) {
        list.back().id = maxId + 1;
    }

    if (!writeWorksList(list, true)) {
        return false;
    }
    FileManager::logInfo(std::string(kTag), std::format("Сохранено произведение: {}", work.title));
    return true;
}

bool WorkStorage::removeWork(int workId, const std::string &title) {
    std::vector<StoredWork> list = loadAllWorks();
    const auto oldSize = list.size();
    std::erase_if(list, [workId, &title](const StoredWork &w) {
        return (workId > 0 && w.id == workId) || (!title.empty() && w.title == title);
    });
    return (list.size() != oldSize) && writeWorksList(list, false);
}

void WorkStorage::loadWorks(Publisher &publisher) {
    const auto &catalog = publisher.getCatalog();
    for (const StoredWork &w : loadAllWorks()) {
        const bool exists = std::ranges::any_of(catalog, [&w](const Item *existing) {
            return existing != nullptr && existing->getTitle() == w.title && existing->getYear() == w.year;
        });
        if (exists) {
            continue;
        }

        Author *author = resolveAuthor(publisher, w.authorLogin);
        try {
            std::unique_ptr<Item> itemPtr = buildStoredItem(w, author, publisher);
            if (w.id > 0) {
                itemPtr->setId(w.id);
            } else {
                IdGenerator::generate(itemPtr.get());
            }
            if (w.price >= 0.0) {
                itemPtr->setCustomPrice(w.price);
            }

            Item *rawItem = itemPtr.get();
            publisher.publish(itemPtr.release());
            if (author != nullptr) {
                author->addWork(rawItem);
            }
            for (const AttachedFile &f : w.attachments) {
                publisher.attachItemFile(AttachmentRequest{rawItem->getId(), f.fileName, f.filePath, f.sizeBytes});
            }
        } catch (const InvalidDataException &ex) {
            Storage::logStorageError(kTag, std::format("Пропущено произведение «{}»: {}", w.title, ex.what()));
        }
    }
}

void WorkStorage::syncFromPublisher(const Publisher &publisher) {
    std::vector<StoredWork> list;
    const auto &catalog = publisher.getCatalog();
    list.reserve(catalog.size());
    for (const Item *itemPtr : catalog) {
        if (itemPtr != nullptr) {
            list.push_back(makeStoredWork(*itemPtr));
        }
    }
    (void)writeWorksList(list, false);
}
