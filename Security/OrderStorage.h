#pragma once

#include <string>
#include <vector>

#include "Attachment.h"
#include "Item.h"
#include "Order.h"
#include "Storage.h"

class Client;
class Publisher;

struct StoredOrder {
    int id;
    std::string orderDate;
    std::string deadline;
    std::string status = "Created";
    double payment;

    int payerId;
    std::string payerLogin;

    int receiverId;
    std::string receiverLogin;

    int itemId;
    std::string itemTitle;
    std::string itemType;
    std::string itemGenre;
    int itemPages;
    int itemYear = 2026;
    int itemExtraInt;
    double itemPrice;
    PageFormat itemPageFormat = PageFormat::A5;
    bool itemColorPrint;
    bool itemTwoSided;
    std::string itemNote;

    std::vector<AttachedFile> attachments;
};

class OrderStorage : public Storage {
public:
    OrderStorage() = default;

    static std::string getOrdersFilePath();
    bool saveOrder(const StoredOrder &order);
    bool removeOrder(int orderId);
    std::vector<StoredOrder> loadAllOrders();
    void loadOrders(Publisher &publisher);
    void syncFromPublisher(const Publisher &publisher);
};
