#include "WorkStorage.h"

#include <algorithm>
#include <format>
#include <memory>
#include <ranges>
#include <string_view>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>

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

void logStorageError(std::string_view tag, std::string_view message) {
    FileManager::logInfo(std::string(tag), std::format("[ERROR] {}", message));
}

QJsonArray attachmentsToJson(const std::vector<AttachedFile> &files) {
    QJsonArray arr;
    for (const AttachedFile &f : files) {
        QJsonObject obj;
        obj[QStringLiteral("fileName")] = QString::fromStdString(f.fileName);
        obj[QStringLiteral("filePath")] = QString::fromStdString(f.filePath);
        obj[QStringLiteral("sizeBytes")] = static_cast<qint64>(f.sizeBytes);
        arr.append(obj);
    }
    return arr;
}

std::vector<AttachedFile> attachmentsFromJson(const QJsonObject &obj) {
    std::vector<AttachedFile> result;
    const QJsonArray arr = obj.value(QStringLiteral("attachments")).toArray();
    result.reserve(static_cast<std::size_t>(arr.size()));
    for (const QJsonValue &val : arr) {
        if (!val.isObject()) {
            continue;
        }
        const QJsonObject fObj = val.toObject();
        const std::string fileName = fObj.value(QStringLiteral("fileName")).toString().toStdString();
        const std::string filePath = fObj.value(QStringLiteral("filePath")).toString().toStdString();
        const long long sizeBytes = static_cast<long long>(fObj.value(QStringLiteral("sizeBytes")).toDouble(0.0));
        if (!fileName.empty() && !filePath.empty() && sizeBytes > 0) {
            result.push_back(AttachedFile{fileName, filePath, sizeBytes});
        }
    }
    return result;
}

QJsonObject workToJson(const StoredWork &work) {
    QJsonObject obj;
    obj[QStringLiteral("id")] = work.id;
    obj[QStringLiteral("type")] = QString::fromStdString(work.type);
    obj[QStringLiteral("title")] = QString::fromStdString(work.title);
    obj[QStringLiteral("genre")] = QString::fromStdString(work.genre);
    obj[QStringLiteral("pages")] = work.pages;
    obj[QStringLiteral("year")] = work.year;
    obj[QStringLiteral("extraInt")] = work.extraInt;
    obj[QStringLiteral("price")] = work.price;
    obj[QStringLiteral("pageFormat")] = QString::fromStdString(Item::pageFormatToString(work.pageFormat));
    obj[QStringLiteral("authorLogin")] = QString::fromStdString(work.authorLogin);
    obj[QStringLiteral("attachments")] = attachmentsToJson(work.attachments);
    return obj;
}

StoredWork workFromJson(const QJsonObject &obj) {
    StoredWork w;
    w.id = obj.value(QStringLiteral("id")).toInt(0);
    w.type = obj.value(QStringLiteral("type")).toString(QStringLiteral("Book")).toStdString();
    w.title = obj.value(QStringLiteral("title")).toString().trimmed().toStdString();
    w.genre = obj.value(QStringLiteral("genre")).toString(QStringLiteral("Общее")).trimmed().toStdString();
    w.pages = obj.value(QStringLiteral("pages")).toInt(1);
    w.year = obj.value(QStringLiteral("year")).toInt(2026);
    w.extraInt = obj.value(QStringLiteral("extraInt")).toInt(1);
    w.price = obj.value(QStringLiteral("price")).toDouble(-1.0);
    w.pageFormat = Item::pageFormatFromString(obj.value(QStringLiteral("pageFormat")).toString().toStdString());
    w.authorLogin = obj.value(QStringLiteral("authorLogin")).toString().trimmed().toStdString();
    w.attachments = attachmentsFromJson(obj);
    return w;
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
    const int pages = std::max(1, work.pages);
    const int year = (work.year > 0) ? work.year : 2026;
    const int extra = std::max(1, work.extraInt);

    if (work.type == "Article") {
        return std::make_unique<Article>(
            work.title, genre, std::max(kDefaultArticlePages, pages), year, author, extra, work.pageFormat);
    }
    if (work.type == "Magazine") {
        return std::make_unique<Magazine>(
            work.title, genre, pages, year, std::max(kDefaultMagazineIssue, extra), &publisher, work.pageFormat);
    }
    return std::make_unique<Book>(
        work.title, genre, std::max(kMinBookPages, pages), year, author, &publisher, work.pageFormat);
}

bool isDuplicateWork(const Publisher &publisher, const StoredWork &work, std::string_view resolvedTitle) {
    const auto &catalog = publisher.getCatalog();
    return std::ranges::any_of(catalog, [&work, resolvedTitle](const Item *existing) {
        return existing != nullptr
               && existing->getTitle() == resolvedTitle
               && existing->getYear() == work.year;
    });
}

} // namespace

std::string WorkStorage::getWorksFilePath() {
    const QString dirPath = FileManager::getDataDirPath();
    QDir dir(dirPath);
    if (!dir.exists()) {
        (void)dir.mkpath(QStringLiteral("."));
    }
    return dir.filePath(QStringLiteral("works.json")).toStdString();
}

