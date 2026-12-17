#include "Publisher.h"

#include <algorithm>
#include <cmath>
#include <functional>

#include "Article.h"
#include "AuthException.h"
#include "AuthorizationInfo.h"
#include "Book.h"
#include "CustomItem.h"
#include "FileManager.h"
#include "IdGenerator.h"
#include "InvalidDataException.h"
#include "NotFoundException.h"
#include "OrderException.h"

namespace {

constexpr char kHashDelimiter = '\x1F';
constexpr int kInitialAccountBalance = 0;
constexpr double kGlossyCoverSurcharge = 150.0;
constexpr double kHardBindingSurcharge = 200.0;

template <typename Container, typename Predicate>
auto findByPred(const Container &vec, Predicate pred) {
    return std::find_if(vec.begin(), vec.end(), pred);
}

double roundToCents(double value) {
    return std::round(value * 100.0) / 100.0;
}

std::string buildOrderNote(const Publisher::CustomOrderSpec &spec) {
    std::string note = spec.comment;
    auto appendPart = [&note](const std::string &part) {
        if (part.empty()) {
            return;
        }
        if (!note.empty()) {
            note += ", ";
        }
        note += part;
    };

    appendPart("Формат: " + Item::pageFormatToString(spec.pageFormat));
    if (spec.kind == Publisher::CustomItemKind::Book || spec.kind == Publisher::CustomItemKind::Custom) {
        appendPart(std::string("Переплёт: ") + (spec.hardBinding ? "Твёрдый переплёт" : "Мягкий переплёт"));
    }
    if (spec.glossyCover) {
        appendPart("Глянцевая обложка");
    }
    if (spec.twoSided) {
        appendPart("Двусторонняя печать");
    }
    if (spec.colorPrint) {
        appendPart("Цветная печать");
    }
    return note;
}

Item *buildOrderItem(const Publisher::CustomOrderSpec &spec, Publisher *publisherPtr, const std::string &note) {
    const int countVal = std::max(1, spec.count);
    const std::string resolvedField = spec.field.empty()
        ? (spec.kind == Publisher::CustomItemKind::Magazine ? std::string("Периодика") : std::string("Общее"))
        : spec.field;

    switch (spec.kind) {
    case Publisher::CustomItemKind::Book:
        return new Book(spec.title, resolvedField, std::max(49, countVal), spec.year, nullptr, publisherPtr, spec.pageFormat);
    case Publisher::CustomItemKind::Article:
        return new Article(spec.title, resolvedField, 1, spec.year, nullptr, countVal, spec.pageFormat);
    case Publisher::CustomItemKind::Magazine:
        return new Magazine(spec.title, resolvedField, countVal, spec.year, 1, publisherPtr, spec.pageFormat);
    case Publisher::CustomItemKind::Custom:
    default:
        return new CustomItem(spec.title, resolvedField, countVal, spec.year,
                              spec.colorPrint, spec.twoSided, note, spec.pageFormat);
    }
}

} // namespace

Publisher::Publisher(const std::string &pubName,
                     const std::string &pubAddress,
                     const std::string &pubCountry)
    : id(0)
    , name(pubName)
    , address(pubAddress)
    , country(pubCountry)
    , catalog()
    , clients()
    , authors()
    , admins()
    , orders()
    , personById()
    , authHashByLogin()
    , personByAuthHash() {}

std::size_t Publisher::makeAuthHash(const std::string &userLogin, const std::string &password) {
    const std::string payload = userLogin + kHashDelimiter + password;
    return std::hash<std::string>{}(payload);
}

void Publisher::indexPerson(Person *personPtr) {
    if (personPtr == nullptr) {
        return;
    }
    if (personPtr->getId() > 0) {
        personById[personPtr->getId()] = personPtr;
    }
    if (personPtr->getAuth() != nullptr) {
        const std::string &userLogin = personPtr->getAuth()->getLogin();
        const std::string &password = personPtr->getAuth()->getPassword();
        if (!userLogin.empty()) {
            const std::size_t h = makeAuthHash(userLogin, password);
            authHashByLogin[userLogin] = h;
            personByAuthHash[h] = personPtr;
        }
    }
}

