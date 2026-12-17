#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_map>

class Admin;
class Author;
class Client;
class Person;

enum class AccountRole {
    Client = 0,
    Author = 1,
    Admin = 2
};

struct TransparentStringHash {
    using is_transparent = void;

    static std::size_t hash(std::string_view sv) noexcept {
        return std::hash<std::string_view>{}(sv);
    }

    std::size_t operator()(std::string_view sv) const noexcept {
        return hash(sv);
    }

    std::size_t operator()(const std::string &str) const noexcept {
        return hash(str);
    }
};

struct RegisterUserRequest {
    AccountRole role = AccountRole::Client;
    std::string login;
    std::string password;
    std::string name;
    std::string firstName;
    std::string lastName;
    std::string address;
};

struct CreateAdminRequest {
    const Admin *actor = nullptr;
    std::string login;
    std::string password;
    std::string name;
    std::string firstName;
    std::string lastName;
};

class AuthService {
public:
    AuthService() = default;

    static std::size_t hashCredentials(std::string_view login, std::string_view password) noexcept;

    void indexPerson(Person *personPtr);
    void unindexPerson(const Person *personPtr) noexcept;
    void syncPerson(Person *personPtr);

    bool isLoginTaken(std::string_view login) const noexcept;
    Person *findPersonByCredentials(std::string_view login, std::string_view password) const noexcept;
    Person *login(std::string_view login, std::string_view password) const;

private:
    std::unordered_map<std::string, std::size_t, TransparentStringHash, std::equal_to<>> m_hashByLogin;
    std::unordered_map<std::size_t, Person *> m_personByCredHash;
};
