#include "OrderStorage.h"

#include <algorithm>
#include <format>
#include <memory>
#include <ranges>
#include <string_view>
#include <utility>

#include <QDate>
#include <QJsonObject>

#include "Admin.h"
#include "Article.h"
#include "AttachmentService.h"
#include "AuthorizationInfo.h"
#include "Book.h"
#include "Client.h"
#include "CustomItem.h"
#include "FileManager.h"
#include "IdGenerator.h"
#include "InvalidDataException.h"
#include "Magazine.h"
#include "Publisher.h"

namespace {

    constexpr int kDefaultYear = 2026;
    constexpr int kMinPages = 1;
    constexpr int kMinBookPages = 49;
    constexpr std::string_view kTag = "ORDER_STORAGE";

    std::string formatDateIso(const Date &d) {
        const QDate qd(d.year, d.month, d.day);
        return qd.isValid() ? qd.toString(Qt::ISODate).toStdString() : std::format("{:04d}-{:02d}-{:02d}", d.year, d.month, d.day);
    }

    Date parseDateIso(std::string_view s, const Date &fallback = Date{kDefaultYear, 1, 1}) {
        const QDate qd = QDate::fromString(QString::fromStdString(std::string(s)).trimmed(), Qt::ISODate);
        return qd.isValid() ? Date{qd.year(), qd.month(), qd.day()} : fallback;
    }

    QString statusToString(OrderStatus status) noexcept {
        switch (status) {
        case OrderStatus::Paid:
            return QStringLiteral("Paid");
        case OrderStatus::Done:
            return QStringLiteral("Done");
        case OrderStatus::Cancelled:
            return QStringLiteral("Cancelled");
        case OrderStatus::Created:
        default:
            return QStringLiteral("Created");
        }
    }

    OrderStatus statusFromString(std::string_view raw) noexcept {
        if (raw == "Paid" || raw == "Оплачен") { return OrderStatus::Paid; }
        if (raw == "Done" || raw == "Completed" || raw == "Выполнен" || raw == "Завершён") { return OrderStatus::Done; }
        if (raw == "Cancelled" || raw == "Canceled" || raw == "Отменён" || raw == "Отменен") { return OrderStatus::Cancelled; }
        return OrderStatus::Created;
    }

    QJsonObject orderToJson(const StoredOrder &item) {
        QJsonObject obj;
        obj[QStringLiteral("id")] = item.id;
        obj[QStringLiteral("orderDate")] = QString::fromStdString(item.orderDate);
        obj[QStringLiteral("deadline")] = QString::fromStdString(item.deadline);
        obj[QStringLiteral("status")] = QString::fromStdString(item.status);
        obj[QStringLiteral("payment")] = item.payment;
        obj[QStringLiteral("payerId")] = item.payerId;
        obj[QStringLiteral("payerLogin")] = QString::fromStdString(item.payerLogin);
        obj[QStringLiteral("receiverId")] = item.receiverId;
        obj[QStringLiteral("receiverLogin")] = QString::fromStdString(item.receiverLogin);
        obj[QStringLiteral("itemId")] = item.itemId;
        obj[QStringLiteral("itemTitle")] = QString::fromStdString(item.itemTitle);
        obj[QStringLiteral("itemType")] = QString::fromStdString(item.itemType);
        obj[QStringLiteral("itemGenre")] = QString::fromStdString(item.itemGenre);
        obj[QStringLiteral("itemPages")] = item.itemPages;
        obj[QStringLiteral("itemYear")] = item.itemYear;
        obj[QStringLiteral("itemExtraInt")] = item.itemExtraInt;
        obj[QStringLiteral("itemPrice")] = item.itemPrice;
        obj[QStringLiteral("itemPageFormat")] = QString::fromStdString(Item::pageFormatToString(item.itemPageFormat));
        obj[QStringLiteral("itemColorPrint")] = item.itemColorPrint;
        obj[QStringLiteral("itemTwoSided")] = item.itemTwoSided;
        obj[QStringLiteral("itemNote")] = QString::fromStdString(item.itemNote);
        obj[QStringLiteral("attachments")] = Storage::attachmentsToJson(item.attachments);
        return obj;
    }

