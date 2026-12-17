#include "WorkStorage.h"

#include <algorithm>
#include <utility>

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QString>
#include <QUuid>

#include "Article.h"
#include "Author.h"
#include "AuthorizationInfo.h"
#include "Book.h"
#include "IdGenerator.h"
#include "Item.h"
#include "PublishingSystemException.h"
#include "Publisher.h"
#include "UserStorage.h"

namespace {

QString resolveDbPath(const std::string &rawPath) {
    if (!rawPath.empty() && rawPath != "publishing_system.sqlite") {
        return QString::fromStdString(rawPath);
    }
    QString dirPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (dirPath.isEmpty()) {
        dirPath = QDir::currentPath();
    }
    QDir().mkpath(dirPath);
    return QDir(dirPath).filePath(QStringLiteral("publishing_system.sqlite"));
}

constexpr const char *kCreateWorksSql = R"SQL(
CREATE TABLE IF NOT EXISTS works (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    author_login TEXT NOT NULL,
    work_type TEXT NOT NULL,
    title TEXT NOT NULL,
    field TEXT NOT NULL,
    year INTEGER NOT NULL,
    page_count INTEGER NOT NULL,
    volumes INTEGER NOT NULL,
    custom_price REAL NOT NULL DEFAULT -1.0,
    annotation TEXT NOT NULL DEFAULT '',
    UNIQUE(author_login, title, year)
)
)SQL";

constexpr const char *kCreateAttachmentsSql = R"SQL(
CREATE TABLE IF NOT EXISTS work_attachments (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    work_id INTEGER NOT NULL,
    file_name TEXT NOT NULL,
    file_path TEXT NOT NULL,
    size_bytes INTEGER NOT NULL,
    FOREIGN KEY(work_id) REFERENCES works(id) ON DELETE CASCADE
)
)SQL";

constexpr const char *kSaveWorkSql = R"SQL(
INSERT INTO works (
    author_login, work_type, title, field, year, page_count, volumes, custom_price, annotation
) VALUES (
    :author_login, :work_type, :title, :field, :year, :page_count, :volumes, :custom_price, :annotation
)
ON CONFLICT(author_login, title, year) DO UPDATE SET
    work_type = excluded.work_type,
    field = excluded.field,
    page_count = excluded.page_count,
    volumes = excluded.volumes,
    custom_price = excluded.custom_price,
    annotation = excluded.annotation
)SQL";

constexpr const char *kSelectWorkIdSql = R"SQL(
SELECT id FROM works
WHERE author_login = :author_login AND title = :title AND year = :year
)SQL";

constexpr const char *kDeleteAttachmentsByWorkIdSql = R"SQL(
DELETE FROM work_attachments WHERE work_id = :work_id
)SQL";

constexpr const char *kInsertAttachmentSql = R"SQL(
INSERT INTO work_attachments (work_id, file_name, file_path, size_bytes)
VALUES (:work_id, :file_name, :file_path, :size_bytes)
)SQL";

constexpr const char *kDeleteWorkSql = R"SQL(
DELETE FROM works
WHERE author_login = :author_login AND title = :title AND year = :year
)SQL";

constexpr const char *kSelectWorksSql = R"SQL(
SELECT id, author_login, work_type, title, field, year, page_count, volumes, custom_price, annotation
FROM works
ORDER BY id ASC
)SQL";

constexpr const char *kSelectAttachmentsSql = R"SQL(
SELECT file_name, file_path, size_bytes
FROM work_attachments
WHERE work_id = :work_id
ORDER BY id ASC
)SQL";

struct WorkDbGuard {
    explicit WorkDbGuard(const QString &dbPath)
        : connName(QStringLiteral("work_conn_") + QUuid::createUuid().toString(QUuid::WithoutBraces)) {
        if (!QSqlDatabase::isDriverAvailable(QStringLiteral("QSQLITE"))) {
            qWarning() << "WorkStorage: QSQLITE driver is NOT available!";
            return;
        }
        db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connName);
        db.setDatabaseName(dbPath);
        isOpen = db.open();
        if (!isOpen) {
            qWarning() << "WorkStorage: failed to open DB" << dbPath << ":" << db.lastError().text();
        } else {
            QSqlQuery pragma(db);
            pragma.exec(QStringLiteral("PRAGMA foreign_keys = ON;"));
        }
    }

    ~WorkDbGuard() {
        if (db.isOpen()) {
            db.close();
        }
        db = QSqlDatabase();
        if (!connName.isEmpty()) {
            QSqlDatabase::removeDatabase(connName);
        }
    }

    QString connName;
    QSqlDatabase db;
    bool isOpen = false;
};