void Publisher::unindexPerson(const Person *personPtr) {
    if (personPtr == nullptr) {
        return;
    }
    personById.erase(personPtr->getId());

    for (auto it = personByAuthHash.begin(); it != personByAuthHash.end();) {
        if (it->second == personPtr) {
            it = personByAuthHash.erase(it);
        } else {
            ++it;
        }
    }

    if (personPtr->getAuth() != nullptr) {
        authHashByLogin.erase(personPtr->getAuth()->getLogin());
    }
}

void Publisher::syncAuthIndex(Person *personPtr) {
    if (personPtr == nullptr) {
        return;
    }
    unindexPerson(personPtr);
    indexPerson(personPtr);
}

bool Publisher::isLoginTaken(const std::string &userLogin) const {
    if (userLogin.empty()) {
        return false;
    }
    if (authHashByLogin.find(userLogin) != authHashByLogin.end()) {
        return true;
    }
    const auto all = getPeople();
    return std::any_of(all.begin(), all.end(), [&userLogin](const Person *personPtr) {
        return personPtr != nullptr
               && personPtr->getAuth() != nullptr
               && personPtr->getAuth()->getLogin() == userLogin;
    });
}

std::vector<Person *> Publisher::getPeople() const {
    std::vector<Person *> people;
    people.reserve(clients.size() + authors.size() + admins.size());

    auto appendAll = [&people](const auto &group) {
        std::for_each(group.begin(), group.end(), [&people](Person *personPtr) {
            people.push_back(personPtr);
        });
    };

    appendAll(clients);
    appendAll(authors);
    appendAll(admins);
    return people;
}

Item *Publisher::findItem(int itemId) const {
    return catalog.findById(itemId);
}

Person *Publisher::findPerson(int personId) const {
    const auto byMap = personById.find(personId);
    if (byMap != personById.end() && byMap->second != nullptr) {
        return byMap->second;
    }
    const std::vector<Person *> all = getPeople();
    const auto it = findByPred(all, [personId](const Person *personPtr) {
        return personPtr != nullptr && personPtr->getId() == personId;
    });
    if (it == all.end()) {
        return nullptr;
    }
    return *it;
}

Person *Publisher::findPersonByLogin(const std::string &userLogin,
                                     const std::string &password) const {
    if (userLogin.empty() || password.empty()) {
        return nullptr;
    }

    const std::size_t targetHash = makeAuthHash(userLogin, password);
    const auto byHash = personByAuthHash.find(targetHash);
    if (byHash != personByAuthHash.end() && byHash->second != nullptr) {
        Person *candidate = byHash->second;
        if (candidate->getAuth() != nullptr
            && candidate->getAuth()->checkDocuments(userLogin, password)) {
            if (candidate->getAuth()->getPerson() != nullptr) {
                return candidate->getAuth()->getPerson();
            }
            return candidate;
        }
    }

    const std::vector<Person *> all = getPeople();
    const auto it = findByPred(all, [&userLogin, &password](const Person *personPtr) {
        if (personPtr == nullptr || personPtr->getAuth() == nullptr) {
            return false;
        }
        return personPtr->getAuth()->checkDocuments(userLogin, password);
    });
    if (it == all.end()) {
        return nullptr;
    }
    AuthorizationInfo *auth = (*it)->getAuth();
    if (auth != nullptr && auth->getPerson() != nullptr) {
        return auth->getPerson();
    }
    return *it;
}

Order *Publisher::findOrder(int orderId) const {
    return orders.findById(orderId);
}

Person *Publisher::login(const std::string &userLogin, const std::string &password) const {
    if (userLogin.empty() || password.empty()) {
        throw AuthException("логин и пароль не должны быть пустыми");
    }
    Person *found = findPersonByLogin(userLogin, password);
    if (found == nullptr) {
        throw AuthException("неверный логин или пароль");
    }
    FileManager::logInfo("AUTH", "Вход в систему: логин=" + userLogin + ", ID=" + std::to_string(found->getId()));
    return found;
}