    bool writeOrdersArray(const std::vector<StoredOrder> &list) {
        return Storage::writeJsonArray(
            OrderStorage::getOrdersFilePath(),
            list,
            orderToJson,
            kTag,
            "Не удалось открыть orders.json для записи",
            "Не удалось сохранить orders.json");
    }

    StoredOrder orderFromJson(const QJsonObject &obj) {
        StoredOrder o;
        o.id = obj.value(QStringLiteral("id")).toInt(0);
        o.orderDate = obj.value(QStringLiteral("orderDate")).toString().trimmed().toStdString();
        o.deadline = obj.value(QStringLiteral("deadline")).toString().trimmed().toStdString();
        o.status = obj.value(QStringLiteral("status")).toString(QStringLiteral("Pending")).trimmed().toStdString();
        o.payment = obj.value(QStringLiteral("payment")).toDouble(0.0);
        o.payerId = obj.value(QStringLiteral("payerId")).toInt(0);
        o.payerLogin = obj.value(QStringLiteral("payerLogin")).toString().trimmed().toStdString();
        o.receiverId = obj.value(QStringLiteral("receiverId")).toInt(0);
        o.receiverLogin = obj.value(QStringLiteral("receiverLogin")).toString().trimmed().toStdString();
        o.itemId = obj.value(QStringLiteral("itemId")).toInt(0);
        o.itemTitle = obj.value(QStringLiteral("itemTitle")).toString().trimmed().toStdString();
        o.itemType = obj.value(QStringLiteral("itemType")).toString(QStringLiteral("Book")).trimmed().toStdString();
        o.itemGenre = obj.value(QStringLiteral("itemGenre")).toString(QStringLiteral("Общее")).trimmed().toStdString();
        o.itemPages = obj.value(QStringLiteral("itemPages")).toInt(kMinPages);
        o.itemYear = obj.value(QStringLiteral("itemYear")).toInt(kDefaultYear);
        o.itemExtraInt = obj.value(QStringLiteral("itemExtraInt")).toInt(1);
        o.itemPrice = obj.value(QStringLiteral("itemPrice")).toDouble(-1.0);
        o.itemPageFormat = Item::pageFormatFromString(obj.value(QStringLiteral("itemPageFormat")).toString().toStdString());
        o.itemColorPrint = obj.value(QStringLiteral("itemColorPrint")).toBool(false);
        o.itemTwoSided = obj.value(QStringLiteral("itemTwoSided")).toBool(false);
        o.itemNote = obj.value(QStringLiteral("itemNote")).toString().toStdString();
        o.attachments = Storage::attachmentsFromJson(obj);
        return o;
    }

    Person *resolvePerson(const Publisher &publisher, int personId, std::string_view login) {
        if (!login.empty()) {
            const std::vector<Person *> all = publisher.getPeople();
            const auto byLogin = std::ranges::find_if(all, [login](const Person *p) {
                return p != nullptr && p->getAuth() != nullptr && p->getAuth()->getLogin() == login;
            });
            if (byLogin != all.end()) { return *byLogin; }
        }
        return (personId > 0) ? publisher.findPerson(personId) : nullptr;
    }

