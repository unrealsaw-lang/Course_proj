#pragma once

#include <string>
#include "Admin.h"
#include "Publisher.h"

struct StoredUser {
    Publisher::AccountRole role = Publisher::AccountRole::Client;
    Admin::AdminRole adminRole = Admin::AdminRole::Regular;
    std::string login;
    std::string password;
    std::string displayName;
    std::string firstName;
    std::string lastName;
    std::string address;
    int balance = 0;
};

class UserStorage {
public:
    explicit UserStorage(std::string dbPath = "publishing_system.sqlite");

    bool init();
    bool saveUser(const StoredUser &user);
    bool removeUserByLogin(const std::string &login);
    int loadUsers(Publisher &publisher);

private:
    std::string m_dbPath;
};