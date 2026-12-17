#include "OrderStorage.h"

#include <algorithm>
#include <format>
#include <memory>
#include <ranges>
#include <string_view>
#include <utility>

#include <QDate>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>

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

void logStorageError(std::string_view tag, std::string_view message) {
    FileManager::logInfo(std::string(tag), std::format("[ERROR] {}", message));
}

std::string formatDateIso(const Date &d) {
    const QDate qd(d.year, d.month, d.day);
    if (qd.isValid()) {
        return qd.toString(Qt::ISODate).toStdString();
    }
    return std::format("{:04d}-{:02d}-{:02d}", d.year, d.month, d.day);
}

Date parseDateIso(std::string_view s, const Date &fallback = Date{kDefaultYear, 1, 1}) {
    const QDate qd = QDate::fromString(QString::fromStdString(std::string(s)).trimmed(), Qt::ISODate);
    if (qd.isValid()) {
        return Date{qd.year(), qd.month(), qd.day()};
    }
    return fallback;
}

QString statusToString(OrderStatus status) noexcept {
    switch (status) {
    case OrderStatus::Created:
        return QStringLiteral("Created");
    case OrderStatus::Paid:
        return QStringLiteral("Paid");
    case OrderStatus::Done:
        return QStringLiteral("Done");
    case OrderStatus::Cancelled:
        return QStringLiteral("Cancelled");
    }
}

OrderStatus statusFromString(std::string_view raw) noexcept {
    if (raw == "Paid" || raw == "Оплачен") {
        return OrderStatus::Paid;
    }
    if (raw == "Created" || raw == "Создан") {
        return OrderStatus::Created;
    }
    if (raw == "Done" || raw == "Completed" || raw == "Выполнен" || raw == "Завершён") {
        return OrderStatus::Done;
    }
    if (raw == "Cancelled" || raw == "Canceled" || raw == "Отменён" || raw == "Отменен") {
        return OrderStatus::Cancelled;
    }
    return OrderStatus::Created;
}

QJsonArray attachmentsToJson(const std::vector<AttachedFile> &files) {
    QJsonArray arr;
    for (const AttachedFile &f : files) {
        QJsonObject obj;
        obj[QStringLiteral("fileName")] = QString::fromStdString(f.fileName);
        obj[QStringLiteral("filePath")] = QString::fromStdString(f.filePath);
        obj[QStringLiteral("sizeBytes")] = static_cast<qint64>(f.sizeBytes);
        arr.append(obj);
    }
    return arr;
}

std::vector<AttachedFile> attachmentsFromJson(const QJsonObject &obj) {
    std::vector<AttachedFile> result;
    const QJsonArray arr = obj.value(QStringLiteral("attachments")).toArray();
    result.reserve(static_cast<std::size_t>(arr.size()));
    for (const QJsonValue &val : arr) {
        if (!val.isObject()) {
            continue;
        }
        const QJsonObject fObj = val.toObject();
        const std::string fileName = fObj.value(QStringLiteral("fileName")).toString().toStdString();
        const std::string filePath = fObj.value(QStringLiteral("filePath")).toString().toStdString();
        const long long sizeBytes = static_cast<long long>(fObj.value(QStringLiteral("sizeBytes")).toDouble(0.0));
        if (!fileName.empty() && !filePath.empty() && sizeBytes > 0) {
            result.push_back(AttachedFile{fileName, filePath, sizeBytes});
        }
    }
    return result;
}

