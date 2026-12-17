#include "Admin.h"

#include "InvalidDataException.h"
#include "Order.h"

namespace {

constexpr int kMinValidId = 0;

} // namespace

Admin::Admin(const std::string &n,
             const std::string &fName,
             const std::string &lName,
             const std::string &em,
             const std::string &ph,
             AdminRole role)
    : Person(n, fName, lName, em, ph)
    , m_adminRole(role)
    , orders() {}

Order *Admin::findOrderById(int orderId) const {
    return orders.findById(orderId);
}

void Admin::addOrder(Order *orderPtr) {
    if (orderPtr == nullptr) {
        throw InvalidDataException("order pointer is null");
    }
    if (!orders.add(orderPtr)) {
        return;
    }
    if (orderPtr->getId() > kMinValidId) {
        orders.reindex();
    }
}

void Admin::removeOrder(Order *orderPtr) {
    if (orderPtr == nullptr) {
        throw InvalidDataException("order pointer is null");
    }
    orders.remove(orderPtr);
}