Author *findAuthorByLogin(const Publisher &publisher, const std::string &login) {
    const auto &authors = publisher.getAuthors();
    const auto it = std::find_if(authors.begin(), authors.end(), [&login](const Author *a) {
        return a != nullptr && a->getAuth() != nullptr && a->getAuth()->getLogin() == login;
    });
    return (it != authors.end()) ? *it : nullptr;
}

} // namespace

WorkStorage::WorkStorage(std::string dbPath)
    : m_dbPath(std::move(dbPath)) {}

bool WorkStorage::init() {
    WorkDbGuard guard(resolveDbPath(m_dbPath));
    if (!guard.isOpen) {
        return false;
    }

    QSqlQuery q(guard.db);
    if (!q.exec(QString::fromLatin1(kCreateWorksSql))) {
        qWarning() << "WorkStorage: init works failed:" << q.lastError().text();
        return false;
    }
    if (!q.exec(QString::fromLatin1(kCreateAttachmentsSql))) {
        qWarning() << "WorkStorage: init attachments failed:" << q.lastError().text();
        return false;
    }
    return true;
}

bool WorkStorage::saveWork(const Author &author, const Item &item) {
    if (!init() || author.getAuth() == nullptr) {
        return false;
    }

    WorkDbGuard guard(resolveDbPath(m_dbPath));
    if (!guard.isOpen) {
        return false;
    }

    std::string workType = "Article";
    int volumes = 1;
    std::string annotation;

    if (dynamic_cast<const Book *>(&item) != nullptr) {
        workType = "Book";
    } else if (const auto *art = dynamic_cast<const Article *>(&item)) {
        workType = "Article";
        volumes = art->getVolumes();
    }

    const QString qLogin = QString::fromStdString(author.getAuth()->getLogin());
    const QString qTitle = QString::fromStdString(item.getTitle());

    QSqlQuery q(guard.db);
    if (!q.prepare(QString::fromLatin1(kSaveWorkSql))) {
        qWarning() << "WorkStorage: prepare saveWork failed:" << q.lastError().text();
        return false;
    }
    q.bindValue(QStringLiteral(":author_login"), qLogin);
    q.bindValue(QStringLiteral(":work_type"), QString::fromStdString(workType));
    q.bindValue(QStringLiteral(":title"), qTitle);
    q.bindValue(QStringLiteral(":field"), QString::fromStdString(item.getGenre()));
    q.bindValue(QStringLiteral(":year"), item.getYear());
    q.bindValue(QStringLiteral(":page_count"), item.getPages());
    q.bindValue(QStringLiteral(":volumes"), volumes);
    q.bindValue(QStringLiteral(":custom_price"), static_cast<double>(item.getCustomPrice()));
    q.bindValue(QStringLiteral(":annotation"), QString::fromStdString(annotation));

    if (!q.exec()) {
        qWarning() << "WorkStorage: saveWork failed:" << q.lastError().text();
        return false;
    }

    QSqlQuery idQuery(guard.db);
    idQuery.prepare(QString::fromLatin1(kSelectWorkIdSql));
    idQuery.bindValue(QStringLiteral(":author_login"), qLogin);
    idQuery.bindValue(QStringLiteral(":title"), qTitle);
    idQuery.bindValue(QStringLiteral(":year"), item.getYear());
    if (!idQuery.exec() || !idQuery.next()) {
        return false;
    }
    const int dbWorkId = idQuery.value(0).toInt();

    QSqlQuery delAtt(guard.db);
    delAtt.prepare(QString::fromLatin1(kDeleteAttachmentsByWorkIdSql));
    delAtt.bindValue(QStringLiteral(":work_id"), dbWorkId);
    delAtt.exec();

    for (const AttachedFile &att : item.getAttachments()) {
        QSqlQuery insAtt(guard.db);
        insAtt.prepare(QString::fromLatin1(kInsertAttachmentSql));
        insAtt.bindValue(QStringLiteral(":work_id"), dbWorkId);
        insAtt.bindValue(QStringLiteral(":file_name"), QString::fromStdString(att.fileName));
        insAtt.bindValue(QStringLiteral(":file_path"), QString::fromStdString(att.filePath));
        insAtt.bindValue(QStringLiteral(":size_bytes"), static_cast<long long>(att.sizeBytes));
        insAtt.exec();
    }

    return true;
}

