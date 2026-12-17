#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "Admin.h"
#include "AttachmentService.h"
#include "AuthService.h"
#include "Author.h"
#include "CatalogService.h"
#include "Client.h"
#include "Collection.h"
#include "Item.h"
#include "Magazine.h"
#include "Order.h"
#include "OrderService.h"

class Publisher {
public:
    static constexpr int MAX_ATTACHMENTS = AttachmentService::MAX_ATTACHMENTS;
    static constexpr long long MAX_ATTACHMENT_BYTES = AttachmentService::MAX_ATTACHMENT_BYTES;

    using AccountRole = ::AccountRole;
    using CustomItemKind = CustomOrderSpec::Kind;

    struct ProfileInfo {
        std::string name;
        std::string firstName;
        std::string lastName;
        std::string address;
    };

    Publisher(std::string pubName, std::string pubAddress, std::string pubCountry);
    ~Publisher() = default;

    int getId() const noexcept { return m_id; }
    const std::string &getName() const noexcept { return m_name; }
    const std::string &getAddress() const noexcept { return m_address; }
    const std::string &getCountry() const noexcept { return m_country; }

    const std::vector<Item *> &getCatalog() const noexcept { return m_catalog.items(); }
    const std::vector<Client *> &getClients() const noexcept { return m_clients.items(); }
    const std::vector<Author *> &getAuthors() const noexcept { return m_authors.items(); }
    const std::vector<Admin *> &getAdmins() const noexcept { return m_admins.items(); }
    const std::vector<Order *> &getOrders() const noexcept { return m_orders.items(); }
    std::vector<Person *> getPeople() const;

    void setId(int newId) { m_id = newId; }
    void setName(std::string_view newName) { m_name = std::string(newName); }
    void setAddress(std::string_view newAddress) { m_address = std::string(newAddress); }
    void setCountry(std::string_view newCountry) { m_country = std::string(newCountry); }

    Item *findItem(int itemId) const noexcept;
    Person *findPerson(int personId) const;
    Person *findPersonByLogin(std::string_view userLogin, std::string_view password) const;
    Order *findOrder(int orderId) const noexcept;

    bool isLoginTaken(std::string_view userLogin) const noexcept;
    void syncAuthIndex(Person *personPtr);

    Person *login(std::string_view userLogin, std::string_view password) const;
    Person *registerUserAccount(const RegisterUserRequest &req);
    Admin *createAdminAccount(const CreateAdminRequest &req, Admin::AdminRole adminRole = Admin::AdminRole::Regular);
    void removeAdminAccount(const Admin *actor, int targetAdminId);

    void registerClient(Client *clientPtr);
    void registerAuthor(Author *authorPtr);
    void registerAdmin(Admin *adminPtr);
    void removePerson(int personId);

    void publish(Item *itemPtr);
    void removeItem(Item *itemPtr);
    void removeItemById(int itemId);
    void setItemPrice(int itemId, double newPrice);
    Magazine *createAndPublishMagazine(const MagazineSpec &spec);
    double calculateCustomOrderPrice(const CustomOrderSpec &spec);

    Order *createCustomClientOrder(const CustomOrderRequest &req);
    Order *createCatalogClientOrder(const CatalogOrderRequest &req);
    Order *createClientOrder(Client *clientPtr, int itemId, Date deadline, Date orderDate);
    void addOrder(Order *orderPtr);
    void completeOrder(int orderId, Admin *adminPtr);
    void cancelOrder(int orderId, Admin *adminPtr);

    void attachOrderFile(const AttachmentRequest &req);
    void removeOrderFile(int orderId, std::size_t index);
    void attachItemFile(const AttachmentRequest &req);
    void removeItemFile(int itemId, std::size_t index);

private:
    void indexPerson(Person *personPtr);
    void unindexPerson(const Person *personPtr) noexcept;

    int m_id = 0;
    std::string m_name;
    std::string m_address;
    std::string m_country;

    Collection<Item *> m_catalog;
    Collection<Client *> m_clients;
    Collection<Author *> m_authors;
    Collection<Admin *> m_admins;
    Collection<Order *> m_orders;

    std::unordered_map<int, Person *> m_personById;
    AuthService m_authService;
    CatalogService m_catalogService;
    AttachmentService m_attachmentService;
    OrderService m_orderService;
};
