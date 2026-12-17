#include "UserStorage.h"

#include <algorithm>
#include <format>
#include <memory>
#include <ranges>
#include <string_view>
#include <utility>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>

#include "Author.h"
#include "Client.h"
#include "FileManager.h"
#include "IdGenerator.h"
#include "InvalidDataException.h"

namespace {

void logStorageError(std::string_view tag, std::string_view message) {
    FileManager::logInfo(std::string(tag), std::format("[ERROR] {}", message));
}

QString roleToString(Publisher::AccountRole role) noexcept {
    switch (role) {
    case Publisher::AccountRole::Author:
        return QStringLiteral("Author");
    case Publisher::AccountRole::Admin:
        return QStringLiteral("Admin");
    case Publisher::AccountRole::Client:
    default:
        return QStringLiteral("Client");
    }
}

Publisher::AccountRole roleFromString(std::string_view s) noexcept {
    if (s == "Author") {
        return Publisher::AccountRole::Author;
    }
    if (s == "Admin") {
        return Publisher::AccountRole::Admin;
    }
    return Publisher::AccountRole::Client;
}

QString adminRoleToString(Admin::AdminRole role) noexcept {
    return (role == Admin::AdminRole::Chief) ? QStringLiteral("Chief") : QStringLiteral("Regular");
}

Admin::AdminRole adminRoleFromString(std::string_view s) noexcept {
    return (s == "Chief") ? Admin::AdminRole::Chief : Admin::AdminRole::Regular;
}

QJsonObject userToJson(const StoredUser &u) {
    QJsonObject obj;
    obj[QStringLiteral("role")] = roleToString(u.role);
    obj[QStringLiteral("adminRole")] = adminRoleToString(u.adminRole);
    obj[QStringLiteral("login")] = QString::fromStdString(u.login);
    obj[QStringLiteral("password")] = QString::fromStdString(u.password);
    obj[QStringLiteral("displayName")] = QString::fromStdString(u.displayName);
    obj[QStringLiteral("firstName")] = QString::fromStdString(u.firstName);
    obj[QStringLiteral("lastName")] = QString::fromStdString(u.lastName);
    obj[QStringLiteral("address")] = QString::fromStdString(u.address);
    obj[QStringLiteral("balance")] = u.balance;
    return obj;
}

StoredUser userFromJson(const QJsonObject &obj) {
    StoredUser u;
    u.role = roleFromString(obj.value(QStringLiteral("role")).toString().toStdString());
    u.adminRole = adminRoleFromString(obj.value(QStringLiteral("adminRole")).toString().toStdString());
    u.login = obj.value(QStringLiteral("login")).toString().trimmed().toStdString();
    u.password = obj.value(QStringLiteral("password")).toString().toStdString();
    u.displayName = obj.value(QStringLiteral("displayName")).toString().trimmed().toStdString();
    u.firstName = obj.value(QStringLiteral("firstName")).toString().trimmed().toStdString();
    u.lastName = obj.value(QStringLiteral("lastName")).toString().trimmed().toStdString();
    u.address = obj.value(QStringLiteral("address")).toString().trimmed().toStdString();
    u.balance = obj.value(QStringLiteral("balance")).toDouble(0.0);
    return u;
}

} // namespace

std::string UserStorage::getUsersFilePath() {
    const QString dirPath = FileManager::getDataDirPath();
    QDir dir(dirPath);
    if (!dir.exists()) {
        (void)dir.mkpath(QStringLiteral("."));
    }
    return dir.filePath(QStringLiteral("users.json")).toStdString();
}

std::vector<StoredUser> UserStorage::loadAllUsers() {
    std::vector<StoredUser> result;
    const QString path = QString::fromStdString(getUsersFilePath());
    QFile file(path);
    if (!file.exists()) {
        return result;
    }
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        logStorageError("USER_STORAGE", std::format("Не удалось открыть файл пользователей: {}", path.toStdString()));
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
            "USER_STORAGE",
            std::format("Ошибка парсинга users.json: {}", parseError.errorString().toStdString()));
        return result;
    }

    const QJsonArray arr = doc.array();
    result.reserve(static_cast<std::size_t>(arr.size()));
    for (const QJsonValue &val : arr) {
        if (!val.isObject()) {
            continue;
        }
        StoredUser u = userFromJson(val.toObject());
        if (!u.login.empty() && !u.password.empty()) {
            result.push_back(std::move(u));
        }
    }
    return result;
}