Person *Publisher::registerUserAccount(AccountRole role,
                                       const std::string &userLogin,
                                       const std::string &password,
                                       const std::string &name,
                                       const std::string &firstName,
                                       const std::string &lastName,
                                       const std::string &userAddress) {
    if (role == AccountRole::Admin) {
        throw AuthException("самостоятельная регистрация администратора запрещена");
    }
    if (userLogin.empty() || password.empty()) {
        throw InvalidDataException("логин и пароль не должны быть пустыми");
    }
    if (name.empty()) {
        throw InvalidDataException("имя пользователя не должно быть пустым");
    }
    if (isLoginTaken(userLogin)) {
        throw AuthException("пользователь с таким логином уже существует");
    }

    if (role == AccountRole::Author) {
        auto *authorPtr = new Author(name, firstName, lastName, "", "", "");
        IdGenerator::generate(authorPtr);
        authorPtr->setAuth(userLogin, password);
        registerAuthor(authorPtr);
        FileManager::logInfo("USERS", "Зарегистрирован автор: логин=" + userLogin + ", ID=" + std::to_string(authorPtr->getId()));
        return authorPtr;
    }

    auto *clientPtr = new Client(name, firstName, lastName, "", "", userAddress, kInitialAccountBalance);
    IdGenerator::generate(clientPtr);
    clientPtr->setAuth(userLogin, password);
    registerClient(clientPtr);
    FileManager::logInfo("USERS", "Зарегистрирован клиент: логин=" + userLogin + ", ID=" + std::to_string(clientPtr->getId()));
    return clientPtr;
}

Admin *Publisher::createAdminAccount(const Admin *actor,
                                     const std::string &userLogin,
                                     const std::string &password,
                                     const std::string &name,
                                     const std::string &firstName,
                                     const std::string &lastName,
                                     Admin::AdminRole adminRole) {
    if (actor == nullptr || !actor->isChief()) {
        throw AuthException("назначать администраторов может только главный администратор");
    }
    if (userLogin.empty() || password.empty()) {
        throw InvalidDataException("логин и пароль не должны быть пустыми");
    }
    if (name.empty()) {
        throw InvalidDataException("имя администратора не должно быть пустым");
    }
    if (isLoginTaken(userLogin)) {
        throw AuthException("пользователь с таким логином уже существует");
    }

    auto *adminPtr = new Admin(name, firstName, lastName, "", "", adminRole);
    IdGenerator::generate(adminPtr);
    adminPtr->setAuth(userLogin, password);
    registerAdmin(adminPtr);
    FileManager::logInfo("USERS", "Создан администратор: логин=" + userLogin + ", ID=" + std::to_string(adminPtr->getId()));
    return adminPtr;
}

Magazine *Publisher::createAndPublishMagazine(const std::string &title,
                                              const std::string &field,
                                              int pageCount,
                                              int year,
                                              int issue,
                                              double customPrice) {
    if (title.empty()) {
        throw InvalidDataException("название журнала не должно быть пустым");
    }
    if (pageCount <= 0) {
        throw InvalidDataException("количество страниц должно быть положительным");
    }
    if (issue <= 0) {
        throw InvalidDataException("номер выпуска должен быть положительным");
    }
    if (year <= 0) {
        throw InvalidDataException("год издания должен быть положительным");
    }

    const std::string resolvedField = field.empty() ? std::string("Периодика") : field;
    auto *mag = new Magazine(title, resolvedField, pageCount, year, issue, this);
    IdGenerator::generate(mag);
    if (customPrice >= 0.0) {
        mag->setCustomPrice(customPrice);
    }
    publish(mag);
    FileManager::logInfo("CATALOG", "Создан и опубликован журнал ID=" + std::to_string(mag->getId())
                                        + " «" + title + "» (выпуск №" + std::to_string(issue) + ")");
    return mag;
}

