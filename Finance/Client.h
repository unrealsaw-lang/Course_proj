#pragma once

#include <string>
#include <vector>
#include "Collection.h"
#include "Person.h"

class Order;
class Item;

class Client : public Person {
public:
    Client(const std::string &name,
           const std::string &firstName,
           const std::string &lastName,
           const std::string &email,
           const std::string &phone,
           const std::string &address,
           double balance);
    ~Client() override = default;

    const std::string &getAddress() const { return address; }
    double getBalance() const { return balance; }
    const std::vector<Order *> &getOrders() const { return orders.items(); }
    const std::vector<Item *> &getItems() const { return items.items(); }

    Order *findOrderById(int orderId) const;
    Item *findItemById(int itemId) const;

    void setAddress(const std::string &newAddress) { address = newAddress; }
    void setBalance(double value);

    void deposit(double amount);
    void withdraw(double amount);

    void addOrder(Order *orderPtr);
    void cancelOrder(Order *orderPtr);

    void addItem(Item *itemPtr);
    void removeItem(Item *itemPtr);

private:
    Collection<Order *> orders;
    Collection<Item *> items;

    double balance;
    std::string address;
};
