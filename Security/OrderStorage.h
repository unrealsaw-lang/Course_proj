#pragma once

#include <string>
#include <vector>

#include "Attachment.h"
#include "Item.h"
#include "Order.h"

class Client;
class Publisher;

struct StoredOrder {
    int id = 0;
    std::string orderDate;
    std::string deadline;
    std::string status = "Created";
    double payment = 0.0;

    int payerId = 0;
    std::string payerLogin;

    int receiverId = 0;
    std::string receiverLogin;

    int itemId = 0;
    std::string itemTitle;
    std::string itemType = "Book";
    std::string itemGenre = "Общее";
    int itemPages = 1;
    int itemYear = 2026;
    int itemExtraInt = 1;
    double itemPrice = -1.0;
    PageFormat itemPageFormat = PageFormat::A4;
    bool itemColorPrint = false;
    bool itemTwoSided = false;
    std::string itemNote;

    std::vector<AttachedFile> attachments;
};

class OrderStorage {
public:
    OrderStorage() = default;

    static std::string getOrdersFilePath();
    bool saveOrder(const StoredOrder &order);
    bool removeOrder(int orderId);
    std::vector<StoredOrder> loadAllOrders();
    void loadOrders(Publisher &publisher);
    void syncFromPublisher(const Publisher &publisher);
};
