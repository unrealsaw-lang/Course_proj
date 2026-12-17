#include "OrderService.h"

#include <algorithm>
#include <format>
#include <memory>
#include <ranges>
#include <string>
#include <utility>

#include "AuthException.h"
#include "CustomItem.h"
#include "FileManager.h"
#include "IdGenerator.h"
#include "InvalidDataException.h"
#include "NotFoundException.h"
#include "OrderException.h"
#include "Publisher.h"

namespace {

constexpr int kDefaultQuantity = 1;
constexpr double kZeroPayment = 0.0;

Admin *resolveOrderReceiver(const Collection<Admin *> &admins, Publisher *publisher) {
    for (Admin *adm : admins.items()) {
        if (adm != nullptr) {
            return adm;
        }
    }
    if (publisher != nullptr) {
        for (Admin *adm : publisher->getAdmins()) {
            if (adm != nullptr) {
                return adm;
            }
        }
    }
    return nullptr;
}

bool isValidSchedule(const OrderSchedule &schedule) noexcept {
    return schedule.orderDate.year > 0 && schedule.orderDate.month > 0 && schedule.orderDate.day > 0
           && schedule.deadline.year > 0 && schedule.deadline.month > 0 && schedule.deadline.day > 0;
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
    if (orderId <= 0) {
        return nullptr;
    }
    const auto &items = m_orders.items();
    const auto it = std::ranges::find_if(items, [orderId](const Order *ord) {
        return ord != nullptr && ord->getId() == orderId;
    });
    return (it != items.end()) ? *it : nullptr;
}

void OrderService::addOrder(Order *orderPtr) {
    if (orderPtr == nullptr) {
        throw InvalidDataException("указатель на заказ пуст");
    }
    if (orderPtr->getId() <= 0) {
        IdGenerator::generate(orderPtr);
    }
    if (findOrder(orderPtr->getId()) == nullptr) {
        m_orders += orderPtr;
        m_orders.reindex();
    }
}

Order *OrderService::createCatalogOrder(const CatalogOrderRequest &req, Publisher &publisher) {
    if (req.client == nullptr) {
        throw InvalidDataException("клиент заказа не указан");
    }
    if (req.itemId <= 0) {
        throw InvalidDataException("некорректный идентификатор издания");
    }
    const int qty = (req.quantity > 0) ? req.quantity : kDefaultQuantity;
    if (!isValidSchedule(req.schedule)) {
        throw InvalidDataException("некорректные даты оформления или срока выполнения заказа");
    }

    Item *itemPtr = m_catalogService.findItem(req.itemId);
    if (itemPtr == nullptr) {
        throw NotFoundException(std::format("издание с id {} не найдено", req.itemId));
    }

    Admin *receiver = resolveOrderReceiver(m_admins, &publisher);
    const double totalCost = itemPtr->calculatePrice() * static_cast<double>(qty);

    auto orderPtr = std::make_unique<Order>(
        req.schedule.deadline, itemPtr, req.client, receiver, req.schedule.orderDate);
    IdGenerator::generate(orderPtr.get());
    orderPtr->setPayment(totalCost);
    orderPtr->setStatus(OrderStatus::Created);

    Order *rawOrder = orderPtr.get();
    addOrder(orderPtr.release());
    req.client->addOrder(rawOrder);

    FileManager::logInfo("ORDERS", std::format("Создан заказ по каталогу ID={}, клиент ID={}",
                                              rawOrder->getId(), req.client->getId()));
    return rawOrder;
}

Order *OrderService::createCustomOrder(const CustomOrderRequest &req, Publisher &publisher) {
    if (req.client == nullptr) {
        throw InvalidDataException("клиент заказа не указан");
    }
    if (req.spec.title.empty()) {
        throw InvalidDataException("название заказного издания не должно быть пустым");
    }
    if (!isValidSchedule(req.schedule)) {
        throw InvalidDataException("некорректные даты оформления или срока выполнения заказа");
    }

    const std::string publisherName = publisher.getName().empty()
                                          ? std::string("Издательство")
                                          : publisher.getName();
    const double price = m_catalogService.calculateCustomPrice(req.spec, publisher);

    const std::string genre = req.spec.field.empty() ? std::string("Общее") : req.spec.field;
    const int pages = std::max(1, req.spec.count);
    const int year = (req.spec.year > 0) ? req.spec.year : req.schedule.orderDate.year;

    auto customPtr = std::make_unique<CustomItem>(
        req.spec.title,
        genre,
        pages,
        year,
        req.spec.colorPrint,
        req.spec.twoSided,
        req.spec.comment,
        req.spec.pageFormat);
    IdGenerator::generate(customPtr.get());
    customPtr->setCustomPrice(price);

    Item *rawItem = customPtr.get();
    m_catalogService.publish(customPtr.release(), publisherName);

    Admin *receiver = resolveOrderReceiver(m_admins, &publisher);
    auto orderPtr = std::make_unique<Order>(
        req.schedule.deadline, rawItem, req.client, receiver, req.schedule.orderDate);
    IdGenerator::generate(orderPtr.get());
    orderPtr->setPayment(price);
    orderPtr->setStatus(OrderStatus::Created);

    Order *rawOrder = orderPtr.get();
    addOrder(orderPtr.release());
    req.client->addOrder(rawOrder);

    for (const OrderAttachmentInput &file : req.files) {
        m_attachmentService.attachToOrder(
            AttachmentRequest{rawOrder->getId(), file.fileName, file.filePath, file.sizeBytes});
    }

    FileManager::logInfo("ORDERS", std::format("Создан индивидуальный заказ ID={}, издание ID={}",
                                              rawOrder->getId(), rawItem->getId()));
    return rawOrder;
}

void OrderService::completeOrder(int orderId, Admin *adminPtr, Publisher *publisher) {
    if (adminPtr == nullptr) {
        throw AuthException("выполнять заказы может только администратор");
    }
    Order *ord = findOrder(orderId);
    if (ord == nullptr) {
        throw NotFoundException(std::format("заказ с id {} не найден", orderId));
    }
    if (ord->getStatus() == OrderStatus::Done) {
        throw OrderException("заказ уже выполнен");
    }
    if (ord->getStatus() == OrderStatus::Cancelled) {
        throw OrderException("нельзя выполнить отменённый заказ");
    }

    const double amount = ord->getPayment();
    if (amount > kZeroPayment && ord->getStatus() != OrderStatus::Paid) {
        if (auto *client = dynamic_cast<Client *>(ord->getPayer())) {
            client->withdraw(amount);
        }
        if (publisher != nullptr) {
            publisher->setItemPrice(
                (ord->getItem() != nullptr) ? ord->getItem()->getId() : 0,
                (ord->getItem() != nullptr) ? ord->getItem()->calculatePrice() : amount);
        }
    }

    ord->setStatus(OrderStatus::Done);
    FileManager::logInfo("ORDERS", std::format("Заказ ID={} выполнен администратором ID={}",
                                              orderId, adminPtr->getId()));
}

void OrderService::cancelOrder(int orderId, Admin *adminPtr, Publisher * /*publisher*/) {
    if (adminPtr == nullptr) {
        throw AuthException("отменять заказы может только администратор");
    }
    Order *ord = findOrder(orderId);
    if (ord == nullptr) {
        throw NotFoundException(std::format("заказ с id {} не найден", orderId));
    }
    if (ord->getStatus() == OrderStatus::Done) {
        throw OrderException("нельзя отменить уже выполненный заказ");
    }
    if (ord->getStatus() == OrderStatus::Cancelled) {
        throw OrderException("заказ уже отменён");
    }

    const double amount = ord->getPayment();
    if (amount > kZeroPayment && ord->getStatus() == OrderStatus::Paid) {
        if (auto *client = dynamic_cast<Client *>(ord->getPayer())) {
            client->deposit(amount);
        }
    }

    ord->setStatus(OrderStatus::Cancelled);
    FileManager::logInfo("ORDERS", std::format("Заказ ID={} отменён администратором ID={}",
                                              orderId, adminPtr->getId()));
}
