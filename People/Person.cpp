#include "Person.h"
#include "InvalidDataException.h"

Person::Person(const std::string &n,
               const std::string &fName,
               const std::string &lName,
               const std::string &em,
               const std::string &phone)
    : id(0)
    , name(n)
    , firstName(fName)
    , lastName(lName)
    , authorization()
    , email(em)
    , phoneNumber(phone) {}

Person::~Person() = default;

std::string Person::getFullName() const {
    std::string full = name;
    if (!firstName.empty()) {
        if (!full.empty()) {
            full += " ";
        }
        full += firstName;
    }
    if (!lastName.empty()) {
        if (!full.empty()) {
            full += " ";
        }
        full += lastName;
    }
    return full;
}

void Person::setId(int newId) {
    if (newId < 0) {
        throw InvalidDataException("person id cannot be negative");
    }
    id = newId;
}

void Person::setName(const std::string &newName) {
    if (newName.empty()) {
        throw InvalidDataException("name cannot be empty");
    }
    name = newName;
}

void Person::setFirstName(const std::string &newFirstName) {
    firstName = newFirstName;
}

void Person::setLastName(const std::string &newLastName) {
    lastName = newLastName;
}

void Person::setEmail(const std::string &newEmail) {
    email = newEmail;
}

void Person::setPhoneNumber(const std::string &newPhoneNumber) {
    phoneNumber = newPhoneNumber;
}

void Person::setAuth(const std::string &login, const std::string &password) {
    if (login.empty() || password.empty()) {
        throw InvalidDataException("login and password must not be empty");
    }
    authorization = std::make_unique<AuthorizationInfo>(this, login, password);
}

bool Person::checkLogin(const std::string &login, const std::string &password) const {
    if (authorization == nullptr) {
        return false;
    }
    return authorization->getLogin() == login && authorization->getPassword() == password;
}
