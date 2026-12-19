#include "UserStorage.h"

#include <algorithm>
#include <format>
#include <memory>
#include <ranges>
#include <string_view>
#include <utility>
#include <vector>

#include <QJsonObject>

#include "Attachment.h"
#include "Author.h"
#include "Client.h"
#include "FileManager.h"
#include "IdGenerator.h"
#include "InvalidDataException.h"

namespace {

    constexpr std::string_view kTag = "USER_STORAGE";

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
        if (s == "Author") { return Publisher::AccountRole::Author; }
        return (s == "Admin") ? Publisher::AccountRole::Admin : Publisher::AccountRole::Client;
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

    bool writeUsersList(const std::vector<StoredUser> &list, bool logErrors) {
        return Storage::writeJsonArray(
            UserStorage::getUsersFilePath(),
            list,
            userToJson,
            kTag,
            "Не удалось открыть users.json для записи",
            "Не удалось сохранить users.json",
            logErrors);
    }

    void appendPeopleGroup(std::vector<StoredUser> &list, const auto &peopleGroup, Publisher::AccountRole role) {
        for (const auto *personPtr : peopleGroup) {
            if (personPtr == nullptr || personPtr->getAuth() == nullptr) { continue; }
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
            }
            else if (const auto *admin = dynamic_cast<const Admin *>(personPtr)) { u.adminRole = admin->getAdminRole(); }
            list.push_back(std::move(u));
        }
    }

}

std::string UserStorage::getUsersFilePath() {
    return Storage::resolveDataFilePath("users.json");
}

std::vector<StoredUser> UserStorage::loadAllUsers() {
    return Storage::loadJsonArray<StoredUser>(
        getUsersFilePath(),
        kTag,
        "Не удалось открыть файл пользователей:",
        "Ошибка парсинга users.json:",
        userFromJson,
        [](const StoredUser &u) { return !u.login.empty() && !u.password.empty(); });
}

bool UserStorage::saveUser(const StoredUser &user) {
    if (user.login.empty() || user.password.empty()) { return false; }

    std::vector<StoredUser> list = loadAllUsers();
    Storage::upsertByKey(
        list,
        user,
        [&user](const StoredUser &existing) { return existing.login == user.login; },
        [](const StoredUser &, const StoredUser &incoming) { return incoming; });

    if (!writeUsersList(list, true)) { return false; }
    FileManager::logInfo(std::string(kTag), std::format("Сохранена учётная запись: {}", user.login));
    return true;
}

bool UserStorage::removeUser(std::string_view login) {
    if (login.empty()) { return false; }
    std::vector<StoredUser> list = loadAllUsers();
    const auto oldSize = list.size();
    std::erase_if(list, [login](const StoredUser &u) { return u.login == login; });
    return (list.size() != oldSize) && writeUsersList(list, true);
}

void UserStorage::loadUsers(Publisher &publisher) {
    for (const StoredUser &u : loadAllUsers()) {
        if (publisher.isLoginTaken(u.login)) { continue; }
        const std::string display = u.displayName.empty() ? u.login : u.displayName;
        try {
            if (u.role == Publisher::AccountRole::Author) {
                auto authorPtr = std::make_unique<Author>(display, u.firstName, u.lastName, "", "", "");
                IdGenerator::generate(authorPtr.get());
                authorPtr->setAuth(u.login, u.password);
                publisher.registerAuthor(authorPtr.release());
            }
            else if (u.role == Publisher::AccountRole::Admin) {
                auto adminPtr = std::make_unique<Admin>(display, u.firstName, u.lastName, "", "", u.adminRole);
                IdGenerator::generate(adminPtr.get());
                adminPtr->setAuth(u.login, u.password);
                publisher.registerAdmin(adminPtr.release());
            }
            else {
                auto clientPtr = std::make_unique<Client>(
                    display, u.firstName, u.lastName, "", "", u.address, std::max(0.0, u.balance));
                IdGenerator::generate(clientPtr.get());
                clientPtr->setAuth(u.login, u.password);
                publisher.registerClient(clientPtr.release());
            }
        } catch (const InvalidDataException &ex) { Storage::logStorageError(kTag, std::format("Пропущен пользователь «{}»: {}", u.login, ex.what())); }
    }
}

void UserStorage::syncFromPublisher(const Publisher &publisher) {
    std::vector<StoredUser> list;
    appendPeopleGroup(list, publisher.getClients(), Publisher::AccountRole::Client);
    appendPeopleGroup(list, publisher.getAuthors(), Publisher::AccountRole::Author);
    appendPeopleGroup(list, publisher.getAdmins(), Publisher::AccountRole::Admin);
    if (!writeUsersList(list, true)) { Storage::logStorageError(kTag, "Синхронизация users.json завершилась с ошибкой"); }
}
