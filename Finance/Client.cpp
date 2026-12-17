#include "Client.h"

#include "Order.h"
#include "Item.h"
#include "InvalidDataException.h"
#include "NotFoundException.h"
#include "OrderException.h"

namespace {

constexpr int kMinValidId = 0;

} // namespace

Client::Client(const std::string &n,
               const std::string &fName,
               const std::string &lName,
               const std::string &em,
               const std::string &ph,
               const std::string &addr,
               double b)
    : Person(n, fName, lName, em, ph)
    , orders()
    , items()
    , balance(0)
    , address(addr) {
    setBalance(b);
}

Order *Client::findOrderById(int orderId) const {
    return orders.findById(orderId);
}

Item *Client::findItemById(int itemId) const {
    return items.findById(itemId);
}

void Client::setBalance(double value) {
    if (value < 0) {
        throw InvalidDataException("balance cannot be negative");
    }
    balance = value;
}

void Client::deposit(double amount) {
    if (amount <= 0) {
        throw InvalidDataException("deposit amount must be positive");
    }
    balance += amount;
}

void Client::withdraw(double amount) {
    if (amount <= 0) {
        throw InvalidDataException("withdraw amount must be positive");
    }
    if (amount > balance) {
        throw OrderException("insufficient balance");
    }
    balance -= amount;
}

void Client::addOrder(Order *orderPtr) {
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

void Client::cancelOrder(Order *orderPtr) {
    if (orderPtr == nullptr) {
        throw InvalidDataException("order pointer is null");
    }
    if (!orders.contains(orderPtr)) {
        throw NotFoundException("order not found in client orders");
    }
    const int refund = orderPtr->getPayment();
    orderPtr->setStatus(OrderStatus::Cancelled);
    orders.remove(orderPtr);
    if (refund > 0) {
        deposit(refund);
    }
}

void Client::addItem(Item *itemPtr) {
    if (itemPtr == nullptr) {
        throw InvalidDataException("item pointer is null");
    }
    if (!items.add(itemPtr)) {
        return;
    }
    if (itemPtr->getId() > kMinValidId) {
        items.reindex();
    }
}

void Client::removeItem(Item *itemPtr) {
    if (itemPtr == nullptr) {
        throw InvalidDataException("item pointer is null");
    }
    items.remove(itemPtr);
}
