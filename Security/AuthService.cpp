#include "AuthService.h"

#include <format>

#include "AuthException.h"
#include "AuthorizationInfo.h"
#include "FileManager.h"
#include "Person.h"

namespace {
constexpr char kFieldSep = '\x{1F}';
constexpr std::size_t kGoldenRatio = 0x9e3779b9ULL;
constexpr int kLeftShift = 6;
constexpr int kRightShift = 2;
} // namespace

std::size_t AuthService::hashCredentials(std::string_view login, std::string_view password) noexcept {
    const std::size_t hLogin = TransparentStringHash::hash(login);
    const std::size_t hPass = TransparentStringHash::hash(password);
    return hLogin ^ (hPass + kGoldenRatio + (hLogin << kLeftShift) + (hLogin >> kRightShift) + static_cast<std::size_t>(kFieldSep));
}

void AuthService::indexPerson(Person *personPtr) {
    if (personPtr == nullptr || personPtr->getAuth() == nullptr) {
        return;
    }
    const std::string &userLogin = personPtr->getAuth()->getLogin();
    const std::string &userPass = personPtr->getAuth()->getPassword();
    if (userLogin.empty()) {
        return;
    }
    const std::size_t credHash = hashCredentials(userLogin, userPass);
    m_hashByLogin[userLogin] = credHash;
    m_personByCredHash[credHash] = personPtr;
}

void AuthService::unindexPerson(const Person *personPtr) noexcept {
    if (personPtr == nullptr) {
        return;
    }
    for (auto it = m_personByCredHash.begin(); it != m_personByCredHash.end();) {
        if (it->second == personPtr) {
            it = m_personByCredHash.erase(it);
        } else {
            ++it;
        }
    }
    if (personPtr->getAuth() != nullptr) {
        m_hashByLogin.erase(personPtr->getAuth()->getLogin());
    }
}

void AuthService::syncPerson(Person *personPtr) {
    if (personPtr == nullptr) {
        return;
    }
    unindexPerson(personPtr);
    indexPerson(personPtr);
}

bool AuthService::isLoginTaken(std::string_view login) const noexcept {
    if (login.empty()) {
        return false;
    }
    return m_hashByLogin.contains(login);
}

Person *AuthService::findPersonByCredentials(std::string_view login, std::string_view password) const noexcept {
    if (login.empty() || password.empty()) {
        return nullptr;
    }
    const std::size_t targetHash = hashCredentials(login, password);
    const auto it = m_personByCredHash.find(targetHash);
    if (it == m_personByCredHash.end() || it->second == nullptr) {
        return nullptr;
    }
    Person *candidate = it->second;
    if (candidate->getAuth() != nullptr
        && candidate->getAuth()->checkDocuments(std::string(login), std::string(password))) {
        return (candidate->getAuth()->getPerson() != nullptr) ? candidate->getAuth()->getPerson() : candidate;
    }
    return nullptr;
}

Person *AuthService::login(std::string_view login, std::string_view password) const {
    if (login.empty() || password.empty()) {
        throw AuthException("логин и пароль не должны быть пустыми");
    }
    Person *found = findPersonByCredentials(login, password);
    if (found == nullptr) {
        throw AuthException("неверный логин или пароль");
    }
    FileManager::logInfo("AUTH", std::format("Вход в систему: логин={}, ID={}", login, found->getId()));
    return found;
}