void Publisher::removeAdminAccount(const Admin *actor, int targetAdminId) {
    if (actor == nullptr || !actor->isChief()) {
        throw AuthException("удалять администраторов может только главный администратор");
    }
    if (actor->getId() == targetAdminId) {
        throw AuthException("главный администратор не может удалить собственную учётную запись");
    }
    Person *target = findPerson(targetAdminId);
    auto *targetAdmin = dynamic_cast<Admin *>(target);
    if (targetAdmin == nullptr) {
        throw NotFoundException("администратор с id " + std::to_string(targetAdminId) + " не найден");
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
    clients.add(clientPtr);
    if (clientPtr->getId() > 0) {
        clients.reindex();
    }
    indexPerson(clientPtr);
}

void Publisher::registerAuthor(Author *authorPtr) {
    if (authorPtr == nullptr) {
        throw InvalidDataException("указатель на автора пуст");
    }
    authors.add(authorPtr);
    if (authorPtr->getId() > 0) {
        authors.reindex();
    }
    indexPerson(authorPtr);
}

void Publisher::registerAdmin(Admin *adminPtr) {
    if (adminPtr == nullptr) {
        throw InvalidDataException("указатель на администратора пуст");
    }
    admins.add(adminPtr);
    if (adminPtr->getId() > 0) {
        admins.reindex();
    }
    indexPerson(adminPtr);
}

void Publisher::removePerson(int personId) {
    Person *target = findPerson(personId);
    if (target == nullptr) {
        throw NotFoundException("пользователь с id " + std::to_string(personId) + " не найден");
    }

    if (const auto *adminTarget = dynamic_cast<const Admin *>(target)) {
        if (adminTarget->isChief()) {
            throw AuthException("нельзя удалить главного администратора");
        }
    }

    const std::string fullName = target->getFullName();
    bool removed = false;
    if (auto *c = dynamic_cast<Client *>(target)) {
        removed = clients.remove(c);
    } else if (auto *au = dynamic_cast<Author *>(target)) {
        removed = authors.remove(au);
    } else if (auto *ad = dynamic_cast<Admin *>(target)) {
        removed = admins.remove(ad);
    }

    if (!removed) {
        throw NotFoundException("пользователь с id " + std::to_string(personId) + " не найден");
    }
    unindexPerson(target);
    FileManager::logInfo("USERS", "Удалена учётная запись ID=" + std::to_string(personId) + " (" + fullName + ")");
}

void Publisher::publish(Item *itemPtr) {
    if (itemPtr == nullptr) {
        throw InvalidDataException("указатель на издание пуст");
    }
    catalog.add(itemPtr);
    if (itemPtr->getId() > 0) {
        catalog.reindex();
    }
    FileManager::logInfo("CATALOG", "Опубликовано издание ID=" + std::to_string(itemPtr->getId()) + ": " + itemPtr->getTitle());
}

void Publisher::removeItem(Item *itemPtr) {
    if (itemPtr == nullptr) {
        throw InvalidDataException("указатель на издание пуст");
    }
    const int itemId = itemPtr->getId();
    const std::string title = itemPtr->getTitle();
    if (!catalog.remove(itemPtr)) {
        throw NotFoundException("издание не найдено в каталоге");
    }
    FileManager::logInfo("CATALOG", "Удалено издание ID=" + std::to_string(itemId) + ": " + title);
}

void Publisher::removeItemById(int itemId) {
    Item *existing = findItem(itemId);
    const std::string title = (existing != nullptr) ? existing->getTitle() : "";
    if (!catalog.removeById(itemId)) {
        throw NotFoundException("издание с id " + std::to_string(itemId) + " не найдено");
    }
    FileManager::logInfo("CATALOG", "Удалено издание ID=" + std::to_string(itemId) + (title.empty() ? "" : ": " + title));
}

void Publisher::setItemPrice(int itemId, double newPrice) {
    if (newPrice < 0.0) {
        throw InvalidDataException("стоимость не может быть отрицательной");
    }
    Item *found = findItem(itemId);
    if (found == nullptr) {
        throw NotFoundException("издание с id " + std::to_string(itemId) + " не найдено");
    }
    found->setCustomPrice(newPrice);
    FileManager::logInfo("CATALOG", "Изменена цена издания ID=" + std::to_string(itemId) + " -> " + std::to_string(newPrice));
}

double Publisher::calculateCustomOrderPrice(const CustomOrderSpec &spec) const {
    const int qty = std::max(1, spec.quantity);
    const std::string note = buildOrderNote(spec);
    Item *tempItem = buildOrderItem(spec, const_cast<Publisher *>(this), note);

    double unitPrice = tempItem->calculatePrice();
    delete tempItem;

    if (spec.glossyCover) {
        unitPrice += kGlossyCoverSurcharge;
    }
    if (spec.hardBinding
        && (spec.kind == CustomItemKind::Book || spec.kind == CustomItemKind::Custom)) {
        unitPrice += kHardBindingSurcharge;
    }

    return roundToCents(unitPrice * static_cast<double>(qty));
}

Order *Publisher::createCustomClientOrder(Client *clientPtr,
                                          const CustomOrderSpec &spec,
                                          const std::vector<OrderAttachmentInput> &files) {
    if (clientPtr == nullptr) {
        throw InvalidDataException("указатель на клиента пуст");
    }
    if (spec.title.empty()) {
        throw InvalidDataException("название издания не должно быть пустым");
    }

    const double totalExact = calculateCustomOrderPrice(spec);
    const int chargeAmount = static_cast<int>(std::llround(totalExact));

    if (clientPtr->getBalance() < chargeAmount) {
        throw InvalidDataException("недостаточно средств на балансе клиента");
    }

    const std::string note = buildOrderNote(spec);
    Item *orderItem = buildOrderItem(spec, this, note);
    orderItem->setCustomPrice(roundToCents(totalExact / static_cast<double>(std::max(1, spec.quantity))));
    IdGenerator::generate(orderItem);

    clientPtr->withdraw(chargeAmount);
    try {
        Person *receiver = admins.empty() ? nullptr : admins.items().front();
        auto *ord = new Order(spec.deadline, orderItem, clientPtr, receiver, spec.orderDate);
        IdGenerator::generate(ord);
        ord->setPayment(chargeAmount);
        ord->setStatus(OrderStatus::Paid);

        clientPtr->addOrder(ord);
        addOrder(ord);

        for (const auto &att : files) {
            attachOrderFile(ord->getId(), att.fileName, att.filePath, att.sizeBytes);
        }

        FileManager::logInfo("ORDER", "Создан заказ ID=" + std::to_string(ord->getId())
                                          + " («" + spec.title + "», сумма: " + std::to_string(chargeAmount) + " BYN)");
        return ord;
    } catch (...) {
        clientPtr->deposit(chargeAmount);
        delete orderItem;
        throw;
    }
}

Order *Publisher::createCatalogClientOrder(Client *clientPtr,
                                           int itemId,
                                           int quantity,
                                           Date deadline,
                                           Date orderDate) {
    if (clientPtr == nullptr) {
        throw InvalidDataException("указатель на клиента пуст");
    }
    Item *foundItem = findItem(itemId);
    if (foundItem == nullptr) {
        throw NotFoundException("издание с id " + std::to_string(itemId) + " не найдено");
    }

    const int qty = std::max(1, quantity);
    const double totalExact = roundToCents(foundItem->calculatePrice() * static_cast<double>(qty));
    const int chargeAmount = static_cast<int>(std::llround(totalExact));

    if (clientPtr->getBalance() < chargeAmount) {
        throw InvalidDataException("недостаточно средств на балансе клиента");
    }

    clientPtr->withdraw(chargeAmount);
    try {
        Person *receiver = admins.empty() ? nullptr : admins.items().front();
        auto *newOrder = new Order(deadline, foundItem, clientPtr, receiver, orderDate);
        IdGenerator::generate(newOrder);
        newOrder->setPayment(chargeAmount);
        newOrder->setStatus(OrderStatus::Paid);

        clientPtr->addOrder(newOrder);
        addOrder(newOrder);

        FileManager::logInfo("ORDER", "Создан и оплачен заказ из каталога ID=" + std::to_string(newOrder->getId())
                                          + " (издание: " + foundItem->getTitle()
                                          + ", тираж: " + std::to_string(qty)
                                          + ", сумма: " + std::to_string(chargeAmount) + " BYN)");
        return newOrder;
    } catch (...) {
        clientPtr->deposit(chargeAmount);
        throw;
    }
}

Order *Publisher::createClientOrder(Client *clientPtr,
                                    int itemId,
                                    Date deadline,
                                    Date orderDate) {
    return createCatalogClientOrder(clientPtr, itemId, 1, deadline, orderDate);
}

void Publisher::addOrder(Order *orderPtr) {
    if (orderPtr == nullptr) {
        throw InvalidDataException("указатель на заказ пуст");
    }
    orders.add(orderPtr);
    if (orderPtr->getId() > 0) {
        orders.reindex();
    }
}

void Publisher::completeOrder(int orderId, Admin *adminPtr) {
    Order *orderPtr = findOrder(orderId);
    if (orderPtr == nullptr) {
        throw NotFoundException("заказ с id " + std::to_string(orderId) + " не найден");
    }
    orderPtr->complete(orderPtr->getItem());
    if (adminPtr != nullptr) {
        adminPtr->addOrder(orderPtr);
    }
    FileManager::logInfo("ORDER", "Выполнен заказ ID=" + std::to_string(orderId));
}

void Publisher::cancelOrder(int orderId, Admin *adminPtr) {
    Order *orderPtr = findOrder(orderId);
    if (orderPtr == nullptr) {
        throw NotFoundException("заказ с id " + std::to_string(orderId) + " не найден");
    }
    const OrderStatus prevStatus = orderPtr->getStatus();
    orderPtr->cancel();

    if (prevStatus == OrderStatus::Paid && orderPtr->getPayment() > 0) {
        if (auto *clientPayer = dynamic_cast<Client *>(orderPtr->getPayer())) {
            clientPayer->deposit(orderPtr->getPayment());
        }
    }

    if (adminPtr != nullptr) {
        adminPtr->addOrder(orderPtr);
    }
    FileManager::logInfo("ORDER", "Отменён заказ ID=" + std::to_string(orderId));
}

void Publisher::validateFileMeta(const std::string &fileName,
                                 const std::string &filePath,
                                 long long sizeBytes) {
    if (fileName.empty() || filePath.empty()) {
        throw InvalidDataException("имя и путь к файлу не должны быть пустыми");
    }
    if (sizeBytes <= 0 || sizeBytes > MAX_ATTACHMENT_BYTES) {
        throw InvalidDataException("размер файла должен быть от 1 байта до 10 МБ");
    }
}

void Publisher::attachOrderFile(int orderId,
                                const std::string &fileName,
                                const std::string &filePath,
                                long long sizeBytes) {
    Order *orderPtr = findOrder(orderId);
    if (orderPtr == nullptr) {
        throw NotFoundException("заказ с id " + std::to_string(orderId) + " не найден");
    }
    validateFileMeta(fileName, filePath, sizeBytes);
    if (static_cast<int>(orderPtr->getAttachments().size()) >= MAX_ATTACHMENTS) {
        throw OrderException("достигнут лимит прикреплённых файлов");
    }
    orderPtr->attachFile(AttachedFile{fileName, filePath, sizeBytes});
    FileManager::logInfo("FILES", "К заказу ID=" + std::to_string(orderId) + " прикреплён файл: " + fileName);
}

void Publisher::removeOrderFile(int orderId, std::size_t index) {
    Order *orderPtr = findOrder(orderId);
    if (orderPtr == nullptr) {
        throw NotFoundException("заказ с id " + std::to_string(orderId) + " не найден");
    }
    orderPtr->removeAttachment(index);
    FileManager::logInfo("FILES", "Из заказа ID=" + std::to_string(orderId) + " удалено вложение #" + std::to_string(index));
}

void Publisher::attachItemFile(int itemId,
                               const std::string &fileName,
                               const std::string &filePath,
                               long long sizeBytes) {
    Item *itemPtr = findItem(itemId);
    if (itemPtr == nullptr) {
        throw NotFoundException("издание с id " + std::to_string(itemId) + " не найдено");
    }
    validateFileMeta(fileName, filePath, sizeBytes);
    if (static_cast<int>(itemPtr->getAttachments().size()) >= MAX_ATTACHMENTS) {
        throw InvalidDataException("достигнут лимит прикреплённых файлов");
    }
    itemPtr->attachFile(AttachedFile{fileName, filePath, sizeBytes});
    FileManager::logInfo("FILES", "К изданию ID=" + std::to_string(itemId) + " прикреплён файл: " + fileName);
}

void Publisher::removeItemFile(int itemId, std::size_t index) {
    Item *itemPtr = findItem(itemId);
    if (itemPtr == nullptr) {
        throw NotFoundException("издание с id " + std::to_string(itemId) + " не найдено");
    }
    if (!itemPtr->removeAttachmentAt(index)) {
        throw NotFoundException("вложение не найдено");
    }
    FileManager::logInfo("FILES", "Из издания ID=" + std::to_string(itemId) + " удалено вложение #" + std::to_string(index));
}
