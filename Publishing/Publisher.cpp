#include "Publisher.h"

#include <algorithm>
#include <format>
#include <memory>
#include <ranges>
#include <utility>

#include "AuthException.h"
#include "AuthorizationInfo.h"
#include "FileManager.h"
#include "IdGenerator.h"
#include "InvalidDataException.h"
#include "NotFoundException.h"

namespace {
constexpr double kInitialAccountBalance = 0.0;
} // namespace

Publisher::Publisher(std::string pubName, std::string pubAddress, std::string pubCountry)
    : m_name(std::move(pubName))
    , m_address(std::move(pubAddress))
    , m_country(std::move(pubCountry))
    , m_catalogService(m_catalog)
    , m_attachmentService(m_catalog, m_orders)
    , m_orderService(m_orders, m_admins, m_catalogService, m_attachmentService) {}

void Publisher::indexPerson(Person *personPtr) {
    if (personPtr == nullptr) {
        return;
    }
    if (personPtr->getId() > 0) {
        m_personById[personPtr->getId()] = personPtr;
    }
    m_authService.indexPerson(personPtr);
}

void Publisher::unindexPerson(const Person *personPtr) noexcept {
    if (personPtr == nullptr) {
        return;
    }
    m_personById.erase(personPtr->getId());
    m_authService.unindexPerson(personPtr);
}

void Publisher::syncAuthIndex(Person *personPtr) {
    if (personPtr == nullptr) {
        return;
    }
    unindexPerson(personPtr);
    indexPerson(personPtr);
}

bool Publisher::isLoginTaken(std::string_view userLogin) const noexcept {
    if (userLogin.empty()) {
        return false;
    }
    if (m_authService.isLoginTaken(userLogin)) {
        return true;
    }
    const auto all = getPeople();
    return std::ranges::any_of(all, [userLogin](const Person *personPtr) {
        return personPtr != nullptr
               && personPtr->getAuth() != nullptr
               && personPtr->getAuth()->getLogin() == userLogin;
    });
}

std::vector<Person *> Publisher::getPeople() const {
    std::vector<Person *> people;
    people.reserve(m_clients.size() + m_authors.size() + m_admins.size());

    const auto appendGroup = [&people](const auto &group) {
        for (Person *personPtr : group) {
            people.push_back(personPtr);
        }
    };

    appendGroup(m_clients);
    appendGroup(m_authors);
    appendGroup(m_admins);
    return people;
}

Item *Publisher::findItem(int itemId) const noexcept {
    return m_catalogService.findItem(itemId);
}

Person *Publisher::findPerson(int personId) const {
    if (const auto byMap = m_personById.find(personId);
        byMap != m_personById.end() && byMap->second != nullptr) {
        return byMap->second;
    }
    const std::vector<Person *> all = getPeople();
    const auto it = std::ranges::find_if(all, [personId](const Person *personPtr) {
        return personPtr != nullptr && personPtr->getId() == personId;
    });
    return (it != all.end()) ? *it : nullptr;
}

Person *Publisher::findPersonByLogin(std::string_view userLogin, std::string_view password) const {
    if (Person *byHash = m_authService.findPersonByCredentials(userLogin, password); byHash != nullptr) {
        return byHash;
    }
    const std::vector<Person *> all = getPeople();
    const auto it = std::ranges::find_if(all, [userLogin, password](const Person *personPtr) {
        return personPtr != nullptr
               && personPtr->getAuth() != nullptr
               && personPtr->getAuth()->getLogin() == userLogin
               && personPtr->getAuth()->getPassword() == password;
    });
    if (it == all.end()) {
        return nullptr;
    }
    AuthorizationInfo *auth = (*it)->getAuth();
    return (auth != nullptr && auth->getPerson() != nullptr) ? auth->getPerson() : *it;
}

Order *Publisher::findOrder(int orderId) const noexcept {
    return m_orderService.findOrder(orderId);
}

