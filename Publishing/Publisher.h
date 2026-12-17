#pragma once

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>
#include "Collection.h"
#include "Item.h"
#include "Client.h"
#include "Author.h"
#include "Admin.h"
#include "Order.h"
#include "Magazine.h"

class Publisher {
public:
    static constexpr int MAX_ATTACHMENTS = 5;
    static constexpr long long MAX_ATTACHMENT_BYTES = 10LL * 1024 * 1024;

    enum class AccountRole {
        Client = 0,
        Author = 1,
        Admin = 2
    };

    enum class CustomItemKind {
        Book = 0,
        Article = 1,
        Magazine = 2,
        Custom = 3
    };

    struct CustomOrderSpec {
        CustomItemKind kind = CustomItemKind::Book;
        std::string title;
        std::string field;
        std::string comment;
        int count = 1;
        int year = 2026;
        int quantity = 1;
        PageFormat pageFormat = PageFormat::A4;
        bool hardBinding = false;
        bool glossyCover = false;
        bool colorPrint = false;
        bool twoSided = false;
        Date deadline{};
        Date orderDate{};
    };

    struct OrderAttachmentInput {
        std::string fileName;
        std::string filePath;
        long long sizeBytes = 0;
    };

    Publisher(const std::string &name,
              const std::string &address,
              const std::string &country);
    ~Publisher() = default;

    int getId() const { return id; }
    const std::string &getName() const { return name; }
    const std::string &getAddress() const { return address; }
    const std::string &getCountry() const { return country; }
    const std::vector<Item *> &getCatalog() const { return catalog.items(); }
    const std::vector<Client *> &getClients() const { return clients.items(); }
    const std::vector<Author *> &getAuthors() const { return authors.items(); }
    const std::vector<Admin *> &getAdmins() const { return admins.items(); }
    const std::vector<Order *> &getOrders() const { return orders.items(); }

    std::vector<Person *> getPeople() const;

    void setId(int newId) { id = newId; }
    void setName(const std::string &newName) { name = newName; }
    void setAddress(const std::string &newAddress) { address = newAddress; }
    void setCountry(const std::string &newCountry) { country = newCountry; }

    Item *findItem(int itemId) const;
    Person *findPerson(int personId) const;
    Person *findPersonByLogin(const std::string &login, const std::string &password) const;
    Order *findOrder(int orderId) const;

    bool isLoginTaken(const std::string &userLogin) const;
    void syncAuthIndex(Person *personPtr);

    Person *login(const std::string &login, const std::string &password) const;
    Person *registerUserAccount(AccountRole role,
                                const std::string &userLogin,
                                const std::string &password,
                                const std::string &name,
                                const std::string &firstName = "",
                                const std::string &lastName = "",
                                const std::string &address = "");

    Admin *createAdminAccount(const Admin *actor,
                              const std::string &userLogin,
                              const std::string &password,
                              const std::string &name,
                              const std::string &firstName = "",
                              const std::string &lastName = "",
                              Admin::AdminRole adminRole = Admin::AdminRole::Regular);
    void removeAdminAccount(const Admin *actor, int targetAdminId);

    void registerClient(Client *clientPtr);
    void registerAuthor(Author *authorPtr);
    void registerAdmin(Admin *adminPtr);
    void removePerson(int personId);

    void publish(Item *itemPtr);
    void removeItem(Item *itemPtr);
    void removeItemById(int itemId);
    void setItemPrice(int itemId, double newPrice);

    Magazine *createAndPublishMagazine(const std::string &title,
                                       const std::string &field,
                                       int pageCount,
                                       int year,
                                       int issue,
                                       double customPrice = -1.0);

    double calculateCustomOrderPrice(const CustomOrderSpec &spec) const;

    Order *createCustomClientOrder(Client *clientPtr,
                                   const CustomOrderSpec &spec,
                                   const std::vector<OrderAttachmentInput> &files = {});

    Order *createCatalogClientOrder(Client *clientPtr,
                                    int itemId,
                                    int quantity,
                                    Date deadline,
                                    Date orderDate);

    Order *createClientOrder(Client *clientPtr, int itemId, Date deadline, Date orderDate);
    void addOrder(Order *orderPtr);
    void completeOrder(int orderId, Admin *adminPtr);
    void cancelOrder(int orderId, Admin *adminPtr);

    void attachOrderFile(int orderId,
                         const std::string &fileName,
                         const std::string &filePath,
                         long long sizeBytes);
    void removeOrderFile(int orderId, std::size_t index);

    void attachItemFile(int itemId,
                        const std::string &fileName,
                        const std::string &filePath,
                        long long sizeBytes);
    void removeItemFile(int itemId, std::size_t index);

private:
    static std::size_t makeAuthHash(const std::string &userLogin, const std::string &password);
    static void validateFileMeta(const std::string &fileName,
                                 const std::string &filePath,
                                 long long sizeBytes);

    void indexPerson(Person *personPtr);
    void unindexPerson(const Person *personPtr);

    int id;
    std::string name;
    std::string address;
    std::string country;

    Collection<Item *> catalog;
    Collection<Client *> clients;
    Collection<Author *> authors;
    Collection<Admin *> admins;
    Collection<Order *> orders;

    std::unordered_map<int, Person *> personById;
    std::unordered_map<std::string, std::size_t> authHashByLogin;
    std::unordered_map<std::size_t, Person *> personByAuthHash;
};