bool WorkStorage::deleteWork(const std::string &authorLogin, const std::string &title, int year) {
    if (!init()) {
        return false;
    }

    WorkDbGuard guard(resolveDbPath(m_dbPath));
    if (!guard.isOpen) {
        return false;
    }

    QSqlQuery q(guard.db);
    if (!q.prepare(QString::fromLatin1(kDeleteWorkSql))) {
        return false;
    }
    q.bindValue(QStringLiteral(":author_login"), QString::fromStdString(authorLogin));
    q.bindValue(QStringLiteral(":title"), QString::fromStdString(title));
    q.bindValue(QStringLiteral(":year"), year);

    if (!q.exec()) {
        qWarning() << "WorkStorage: deleteWork failed:" << q.lastError().text();
        return false;
    }
    return true;
}

int WorkStorage::loadWorks(Publisher &publisher) {
    // Гарантируем, что зарегистрированные в БД авторы уже загружены до чтения их работ
    UserStorage userStorage(m_dbPath);
    userStorage.loadUsers(publisher);

    if (!init()) {
        return 0;
    }

    WorkDbGuard guard(resolveDbPath(m_dbPath));
    if (!guard.isOpen) {
        return 0;
    }

    QSqlQuery q(guard.db);
    if (!q.exec(QString::fromLatin1(kSelectWorksSql))) {
        qWarning() << "WorkStorage: select failed:" << q.lastError().text();
        return 0;
    }

    int loadedCount = 0;
    while (q.next()) {
        const int dbWorkId = q.value(0).toInt();
        const std::string authorLogin = q.value(1).toString().toStdString();
        const std::string workType = q.value(2).toString().toStdString();
        const std::string title = q.value(3).toString().toStdString();
        const std::string field = q.value(4).toString().toStdString();
        const int year = q.value(5).toInt();
        const int pageCount = q.value(6).toInt();
        const int volumes = q.value(7).toInt();
        const double customPrice = q.value(8).toDouble();

        Author *author = findAuthorByLogin(publisher, authorLogin);
        if (author == nullptr) {
            qWarning() << "WorkStorage: author not found for login:" << QString::fromStdString(authorLogin);
            continue;
        }

        const auto &existingWorks = author->getWorks();
        const bool duplicate = std::any_of(existingWorks.begin(), existingWorks.end(), [&](const Item *it) {
            return it != nullptr && it->getTitle() == title && it->getYear() == year;
        });
        if (duplicate) {
            continue;
        }

        Item *created = nullptr;
        try {
            if (workType == "Book") {
                created = new Book(title, field, pageCount, year, author, &publisher);
            } else {
                created = new Article(title, field, pageCount, year, author, volumes);
            }

            IdGenerator::generate(created);
            if (customPrice >= 0.0) {
                created->setCustomPrice(customPrice);
            }

            publisher.publish(created);
            author->addWork(created);

            QSqlQuery attQuery(guard.db);
            attQuery.prepare(QString::fromLatin1(kSelectAttachmentsSql));
            attQuery.bindValue(QStringLiteral(":work_id"), dbWorkId);
            if (attQuery.exec()) {
                while (attQuery.next()) {
                    const QString fileName = attQuery.value(0).toString();
                    const QString filePath = attQuery.value(1).toString();
                    const long long sizeBytes = attQuery.value(2).toLongLong();
                    if (QFile::exists(filePath)) {
                        publisher.attachItemFile(
                            created->getId(),
                            fileName.toStdString(),
                            filePath.toStdString(),
                            sizeBytes
                        );
                    }
                }
            }

            ++loadedCount;
        } catch (const PublishingSystemException &ex) {
            delete created;
            qWarning() << "WorkStorage: skip work" << QString::fromStdString(title) << ":" << ex.what();
        }
    }

    return loadedCount;
}
