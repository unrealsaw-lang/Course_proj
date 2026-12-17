#pragma once

#include <string>
#include <vector>
#include "Collection.h"
#include "Person.h"

class Order;

class Admin : public Person {
public:
    enum class AdminRole {
        Regular = 0,
        Chief = 1
    };

    Admin(const std::string &name,
          const std::string &firstName,
          const std::string &lastName,
          const std::string &email,
          const std::string &phone,
          AdminRole role = AdminRole::Regular);
    ~Admin() override = default;

    AdminRole getAdminRole() const { return m_adminRole; }
    bool isChief() const { return m_adminRole == AdminRole::Chief; }
    void setAdminRole(AdminRole role) { m_adminRole = role; }

    const std::vector<Order *> &getOrders() const { return orders.items(); }
    int getOrdersCount() const { return static_cast<int>(orders.size()); }
    Order *findOrderById(int orderId) const;

    void addOrder(Order *orderPtr);
    void removeOrder(Order *orderPtr);

private:
    AdminRole m_adminRole = AdminRole::Regular;
    Collection<Order *> orders;
};