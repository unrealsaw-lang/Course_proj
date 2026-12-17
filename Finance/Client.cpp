#include "Client.h"

#include <cmath>

#include "InvalidDataException.h"
#include "Item.h"
#include "NotFoundException.h"
#include "Order.h"
#include "OrderException.h"

namespace {

constexpr int kMinValidId = 0;
constexpr double kCentsScale = 100.0;
constexpr double kEpsilon = 1e-9;

double roundToCents(double value) noexcept {
    return std::round(value * kCentsScale) / kCentsScale;
}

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
    , balance(0.0)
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
    if (!std::isfinite(value) || value < 0.0) {
        throw InvalidDataException("balance cannot be negative");
    }
    balance = roundToCents(value);
}

void Client::deposit(double amount) {
    if (!std::isfinite(amount) || amount <= 0.0) {
        throw InvalidDataException("deposit amount must be positive");
    }
    balance = roundToCents(balance + amount);
}

void Client::withdraw(double amount) {
    if (!std::isfinite(amount) || amount <= 0.0) {
        throw InvalidDataException("withdraw amount must be positive");
    }
    const double roundedAmount = roundToCents(amount);
    if (roundedAmount > balance + kEpsilon) {
        throw OrderException("insufficient balance");
    }
    const double updated = roundToCents(balance - roundedAmount);
    balance = (updated < 0.0) ? 0.0 : updated;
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
    const double refund = roundToCents(orderPtr->getPayment());
    orderPtr->setStatus(OrderStatus::Cancelled);
    orders.remove(orderPtr);
    if (refund > 0.0) {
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