QJsonObject orderToJson(const StoredOrder &o) {
    QJsonObject obj;
    obj[QStringLiteral("id")] = o.id;
    obj[QStringLiteral("orderDate")] = QString::fromStdString(o.orderDate);
    obj[QStringLiteral("deadline")] = QString::fromStdString(o.deadline);
    obj[QStringLiteral("status")] = QString::fromStdString(o.status);
    obj[QStringLiteral("payment")] = o.payment;

    obj[QStringLiteral("payerId")] = o.payerId;
    obj[QStringLiteral("payerLogin")] = QString::fromStdString(o.payerLogin);
    obj[QStringLiteral("receiverId")] = o.receiverId;
    obj[QStringLiteral("receiverLogin")] = QString::fromStdString(o.receiverLogin);

    obj[QStringLiteral("itemId")] = o.itemId;
    obj[QStringLiteral("itemTitle")] = QString::fromStdString(o.itemTitle);
    obj[QStringLiteral("itemType")] = QString::fromStdString(o.itemType);
    obj[QStringLiteral("itemGenre")] = QString::fromStdString(o.itemGenre);
    obj[QStringLiteral("itemPages")] = o.itemPages;
    obj[QStringLiteral("itemYear")] = o.itemYear;
    obj[QStringLiteral("itemExtraInt")] = o.itemExtraInt;
    obj[QStringLiteral("itemPrice")] = o.itemPrice;
    obj[QStringLiteral("itemPageFormat")] = QString::fromStdString(Item::pageFormatToString(o.itemPageFormat));
    obj[QStringLiteral("itemColorPrint")] = o.itemColorPrint;
    obj[QStringLiteral("itemTwoSided")] = o.itemTwoSided;
    obj[QStringLiteral("itemNote")] = QString::fromStdString(o.itemNote);

    obj[QStringLiteral("attachments")] = attachmentsToJson(o.attachments);
    return obj;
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

    o.attachments = attachmentsFromJson(obj);
    return o;
}

std::string loginOfPerson(const Person *personPtr) {
    if (personPtr != nullptr && personPtr->getAuth() != nullptr) {
        return personPtr->getAuth()->getLogin();
    }
    return {};
}

Person *resolvePerson(const Publisher &publisher, int personId, std::string_view login) {
    if (!login.empty()) {
        const std::vector<Person *> all = publisher.getPeople();
        const auto byLogin = std::ranges::find_if(all, [login](const Person *p) {
            return p != nullptr && p->getAuth() != nullptr && p->getAuth()->getLogin() == login;
        });
        if (byLogin != all.end()) {
            return *byLogin;
        }
    }
    if (personId > 0) {
        return publisher.findPerson(personId);
    }
    return nullptr;
}

Item *resolveOrBuildItem(const StoredOrder &stored, Publisher &publisher) {
    if (stored.itemId > 0) {
        if (Item *existing = publisher.findItem(stored.itemId); existing != nullptr) {
            return existing;
        }
    }

    if (!stored.itemTitle.empty()) {
        const auto &catalog = publisher.getCatalog();
        const auto byTitle = std::ranges::find_if(catalog, [&stored](const Item *it) {
            return it != nullptr && it->getTitle() == stored.itemTitle;
        });
        if (byTitle != catalog.end() && stored.itemType != "Custom") {
            return *byTitle;
        }
    }

    const std::string title = stored.itemTitle.empty() ? std::string("Заказное издание") : stored.itemTitle;
    const std::string genre = stored.itemGenre.empty() ? std::string("Общее") : stored.itemGenre;
    const int pages = std::max(kMinPages, stored.itemPages);
    const int year = (stored.itemYear > 0) ? stored.itemYear : kDefaultYear;
    const int extra = std::max(1, stored.itemExtraInt);

    std::unique_ptr<Item> built;
    if (stored.itemType == "Article") {
        built = std::make_unique<Article>(title, genre, pages, year, nullptr, extra, stored.itemPageFormat);
    } else if (stored.itemType == "Magazine") {
        built = std::make_unique<Magazine>(title, genre, pages, year, extra, &publisher, stored.itemPageFormat);
    } else if (stored.itemType == "Book") {
        built = std::make_unique<Book>(title, genre, std::max(kMinBookPages, pages), year, nullptr, &publisher, stored.itemPageFormat);
    } else {
        built = std::make_unique<CustomItem>(
            title, genre, pages, year, stored.itemColorPrint, stored.itemTwoSided, stored.itemNote, stored.itemPageFormat);
    }

    if (stored.itemId > 0) {
        built->setId(stored.itemId);
    } else {
        IdGenerator::generate(built.get());
    }
    if (stored.itemPrice >= 0.0) {
        built->setCustomPrice(stored.itemPrice);
    }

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
        s.payerLogin = loginOfPerson(payer);
    }
    if (const Person *receiver = order.getReceiver()) {
        s.receiverId = receiver->getId();
        s.receiverLogin = loginOfPerson(receiver);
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
        } else if (const auto *art = dynamic_cast<const Article *>(it)) {
            s.itemType = "Article";
            s.itemExtraInt = art->getVolumes();
        } else if (const auto *mag = dynamic_cast<const Magazine *>(it)) {
            s.itemType = "Magazine";
            s.itemExtraInt = mag->getIssue();
        } else if (const auto *custom = dynamic_cast<const CustomItem *>(it)) {
            s.itemType = "Custom";
            s.itemColorPrint = custom->isColorPrint();
            s.itemTwoSided = custom->isTwoSided();
            s.itemNote = custom->getInfo();
        } else {
            s.itemType = "Custom";
        }
    }

    s.attachments = order.getAttachments();
    return s;
}

} // namespace

