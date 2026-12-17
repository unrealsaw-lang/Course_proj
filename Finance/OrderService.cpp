#include "OrderService.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <memory>
#include <string_view>

#include "OrderStorage.h"
#include "Article.h"
#include "Book.h"
#include "CustomItem.h"
#include "FileManager.h"
#include "IdGenerator.h"
#include "InvalidDataException.h"
#include "Magazine.h"
#include "NotFoundException.h"
#include "Publisher.h"

namespace {

constexpr double kCentsScale = 100.0;
constexpr double kEpsilon = 1e-9;
constexpr int kMinBookPages = 49;

double roundToCents(double value) noexcept {
    return std::round(value * kCentsScale) / kCentsScale;
}

void appendNotePart(std::string &note, std::string_view part) {
    if (part.empty()) {
        return;
    }
    if (!note.empty()) {
        note += ", ";
    }
    note += part;
}

std::string buildOrderNote(const CustomOrderSpec &spec) {
    using Kind = CustomOrderSpec::Kind;
    std::string note = spec.comment;

    appendNotePart(note, std::format("Формат: {}", Item::pageFormatToString(spec.pageFormat)));
    if (spec.kind == Kind::Book || spec.kind == Kind::Custom) {
        appendNotePart(note, spec.hardBinding ? "Переплет: твердый переплет" : "Переплет: мягкий переплет");
    }
    if (spec.glossyCover) {
        appendNotePart(note, "Глянцевая обложка");
    }
    if (spec.twoSided) {
        appendNotePart(note, "Двусторонняя печать");
    }
    if (spec.colorPrint) {
        appendNotePart(note, "Цветная печать");
    }
    return note;
}

std::unique_ptr<Item> buildOrderItem(const CustomOrderSpec &spec, Publisher &publisher, std::string_view note) {
    using Kind = CustomOrderSpec::Kind;
    const int countVal = std::max(1, spec.count);
    const std::string resolvedField = spec.field.empty()
                                          ? std::string(spec.kind == Kind::Magazine ? "Периодика" : "Общее")
                                          : spec.field;

    switch (spec.kind) {
    case Kind::Book:
        return std::make_unique<Book>(
            spec.title, resolvedField, std::max(kMinBookPages, countVal), spec.year, nullptr, &publisher, spec.pageFormat);
    case Kind::Article:
        return std::make_unique<Article>(
            spec.title, resolvedField, 1, spec.year, nullptr, countVal, spec.pageFormat);
    case Kind::Magazine:
        return std::make_unique<Magazine>(
            spec.title, resolvedField, countVal, spec.year, 1, &publisher, spec.pageFormat);
    case Kind::Custom:
    default:
        return std::make_unique<CustomItem>(
            spec.title, resolvedField, countVal, spec.year,
            spec.colorPrint, spec.twoSided, std::string(note), spec.pageFormat);
    }
}

void ensureSufficientBalance(const Client &client, double chargeAmount) {
    if (client.getBalance() + kEpsilon < chargeAmount) {
        throw InvalidDataException("недостаточно средств на балансе клиента");
    }
}

} // namespace

OrderService::OrderService(Collection<Order *> &orders,
                           const Collection<Admin *> &admins,
                           CatalogService &catalogService,
                           AttachmentService &attachmentService) noexcept
    : m_orders(orders)
    , m_admins(admins)
    , m_catalogService(catalogService)
    , m_attachmentService(attachmentService) {}

Order *OrderService::findOrder(int orderId) const noexcept {
    return m_orders.findById(orderId);
}

void OrderService::addOrder(Order *orderPtr) {
    if (orderPtr == nullptr) {
        throw InvalidDataException("указатель на заказ пуст");
    }
    m_orders += orderPtr;
    if (orderPtr->getId() > 0) {
        m_orders.reindex();
    }
}