Person *Publisher::login(std::string_view userLogin, std::string_view password) const {
    if (userLogin.empty() || password.empty()) {
        throw AuthException("логин и пароль не должны быть пустыми");
    }
    if (Person *found = findPersonByLogin(userLogin, password); found != nullptr) {
        FileManager::logInfo("AUTH", std::format("Вход в систему: логин={}, ID={}", userLogin, found->getId()));
        return found;
    }
    throw AuthException("неверный логин или пароль");
}

Person *Publisher::registerUserAccount(const RegisterUserRequest &req) {
    if (req.role == AccountRole::Admin) {
        throw AuthException("самостоятельная регистрация администратора запрещена");
    }
    if (req.login.empty() || req.password.empty()) {
        throw InvalidDataException("логин и пароль не должны быть пустыми");
    }
    if (req.name.empty()) {
        throw InvalidDataException("имя пользователя не должно быть пустым");
    }
    if (isLoginTaken(req.login)) {
        throw AuthException("пользователь с таким логином уже существует");
    }

    if (req.role == AccountRole::Author) {
        auto authorPtr = std::make_unique<Author>(req.name, req.firstName, req.lastName, "", "", "");
        IdGenerator::generate(authorPtr.get());
        authorPtr->setAuth(req.login, req.password);
        Author *rawAuthor = authorPtr.get();
        registerAuthor(authorPtr.release());
        FileManager::logInfo("USERS", std::format("Зарегистрирован автор: логин={}, ID={}", req.login, rawAuthor->getId()));
        return rawAuthor;
    }

    auto clientPtr = std::make_unique<Client>(
        req.name, req.firstName, req.lastName, "", "", req.address, kInitialAccountBalance);
    IdGenerator::generate(clientPtr.get());
    clientPtr->setAuth(req.login, req.password);
    Client *rawClient = clientPtr.get();
    registerClient(clientPtr.release());
    FileManager::logInfo("USERS", std::format("Зарегистрирован клиент: логин={}, ID={}", req.login, rawClient->getId()));
    return rawClient;
}

Admin *Publisher::createAdminAccount(const CreateAdminRequest &req, Admin::AdminRole adminRole) {
    if (req.actor == nullptr || !req.actor->isChief()) {
        throw AuthException("назначать администраторов может только главный администратор");
    }
    if (req.login.empty() || req.password.empty()) {
        throw InvalidDataException("логин и пароль не должны быть пустыми");
    }
    if (req.name.empty()) {
        throw InvalidDataException("имя администратора не должно быть пустым");
    }
    if (isLoginTaken(req.login)) {
        throw AuthException("пользователь с таким логином уже существует");
    }

    auto adminPtr = std::make_unique<Admin>(req.name, req.firstName, req.lastName, "", "", adminRole);
    IdGenerator::generate(adminPtr.get());
    adminPtr->setAuth(req.login, req.password);
    Admin *rawAdmin = adminPtr.get();
    registerAdmin(adminPtr.release());
    FileManager::logInfo("USERS", std::format("Создан администратор: логин={}, ID={}", req.login, rawAdmin->getId()));
    return rawAdmin;
}

void Publisher::removeAdminAccount(const Admin *actor, int targetAdminId) {
    if (actor == nullptr || !actor->isChief()) {
        throw AuthException("удалять администраторов может только главный администратор");
    }
    if (actor->getId() == targetAdminId) {
        throw AuthException("главный администратор не может удалить собственную учётную запись");
    }
    auto *targetAdmin = dynamic_cast<Admin *>(findPerson(targetAdminId));
    if (targetAdmin == nullptr) {
        throw NotFoundException(std::format("администратор с id {} не найден", targetAdminId));
    }
    if (targetAdmin->isChief()) {
        throw AuthException("нельзя удалить главного администратора");
    }
    removePerson(targetAdminId);
}

void Publisher::registerClient(Client *clientPtr) {
    if (clientPtr == nullptr) {
        throw InvalidDataException("указатель на клиента пуст");
    }
    m_clients += clientPtr;
    if (clientPtr->getId() > 0) {
        m_clients.reindex();
    }
    indexPerson(clientPtr);
}