std::vector<StoredWork> WorkStorage::loadAllWorks() {
    std::vector<StoredWork> result;
    const QString path = QString::fromStdString(getWorksFilePath());
    QFile file(path);
    if (!file.exists()) {
        return result;
    }
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        logStorageError("WORK_STORAGE", std::format("Не удалось открыть файл произведений: {}", path.toStdString()));
        return result;
    }

    const QByteArray raw = file.readAll();
    file.close();
    if (raw.trimmed().isEmpty()) {
        return result;
    }

    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isArray()) {
        logStorageError(
            "WORK_STORAGE",
            std::format("Ошибка парсинга works.json: {}", parseError.errorString().toStdString()));
        return result;
    }

    const QJsonArray arr = doc.array();
    result.reserve(static_cast<std::size_t>(arr.size()));
    for (const QJsonValue &val : arr) {
        if (!val.isObject()) {
            continue;
        }
        StoredWork w = workFromJson(val.toObject());
        if (!w.title.empty()) {
            result.push_back(std::move(w));
        }
    }
    return result;
}

bool WorkStorage::saveWork(const StoredWork &work) {
    if (work.title.empty()) {
        return false;
    }

    std::vector<StoredWork> list = loadAllWorks();
    const auto it = std::ranges::find_if(list, [&work](const StoredWork &existing) {
        if (work.id > 0 && existing.id == work.id) {
            return true;
        }
        return existing.title == work.title && existing.authorLogin == work.authorLogin;
    });

    if (it != list.end()) {
        StoredWork merged = work;
        if (merged.id <= 0) {
            merged.id = it->id;
        }
        if (merged.attachments.empty() && !it->attachments.empty()) {
            merged.attachments = it->attachments;
        }
        *it = std::move(merged);
    } else {
        StoredWork copy = work;
        if (copy.id <= 0) {
            int maxId = 0;
            for (const StoredWork &item : list) {
                maxId = std::max(maxId, item.id);
            }
            copy.id = maxId + 1;
        }
        list.push_back(std::move(copy));
    }

    QJsonArray arr;
    for (const StoredWork &item : list) {
        arr.append(workToJson(item));
    }

    QSaveFile saveFile(QString::fromStdString(getWorksFilePath()));
    if (!saveFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        logStorageError("WORK_STORAGE", "Не удалось открыть works.json для записи");
        return false;
    }
    saveFile.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
    if (!saveFile.commit()) {
        logStorageError("WORK_STORAGE", "Не удалось сохранить works.json");
        return false;
    }

    FileManager::logInfo("WORK_STORAGE", std::format("Сохранено произведение: {}", work.title));
    return true;
}

bool WorkStorage::removeWork(int workId, const std::string &title) {
    std::vector<StoredWork> list = loadAllWorks();
    const auto oldSize = list.size();
    std::erase_if(list, [workId, &title](const StoredWork &w) {
        if (workId > 0 && w.id == workId) {
            return true;
        }
        return !title.empty() && w.title == title;
    });

    if (list.size() == oldSize) {
        return false;
    }

    QJsonArray arr;
    for (const StoredWork &item : list) {
        arr.append(workToJson(item));
    }

    QSaveFile saveFile(QString::fromStdString(getWorksFilePath()));
    if (!saveFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }
    saveFile.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
    return saveFile.commit();
}

void WorkStorage::loadWorks(Publisher &publisher) {
    const std::vector<StoredWork> works = loadAllWorks();
    for (const StoredWork &w : works) {
        if (w.title.empty() || isDuplicateWork(publisher, w, w.title)) {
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
            logStorageError(
                "WORK_STORAGE",
                std::format("Пропущено произведение «{}»: {}", w.title, ex.what()));
        }
    }
}

void WorkStorage::syncFromPublisher(const Publisher &publisher) {
    std::vector<StoredWork> list;
    const auto &catalog = publisher.getCatalog();
    list.reserve(catalog.size());

    for (const Item *itemPtr : catalog) {
        if (itemPtr == nullptr) {
            continue;
        }
        StoredWork w;
        w.id = itemPtr->getId();
        w.title = itemPtr->getTitle();
        w.genre = itemPtr->getGenre();
        w.pages = itemPtr->getPages();
        w.year = itemPtr->getYear();
        w.price = itemPtr->hasCustomPrice() ? itemPtr->getCustomPrice() : -1.0;
        w.pageFormat = itemPtr->getPageFormat();
        w.attachments = itemPtr->getAttachments();

        if (const auto *book = dynamic_cast<const Book *>(itemPtr)) {
            w.type = "Book";
            w.extraInt = 1;
            if (book->getAuthor() != nullptr && book->getAuthor()->getAuth() != nullptr) {
                w.authorLogin = book->getAuthor()->getAuth()->getLogin();
            }
        } else if (const auto *art = dynamic_cast<const Article *>(itemPtr)) {
            w.type = "Article";
            w.extraInt = art->getVolumes();
            if (art->getAuthor() != nullptr && art->getAuthor()->getAuth() != nullptr) {
                w.authorLogin = art->getAuthor()->getAuth()->getLogin();
            }
        } else if (const auto *mag = dynamic_cast<const Magazine *>(itemPtr)) {
            w.type = "Magazine";
            w.extraInt = mag->getIssue();
        } else {
            w.type = "Custom";
        }
        list.push_back(std::move(w));
    }

    QJsonArray arr;
    for (const StoredWork &item : list) {
        arr.append(workToJson(item));
    }

    QSaveFile saveFile(QString::fromStdString(getWorksFilePath()));
    if (saveFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        saveFile.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
        (void)saveFile.commit();
    }
}
