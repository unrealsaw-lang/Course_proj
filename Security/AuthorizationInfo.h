#pragma once

#include <string>

class Person;

class AuthorizationInfo {
public:
    AuthorizationInfo(Person *personPtr, const std::string &newLogin, const std::string &newPassword);
    ~AuthorizationInfo() = default;

    const std::string &getLogin() const { return login; }
    const std::string &getPassword() const { return password; }
    Person *getPerson() const { return person; }

    void setLogin(const std::string &newLogin) { login = newLogin; }
    void setPassword(const std::string &newPassword) { password = newPassword; }

    bool checkDocuments(const std::string &inputLogin, const std::string &inputPassword) const;

private:
    Person *person;
    std::string login;
    std::string password;
};