void Publisher::registerAuthor(Author *authorPtr) {
    if (authorPtr == nullptr) {
        throw InvalidDataException("указатель на автора пуст");
    }
    m_authors += authorPtr;
    if (authorPtr->getId() > 0) {
        m_authors.reindex();
    }
    indexPerson(authorPtr);
}

void Publisher::registerAdmin(Admin *adminPtr) {
    if (adminPtr == nullptr) {
        throw InvalidDataException("указатель на администратора пуст");
    }
    m_admins += adminPtr;
    if (adminPtr->getId() > 0) {
        m_admins.reindex();
    }
    indexPerson(adminPtr);
}

void Publisher::removePerson(int personId) {
    Person *target = findPerson(personId);
    if (target == nullptr) {
        throw NotFoundException(std::format("пользователь с id {} не найден", personId));
    }
    if (const auto *adminTarget = dynamic_cast<const Admin *>(target);
        adminTarget != nullptr && adminTarget->isChief()) {
        throw AuthException("нельзя удалить главного администратора");
    }

    const std::string fullName = target->getFullName();
    bool removed = false;
    if (auto *c = dynamic_cast<Client *>(target)) {
        removed = m_clients.remove(c);
    } else if (auto *au = dynamic_cast<Author *>(target)) {
        removed = m_authors.remove(au);
    } else if (auto *ad = dynamic_cast<Admin *>(target)) {
        removed = m_admins.remove(ad);
    }

    if (!removed) {
        throw NotFoundException(std::format("пользователь с id {} не найден", personId));
    }
    unindexPerson(target);
    FileManager::logInfo("USERS", std::format("Удалена учётная запись ID={} ({})", personId, fullName));
}

void Publisher::removeItem(Item *itemPtr) {
    m_catalogService.removeItem(itemPtr);
}

void Publisher::removeItemById(int itemId) {
    m_catalogService.removeItemById(itemId);
}

void Publisher::setItemPrice(int itemId, double newPrice) {
    m_catalogService.setItemPrice(itemId, newPrice);
}

void Publisher::publish(Item *itemPtr) {
    m_catalogService.publish(itemPtr, m_name);
}

Magazine *Publisher::createAndPublishMagazine(const MagazineSpec &spec) {
    return m_catalogService.createMagazine(spec, *this);
}

double Publisher::calculateCustomOrderPrice(const CustomOrderSpec &spec) {
    return m_catalogService.calculateCustomPrice(spec, *this);
}

Order *Publisher::createCustomClientOrder(const CustomOrderRequest &req) {
    return m_orderService.createCustomOrder(req, *this);
}

Order *Publisher::createCatalogClientOrder(const CatalogOrderRequest &req) {
    return m_orderService.createCatalogOrder(req, *this);
}

Order *Publisher::createClientOrder(Client *clientPtr, int itemId, Date deadline, Date orderDate) {
    return m_orderService.createCatalogOrder(
        CatalogOrderRequest{clientPtr, itemId, 1, OrderSchedule{deadline, orderDate}}, *this);
}

void Publisher::addOrder(Order *orderPtr) {
    m_orderService.addOrder(orderPtr);
}

void Publisher::completeOrder(int orderId, Admin *adminPtr) {
    m_orderService.completeOrder(orderId, adminPtr, this);
}

void Publisher::cancelOrder(int orderId, Admin *adminPtr) {
    m_orderService.cancelOrder(orderId, adminPtr, this);
}

void Publisher::attachOrderFile(const AttachmentRequest &req) {
    m_attachmentService.attachToOrder(req);
}

void Publisher::removeOrderFile(int orderId, std::size_t index) {
    m_attachmentService.removeFromOrder(orderId, index);
}

void Publisher::attachItemFile(const AttachmentRequest &req) {
    m_attachmentService.attachToItem(req);
}

void Publisher::removeItemFile(int itemId, std::size_t index) {
    m_attachmentService.removeFromItem(itemId, index);
}
