#include "Admin.h"

#include "InvalidDataException.h"
#include "Order.h"


static constexpr int kMinValidId = 0;


Admin::Admin(const std::string &n, const std::string &fName, const std::string &lName, const std::string &em, const std::string &ph, AdminRole role)
    : Person(n, fName, lName, em, ph) , m_adminRole(role), orders() {}

Order *Admin::findOrderById(int orderId) const {
    return orders.findById(orderId);
}

void Admin::addOrder(Order *orderPtr) {
    if (orderPtr == nullptr) { throw InvalidDataException("указатель на объект не найден"); }
    if (!orders.add(orderPtr)) { return; }
    if (orderPtr->getId() > kMinValidId) { orders.reindex(); }
}

void Admin::removeOrder(Order *orderPtr) {
    if (orderPtr == nullptr) { throw InvalidDataException("указатель на объект не найден"); }
    orders.remove(orderPtr);
}
