#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "Admin.h"
#include "Publisher.h"
#include "Storage.h"

struct StoredUser {
    Publisher::AccountRole role = Publisher::AccountRole::Client;
    Admin::AdminRole adminRole = Admin::AdminRole::Regular;
    std::string login;
    std::string password;
    std::string displayName;
    std::string firstName;
    std::string lastName;
    std::string address;
    double balance = 0.0;
};

class UserStorage : public Storage {
public:
    UserStorage() = default;

    static std::string getUsersFilePath();
    bool saveUser(const StoredUser &user);
    bool removeUser(std::string_view login);
    std::vector<StoredUser> loadAllUsers();
    void loadUsers(Publisher &publisher);
    void syncFromPublisher(const Publisher &publisher);
};
