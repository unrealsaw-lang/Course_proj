#pragma once

#include <memory>
#include <string>
#include "AuthorizationInfo.h"

class Person {
public:
    Person(const std::string &n,
           const std::string &fName,
           const std::string &lName,
           const std::string &em,
           const std::string &phone);
    virtual ~Person();

    int getId() const { return id; }
    const std::string &getName() const { return name; }
    const std::string &getFirstName() const { return firstName; }
    const std::string &getLastName() const { return lastName; }
    const std::string &getEmail() const { return email; }
    const std::string &getPhoneNumber() const { return phoneNumber; }
    std::string getFullName() const;

    void setId(int newId);
    void setName(const std::string &newName);
    void setFirstName(const std::string &newFirstName);
    void setLastName(const std::string &newLastName);
    void setEmail(const std::string &newEmail);
    void setPhoneNumber(const std::string &newPhoneNumber);

    AuthorizationInfo *getAuth() const { return authorization.get(); }
    void setAuth(const std::string &login, const std::string &password);
    bool checkLogin(const std::string &login, const std::string &password) const;

private:
    int id;
    std::string name;
    std::string firstName;
    std::string lastName;
    std::unique_ptr<AuthorizationInfo> authorization;
    std::string email;
    std::string phoneNumber;
};