Order *OrderService::createCatalogOrder(const CatalogOrderRequest &req, Publisher &publisher) {
    if (req.client == nullptr) {
        throw InvalidDataException("указатель на клиента пуст");
    }
    Item *foundItem = m_catalogService.findItem(req.itemId);
    if (foundItem == nullptr) {
        throw NotFoundException(std::format("издание с id {} не найдено", req.itemId));
    }

    const int qty = std::max(1, req.quantity);
    const double chargeAmount = roundToCents(foundItem->calculatePrice() * static_cast<double>(qty));
    ensureSufficientBalance(*req.client, chargeAmount);

    req.client->withdraw(chargeAmount);
    try {
        Person *receiver = m_admins.empty() ? nullptr : m_admins[0];
        auto newOrder = std::make_unique<Order>(
            req.schedule.deadline, foundItem, req.client, receiver, req.schedule.orderDate);
        IdGenerator::generate(newOrder.get());
        newOrder->setPayment(chargeAmount);
        newOrder->setStatus(OrderStatus::Paid);

        Order *rawOrder = newOrder.get();
        req.client->addOrder(rawOrder);
        addOrder(newOrder.release());

        FileManager::logInfo(
            "ORDER",
            std::format("Создан и оплачен заказ из каталога ID={} (издание: {}, тираж: {}, сумма: {:.2f} BYN)",
                        rawOrder->getId(), foundItem->getTitle(), qty, chargeAmount));

        OrderStorage().syncFromPublisher(publisher);
        return rawOrder;
    } catch (...) {
        req.client->deposit(chargeAmount);
        throw;
    }
}

Order *OrderService::createCustomOrder(const CustomOrderRequest &req, Publisher &publisher) {
    if (req.client == nullptr) {
        throw InvalidDataException("указатель на клиента пуст");
    }
    if (req.spec.title.empty()) {
        throw InvalidDataException("название издания не должно быть пустым");
    }

    const double chargeAmount = roundToCents(m_catalogService.calculateCustomPrice(req.spec, publisher));
    ensureSufficientBalance(*req.client, chargeAmount);

    const std::string note = buildOrderNote(req.spec);
    auto orderItem = buildOrderItem(req.spec, publisher, note);
    orderItem->setCustomPrice(roundToCents(chargeAmount / static_cast<double>(std::max(1, req.spec.quantity))));
    IdGenerator::generate(orderItem.get());

    req.client->withdraw(chargeAmount);
    try {
        Person *receiver = m_admins.empty() ? nullptr : m_admins[0];
        auto ord = std::make_unique<Order>(
            req.schedule.deadline, orderItem.get(), req.client, receiver, req.schedule.orderDate);
        IdGenerator::generate(ord.get());
        ord->setPayment(chargeAmount);
        ord->setStatus(OrderStatus::Paid);

        Order *rawOrder = ord.get();
        req.client->addOrder(rawOrder);
        addOrder(ord.release());
        (void)orderItem.release();

        for (const auto &att : req.files) {
            m_attachmentService.attachToOrder(AttachmentRequest{
                                                                rawOrder->getId(), att.fileName, att.filePath, att.sizeBytes});
        }

        FileManager::logInfo(
            "ORDER",
            std::format("Создан заказ ID={} («{}», сумма: {:.2f} BYN)",
                        rawOrder->getId(), req.spec.title, chargeAmount));
        OrderStorage().syncFromPublisher(publisher);
        return rawOrder;
    } catch (...) {
        req.client->deposit(chargeAmount);
        throw;
    }
}

void OrderService::completeOrder(int orderId, Admin *adminPtr, Publisher *publisher) {
    Order *orderPtr = findOrder(orderId);
    if (orderPtr == nullptr) {
        throw NotFoundException(std::format("заказ с id {} не найден", orderId));
    }
    orderPtr->complete(orderPtr->getItem());
    if (adminPtr != nullptr) {
        adminPtr->addOrder(orderPtr);
    }
    if (publisher != nullptr) {
        OrderStorage().syncFromPublisher(*publisher);
    }
    FileManager::logInfo("ORDER", std::format("Выполнен заказ ID={}", orderId));
}

void OrderService::cancelOrder(int orderId, Admin *adminPtr, Publisher *publisher) {
    Order *orderPtr = findOrder(orderId);
    if (orderPtr == nullptr) {
        throw NotFoundException(std::format("заказ с id {} не найден", orderId));
    }
    const OrderStatus prevStatus = orderPtr->getStatus();
    orderPtr->cancel();

    if (prevStatus == OrderStatus::Paid && orderPtr->getPayment() > 0.0) {
        if (auto *clientPayer = dynamic_cast<Client *>(orderPtr->getPayer())) {
            clientPayer->deposit(roundToCents(orderPtr->getPayment()));
        }
    }

    if (adminPtr != nullptr) {
        adminPtr->addOrder(orderPtr);
    }
    if (publisher != nullptr) {
        OrderStorage().syncFromPublisher(*publisher);
    }
    FileManager::logInfo("ORDER", std::format("Отменён заказ ID={}", orderId));
}