std::string OrderStorage::getOrdersFilePath() {
    const QString dirPath = FileManager::getDataDirPath();
    QDir dir(dirPath);
    if (!dir.exists()) {
        (void)dir.mkpath(QStringLiteral("."));
    }
    return dir.filePath(QStringLiteral("orders.json")).toStdString();
}

std::vector<StoredOrder> OrderStorage::loadAllOrders() {
    std::vector<StoredOrder> result;
    const QString path = QString::fromStdString(getOrdersFilePath());
    QFile file(path);
    if (!file.exists()) {
        return result;
    }
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        logStorageError("ORDER_STORAGE", std::format("Не удалось открыть файл заказов: {}", path.toStdString()));
        return result;
    }

    const QByteArray raw = file.readAll();
    file.close();
    if (raw.trimmed().isEmpty()) {
        return result;
    }

    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isArray()) {
        logStorageError(
            "ORDER_STORAGE",
            std::format("Ошибка парсинга orders.json: {}", parseError.errorString().toStdString()));
        return result;
    }

    const QJsonArray arr = doc.array();
    result.reserve(static_cast<std::size_t>(arr.size()));
    for (const QJsonValue &val : arr) {
        if (!val.isObject()) {
            continue;
        }
        StoredOrder o = orderFromJson(val.toObject());
        if (o.id > 0 || !o.itemTitle.empty() || !o.payerLogin.empty() || o.payerId > 0) {
            result.push_back(std::move(o));
        }
    }
    return result;
}

bool OrderStorage::saveOrder(const StoredOrder &order) {
    if (order.id <= 0 && order.itemTitle.empty()) {
        return false;
    }

    std::vector<StoredOrder> list = loadAllOrders();
    const auto it = std::ranges::find_if(list, [&order](const StoredOrder &existing) {
        if (order.id > 0 && existing.id == order.id) {
            return true;
        }
        return !order.itemTitle.empty()
               && existing.itemTitle == order.itemTitle
               && existing.orderDate == order.orderDate
               && existing.payerLogin == order.payerLogin;
    });

    if (it != list.end()) {
        StoredOrder merged = order;
        if (merged.id <= 0) {
            merged.id = it->id;
        }
        if (merged.attachments.empty() && !it->attachments.empty()) {
            merged.attachments = it->attachments;
        }
        *it = std::move(merged);
    } else {
        StoredOrder copy = order;
        if (copy.id <= 0) {
            int maxId = 0;
            for (const StoredOrder &item : list) {
                maxId = std::max(maxId, item.id);
            }
            copy.id = maxId + 1;
        }
        list.push_back(std::move(copy));
    }

    QJsonArray arr;
    for (const StoredOrder &item : list) {
        arr.append(orderToJson(item));
    }

    QSaveFile saveFile(QString::fromStdString(getOrdersFilePath()));
    if (!saveFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        logStorageError("ORDER_STORAGE", "Не удалось открыть orders.json для записи");
        return false;
    }
    saveFile.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
    if (!saveFile.commit()) {
        logStorageError("ORDER_STORAGE", "Не удалось сохранить orders.json");
        return false;
    }

    FileManager::logInfo("ORDER_STORAGE", std::format("Сохранён заказ ID={}", order.id));
    return true;
}

