#include "UserStorage.h"

#include <utility>

#include <QDebug>
#include <QDir>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QString>
#include <QVariant>

#include "Client.h"
#include "IdGenerator.h"
#include "PublishingSystemException.h"

namespace {

const QString kConnectionName = QStringLiteral("user_storage_conn");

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

constexpr const char *kCreateTableSql = R"SQL(
CREATE TABLE IF NOT EXISTS users (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    role INTEGER NOT NULL,
    admin_role INTEGER NOT NULL DEFAULT 0,
    login TEXT NOT NULL UNIQUE,
    password TEXT NOT NULL,
    display_name TEXT NOT NULL,
    first_name TEXT NOT NULL,
    last_name TEXT NOT NULL,
    address TEXT NOT NULL,
    balance INTEGER NOT NULL DEFAULT 0
)
)SQL";

constexpr const char *kSaveUserSql = R"SQL(
INSERT INTO users (
    role, admin_role, login, password, display_name, first_name, last_name, address, balance
) VALUES (:role, :admin_role, :login, :password, :display_name, :first_name, :last_name, :address, :balance)
ON CONFLICT(login) DO UPDATE SET
    role = excluded.role,
    admin_role = excluded.admin_role,
    password = excluded.password,
    display_name = excluded.display_name,
    first_name = excluded.first_name,
    last_name = excluded.last_name,
    address = excluded.address,
    balance = excluded.balance
)SQL";

constexpr const char *kDeleteUserSql = R"SQL(
DELETE FROM users WHERE login = :login
)SQL";

constexpr const char *kSelectUsersSql = R"SQL(
SELECT role, admin_role, login, password, display_name, first_name, last_name, address, balance
FROM users
ORDER BY id ASC
)SQL";

struct DatabaseGuard {
    explicit DatabaseGuard(const QString &dbPath) {
        if (!QSqlDatabase::isDriverAvailable(QStringLiteral("QSQLITE"))) {
            qWarning() << "UserStorage: QSQLITE driver is NOT available!";
            return;
        }
        if (QSqlDatabase::contains(kConnectionName)) {
            db = QSqlDatabase::database(kConnectionName);
        } else {
            db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), kConnectionName);
        }
        db.setDatabaseName(dbPath);
        isOpen = db.open();
        if (!isOpen) {
            qWarning() << "UserStorage: failed to open DB" << dbPath << ":" << db.lastError().text();
        }
    }

    ~DatabaseGuard() {
        if (db.isOpen()) {
            db.close();
        }
    }

    QSqlDatabase db;
    bool isOpen = false;
};

} // namespace

UserStorage::UserStorage(std::string dbPath)
    : m_dbPath(std::move(dbPath)) {}

bool UserStorage::init() {
    DatabaseGuard guard(resolveDbPath(m_dbPath));
    if (!guard.isOpen) {
        return false;
    }

    QSqlQuery query(guard.db);
    if (!query.exec(QString::fromLatin1(kCreateTableSql))) {
        qWarning() << "UserStorage: init failed:" << query.lastError().text();
        return false;
    }

    // Безопасная миграция для существующей БД без колонки admin_role
    query.exec(QStringLiteral("ALTER TABLE users ADD COLUMN admin_role INTEGER NOT NULL DEFAULT 0"));
    return true;
}

bool UserStorage::saveUser(const StoredUser &user) {
    if (!init()) {
        return false;
    }

    DatabaseGuard guard(resolveDbPath(m_dbPath));
    if (!guard.isOpen) {
        return false;
    }

    QSqlQuery query(guard.db);
    if (!query.prepare(QString::fromLatin1(kSaveUserSql))) {
        qWarning() << "UserStorage: prepare save failed:" << query.lastError().text();
        return false;
    }

    query.bindValue(QStringLiteral(":role"), static_cast<int>(user.role));
    query.bindValue(QStringLiteral(":admin_role"), static_cast<int>(user.adminRole));
    query.bindValue(QStringLiteral(":login"), QString::fromStdString(user.login));
    query.bindValue(QStringLiteral(":password"), QString::fromStdString(user.password));
    query.bindValue(QStringLiteral(":display_name"), QString::fromStdString(user.displayName));
    query.bindValue(QStringLiteral(":first_name"), QString::fromStdString(user.firstName));
    query.bindValue(QStringLiteral(":last_name"), QString::fromStdString(user.lastName));
    query.bindValue(QStringLiteral(":address"), QString::fromStdString(user.address));
    query.bindValue(QStringLiteral(":balance"), user.balance);

    if (!query.exec()) {
        qWarning() << "UserStorage: exec save failed:" << query.lastError().text();
        return false;
    }
    return true;
}

bool UserStorage::removeUserByLogin(const std::string &login) {
    if (login.empty() || !init()) {
        return false;
    }

    DatabaseGuard guard(resolveDbPath(m_dbPath));
    if (!guard.isOpen) {
        return false;
    }

    QSqlQuery query(guard.db);
    if (!query.prepare(QString::fromLatin1(kDeleteUserSql))) {
        return false;
    }
    query.bindValue(QStringLiteral(":login"), QString::fromStdString(login));
    return query.exec();
}

int UserStorage::loadUsers(Publisher &publisher) {
    if (!init()) {
        return 0;
    }

    DatabaseGuard guard(resolveDbPath(m_dbPath));
    if (!guard.isOpen) {
        return 0;
    }

    QSqlQuery query(guard.db);
    if (!query.exec(QString::fromLatin1(kSelectUsersSql))) {
        qWarning() << "UserStorage: select failed:" << query.lastError().text();
        return 0;
    }

    int loadedCount = 0;
    while (query.next()) {
        StoredUser user;
        user.role = static_cast<Publisher::AccountRole>(query.value(0).toInt());
        user.adminRole = static_cast<Admin::AdminRole>(query.value(1).toInt());
        user.login = query.value(2).toString().toStdString();
        user.password = query.value(3).toString().toStdString();
        user.displayName = query.value(4).toString().toStdString();
        user.firstName = query.value(5).toString().toStdString();
        user.lastName = query.value(6).toString().toStdString();
        user.address = query.value(7).toString().toStdString();
        user.balance = query.value(8).toInt();

        if (user.login.empty() || user.password.empty()) {
            continue;
        }

        if (publisher.isLoginTaken(user.login)) {
            continue;
        }

        try {
            if (user.role == Publisher::AccountRole::Admin) {
                auto *adminPtr = new Admin(
                    user.displayName,
                    user.firstName,
                    user.lastName,
                    "",
                    "",
                    user.adminRole
                );
                IdGenerator::generate(adminPtr);
                adminPtr->setAuth(user.login, user.password);
                publisher.registerAdmin(adminPtr);
            } else {
                Person *created = publisher.registerUserAccount(
                    user.role,
                    user.login,
                    user.password,
                    user.displayName,
                    user.firstName,
                    user.lastName,
                    user.address
                );
                if (auto *client = dynamic_cast<Client *>(created)) {
                    if (user.balance > 0) {
                        client->deposit(user.balance);
                    }
                }
            }
            ++loadedCount;
        } catch (const PublishingSystemException &ex) {
            qWarning() << "UserStorage: skip user" << QString::fromStdString(user.login) << ":" << ex.what();
        }
    }

    return loadedCount;
}