bool UserStorage::saveUser(const StoredUser &user) {
    if (user.login.empty() || user.password.empty()) {
        return false;
    }

    std::vector<StoredUser> list = loadAllUsers();
    const auto it = std::ranges::find_if(list, [&user](const StoredUser &existing) {
        return existing.login == user.login;
    });

    if (it != list.end()) {
        *it = user;
    } else {
        list.push_back(user);
    }

    QJsonArray arr;
    for (const StoredUser &item : list) {
        arr.append(userToJson(item));
    }

    QSaveFile saveFile(QString::fromStdString(getUsersFilePath()));
    if (!saveFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        logStorageError("USER_STORAGE", "Не удалось открыть users.json для записи");
        return false;
    }
    saveFile.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
    if (!saveFile.commit()) {
        logStorageError("USER_STORAGE", "Не удалось сохранить users.json");
        return false;
    }

    FileManager::logInfo("USER_STORAGE", std::format("Сохранена учётная запись: {}", user.login));
    return true;
}

bool UserStorage::removeUser(std::string_view login) {
    if (login.empty()) {
        return false;
    }

    std::vector<StoredUser> list = loadAllUsers();
    const auto oldSize = list.size();
    std::erase_if(list, [login](const StoredUser &u) { return u.login == login; });

    if (list.size() == oldSize) {
        return false;
    }

    QJsonArray arr;
    for (const StoredUser &item : list) {
        arr.append(userToJson(item));
    }

    QSaveFile saveFile(QString::fromStdString(getUsersFilePath()));
    if (!saveFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }
    saveFile.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
    return saveFile.commit();
}

void UserStorage::loadUsers(Publisher &publisher) {
    const std::vector<StoredUser> users = loadAllUsers();
    for (const StoredUser &u : users) {
        if (u.login.empty() || u.password.empty() || publisher.isLoginTaken(u.login)) {
            continue;
        }
        const std::string display = u.displayName.empty() ? u.login : u.displayName;

        try {
            if (u.role == Publisher::AccountRole::Author) {
                auto authorPtr = std::make_unique<Author>(display, u.firstName, u.lastName, "", "", "");
                IdGenerator::generate(authorPtr.get());
                authorPtr->setAuth(u.login, u.password);
                publisher.registerAuthor(authorPtr.release());
            } else if (u.role == Publisher::AccountRole::Admin) {
                auto adminPtr = std::make_unique<Admin>(display, u.firstName, u.lastName, "", "", u.adminRole);
                IdGenerator::generate(adminPtr.get());
                adminPtr->setAuth(u.login, u.password);
                publisher.registerAdmin(adminPtr.release());
            } else {
                auto clientPtr = std::make_unique<Client>(
                    display, u.firstName, u.lastName, "", "", u.address, std::max(0.0, u.balance));
                IdGenerator::generate(clientPtr.get());
                clientPtr->setAuth(u.login, u.password);
                publisher.registerClient(clientPtr.release());
            }
        } catch (const InvalidDataException &ex) {
            logStorageError(
                "USER_STORAGE",
                std::format("Пропущен пользователь «{}»: {}", u.login, ex.what()));
        }
    }
}

void UserStorage::syncFromPublisher(const Publisher &publisher) {
    std::vector<StoredUser> list;
    const auto appendPeople = [&list](const auto &peopleGroup, Publisher::AccountRole role) {
        for (const auto *personPtr : peopleGroup) {
            if (personPtr == nullptr || personPtr->getAuth() == nullptr) {
                continue;
            }
            StoredUser u;
            u.role = role;
            u.login = personPtr->getAuth()->getLogin();
            u.password = personPtr->getAuth()->getPassword();
            u.displayName = personPtr->getName();
            u.firstName = personPtr->getFirstName();
            u.lastName = personPtr->getLastName();
            if (const auto *client = dynamic_cast<const Client *>(personPtr)) {
                u.address = client->getAddress();
                u.balance = client->getBalance();
            } else if (const auto *admin = dynamic_cast<const Admin *>(personPtr)) {
                u.adminRole = admin->getAdminRole();
            }
            list.push_back(std::move(u));
        }
    };

    appendPeople(publisher.getClients(), Publisher::AccountRole::Client);
    appendPeople(publisher.getAuthors(), Publisher::AccountRole::Author);
    appendPeople(publisher.getAdmins(), Publisher::AccountRole::Admin);

    QJsonArray arr;
    for (const StoredUser &item : list) {
        arr.append(userToJson(item));
    }

    QSaveFile saveFile(QString::fromStdString(getUsersFilePath()));
    if (saveFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        saveFile.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
        (void)saveFile.commit();
    }
}