bool OrderStorage::removeOrder(int orderId) {
    if (orderId <= 0) {
        return false;
    }

    std::vector<StoredOrder> list = loadAllOrders();
    const auto oldSize = list.size();
    std::erase_if(list, [orderId](const StoredOrder &o) { return o.id == orderId; });

    if (list.size() == oldSize) {
        return false;
    }

    QJsonArray arr;
    for (const StoredOrder &item : list) {
        arr.append(orderToJson(item));
    }

    QSaveFile saveFile(QString::fromStdString(getOrdersFilePath()));
    if (!saveFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }
    saveFile.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
    return saveFile.commit();
}

void OrderStorage::loadOrders(Publisher &publisher) {
    const std::vector<StoredOrder> storedList = loadAllOrders();
    for (const StoredOrder &s : storedList) {
        if (s.id > 0 && publisher.findOrder(s.id) != nullptr) {
            continue;
        }

        Person *payerPerson = resolvePerson(publisher, s.payerId, s.payerLogin);
        Person *receiverPerson = resolvePerson(publisher, s.receiverId, s.receiverLogin);
        if (receiverPerson == nullptr && !publisher.getAdmins().empty()) {
            receiverPerson = publisher.getAdmins().front();
        }

        Item *itemPtr = resolveOrBuildItem(s, publisher);
        const Date orderDate = parseDateIso(s.orderDate);
        const Date deadline = parseDateIso(s.deadline, orderDate);

        try {
            auto ordPtr = std::make_unique<Order>(deadline, itemPtr, payerPerson, receiverPerson, orderDate);
            if (s.id > 0) {
                ordPtr->setId(s.id);
            } else {
                IdGenerator::generate(ordPtr.get());
            }
            ordPtr->setPayment(std::max(0.0, s.payment));
            ordPtr->setStatus(statusFromString(s.status));

            Order *rawOrder = ordPtr.get();
            publisher.addOrder(ordPtr.release());

            if (auto *client = dynamic_cast<Client *>(payerPerson)) {
                client->addOrder(rawOrder);
            }
            for (const AttachedFile &f : s.attachments) {
                publisher.attachOrderFile(AttachmentRequest{rawOrder->getId(), f.fileName, f.filePath, f.sizeBytes});
            }
        } catch (const InvalidDataException &ex) {
            logStorageError(
                "ORDER_STORAGE",
                std::format("Пропущен заказ ID={}: {}", s.id, ex.what()));
        }
    }
}

void OrderStorage::syncFromPublisher(const Publisher &publisher) {
    std::vector<StoredOrder> list;
    const auto &orders = publisher.getOrders();
    list.reserve(orders.size());

    for (const Order *ordPtr : orders) {
        if (ordPtr == nullptr) {
            continue;
        }
        list.push_back(makeStoredOrder(*ordPtr));
    }

    QJsonArray arr;
    for (const StoredOrder &item : list) {
        arr.append(orderToJson(item));
    }

    QSaveFile saveFile(QString::fromStdString(getOrdersFilePath()));
    if (saveFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        saveFile.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
        (void)saveFile.commit();
    }
}