    Item *resolveOrBuildItem(const StoredOrder &stored, Publisher &publisher) {
        if (stored.itemId > 0) {
            if (Item *existing = publisher.findItem(stored.itemId); existing != nullptr) { return existing; }
        }
        if (!stored.itemTitle.empty() && stored.itemType != "Custom") {
            const auto &catalog = publisher.getCatalog();
            const auto byTitle = std::ranges::find_if(catalog, [&stored](const Item *it) {
                return it != nullptr && it->getTitle() == stored.itemTitle;
            });
            if (byTitle != catalog.end()) { return *byTitle; }
        }

        const std::string title = stored.itemTitle.empty() ? std::string("Заказное издание") : stored.itemTitle;
        const std::string genre = stored.itemGenre.empty() ? std::string("Общее") : stored.itemGenre;
        const int pages = std::max(kMinPages, stored.itemPages);
        const int year = (stored.itemYear > 0) ? stored.itemYear : kDefaultYear;
        const int extra = std::max(1, stored.itemExtraInt);

        std::unique_ptr<Item> built;
        if (stored.itemType == "Article") {
            built = std::make_unique<Article>(title, genre, pages, year, nullptr, extra, stored.itemPageFormat);
        }
        else if (stored.itemType == "Magazine") {
            built = std::make_unique<Magazine>(title, genre, pages, year, extra, &publisher, stored.itemPageFormat);
        }
        else if (stored.itemType == "Book") {
            built = std::make_unique<Book>(title, genre, std::max(kMinBookPages, pages), year, nullptr, &publisher, stored.itemPageFormat);
        }
        else {
            built = std::make_unique<CustomItem>(
                title, genre, pages, year, stored.itemColorPrint, stored.itemTwoSided, stored.itemNote, stored.itemPageFormat);
        }

        if (stored.itemId > 0) { built->setId(stored.itemId); }
        else { IdGenerator::generate(built.get()); }
        if (stored.itemPrice >= 0.0) { built->setCustomPrice(stored.itemPrice); }

        Item *raw = built.get();
        publisher.publish(built.release());
        return raw;
    }

    StoredOrder makeStoredOrder(const Order &order) {
        StoredOrder s;
        s.id = order.getId();
        s.orderDate = formatDateIso(order.getOrderDate());
        s.deadline = formatDateIso(order.getDeadline());
        s.status = statusToString(order.getStatus()).toStdString();
        s.payment = order.getPayment();

        if (const Person *payer = order.getPayer()) {
            s.payerId = payer->getId();
            s.payerLogin = Storage::loginOfPerson(payer);
        }
        if (const Person *receiver = order.getReceiver()) {
            s.receiverId = receiver->getId();
            s.receiverLogin = Storage::loginOfPerson(receiver);
        }
        if (const Item *it = order.getItem()) {
            s.itemId = it->getId();
            s.itemTitle = it->getTitle();
            s.itemGenre = it->getGenre();
            s.itemPages = it->getPages();
            s.itemYear = it->getYear();
            s.itemPrice = it->hasCustomPrice() ? it->getCustomPrice() : -1.0;
            s.itemPageFormat = it->getPageFormat();

            if (dynamic_cast<const Book *>(it) != nullptr) {
                s.itemType = "Book";
                s.itemExtraInt = 1;
            }
            else if (const auto *art = dynamic_cast<const Article *>(it)) {
                s.itemType = "Article";
                s.itemExtraInt = art->getVolumes();
            }
            else if (const auto *mag = dynamic_cast<const Magazine *>(it)) {
                s.itemType = "Magazine";
                s.itemExtraInt = mag->getIssue();
            }
            else {
                s.itemType = "Custom";
                if (const auto *custom = dynamic_cast<const CustomItem *>(it)) {
                    s.itemColorPrint = custom->isColorPrint();
                    s.itemTwoSided = custom->isTwoSided();
                    s.itemNote = custom->getComment();
                }
            }
        }
        s.attachments = order.getAttachments();
        return s;
    }

}

std::string OrderStorage::getOrdersFilePath() {
    return Storage::resolveDataFilePath("orders.json");
}

std::vector<StoredOrder> OrderStorage::loadAllOrders() {
    return Storage::loadJsonArray<StoredOrder>(
        getOrdersFilePath(),
        kTag,
        "Не удалось открыть файл заказов:",
        "Ошибка парсинга orders.json:",
        orderFromJson,
        [](const StoredOrder &o) {
            return o.id > 0 || !o.itemTitle.empty() || !o.payerLogin.empty() || o.payerId > 0;
        });
}

bool OrderStorage::saveOrder(const StoredOrder &order) {
    if (order.id <= 0 && order.itemTitle.empty()) { return false; }

    std::vector<StoredOrder> list = loadAllOrders();
    int maxId = 0;
    for (const StoredOrder &item : list) {
        maxId = std::max(maxId, item.id);
    }

    Storage::upsertByKey(
        list,
        order,
        [&order](const StoredOrder &existing) {
            if (order.id > 0 && existing.id == order.id) {
                return true;
            }
            return !order.itemTitle.empty()
                   && existing.itemTitle == order.itemTitle
                   && existing.orderDate == order.orderDate
                   && existing.payerLogin == order.payerLogin;
        },
        [](const StoredOrder &existing, const StoredOrder &incoming) {
            StoredOrder merged = incoming;
            if (merged.id <= 0) {
                merged.id = existing.id;
            }
            if (merged.attachments.empty() && !existing.attachments.empty()) {
                merged.attachments = existing.attachments;
            }
            return merged;
        });

    if (list.back().id <= 0) { list.back().id = maxId + 1; }

    if (!writeOrdersArray(list)) { return false; }
    FileManager::logInfo(std::string(kTag), std::format("Сохранён заказ ID={}", order.id));
    return true;
}

bool OrderStorage::removeOrder(int orderId) {
    if (orderId <= 0) { return false; }
    std::vector<StoredOrder> list = loadAllOrders();
    const auto oldSize = list.size();
    std::erase_if(list, [orderId](const StoredOrder &o) { return o.id == orderId; });
    return (list.size() != oldSize) && writeOrdersArray(list);
}

void OrderStorage::loadOrders(Publisher &publisher) {
    for (const StoredOrder &s : loadAllOrders()) {
        if (s.id > 0 && publisher.findOrder(s.id) != nullptr) { continue; }
        Person *payerPerson = resolvePerson(publisher, s.payerId, s.payerLogin);
        Person *receiverPerson = resolvePerson(publisher, s.receiverId, s.receiverLogin);
        if (receiverPerson == nullptr && !publisher.getAdmins().empty()) { receiverPerson = publisher.getAdmins().front(); }
        Item *itemPtr = resolveOrBuildItem(s, publisher);
        const Date orderDate = parseDateIso(s.orderDate);
        const Date deadline = parseDateIso(s.deadline, orderDate);

        try {
            auto ordPtr = std::make_unique<Order>(deadline, itemPtr, payerPerson, receiverPerson, orderDate);
            if (s.id > 0) { ordPtr->setId(s.id); }
            else { IdGenerator::generate(ordPtr.get()); }
            ordPtr->setPayment(std::max(0.0, s.payment));
            ordPtr->setStatus(statusFromString(s.status));

            Order *rawOrder = ordPtr.get();
            publisher.addOrder(ordPtr.release());
            if (auto *client = dynamic_cast<Client *>(payerPerson)) { client->addOrder(rawOrder); }
            for (const AttachedFile &f : s.attachments) {
                publisher.attachOrderFile(AttachmentRequest{rawOrder->getId(), f.fileName, f.filePath, f.sizeBytes});
            }
        } catch (const InvalidDataException &ex) {
            Storage::logStorageError(kTag, std::format("Пропущен заказ ID={}: {}", s.id, ex.what()));
        }
    }
}

void OrderStorage::syncFromPublisher(const Publisher &publisher) {
    std::vector<StoredOrder> list;
    const auto &orders = publisher.getOrders();
    list.reserve(orders.size());
    for (const Order *ordPtr : orders) {
        if (ordPtr != nullptr) {
            list.push_back(makeStoredOrder(*ordPtr));
        }
    }
    (void)writeOrdersArray(list);
}
