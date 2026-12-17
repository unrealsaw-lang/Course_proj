#pragma once

#include <string>
#include <vector>

#include "Admin.h"
#include "AttachmentService.h"
#include "CatalogService.h"
#include "Client.h"
#include "Collection.h"
#include "Item.h"
#include "Order.h"

class Publisher;

struct OrderAttachmentInput {
    std::string fileName;
    std::string filePath;
    long long sizeBytes = 0;
};

struct OrderSchedule {
    Date deadline{};
    Date orderDate{};
};

struct CatalogOrderRequest {
    Client *client = nullptr;
    int itemId = 0;
    int quantity = 1;
    OrderSchedule schedule{};
};

struct CustomOrderRequest {
    Client *client = nullptr;
    CustomOrderSpec spec{};
    OrderSchedule schedule{};
    std::vector<OrderAttachmentInput> files;
};

class OrderService {
public:
    OrderService(Collection<Order *> &orders,
                 const Collection<Admin *> &admins,
                 CatalogService &catalogService,
                 AttachmentService &attachmentService) noexcept;

    Order *findOrder(int orderId) const noexcept;
    void addOrder(Order *orderPtr);

    Order *createCatalogOrder(const CatalogOrderRequest &req, Publisher &publisher);
    Order *createCustomOrder(const CustomOrderRequest &req, Publisher &publisher);

    void completeOrder(int orderId, Admin *adminPtr, Publisher *publisher = nullptr);
    void cancelOrder(int orderId, Admin *adminPtr, Publisher *publisher = nullptr);

private:
    Collection<Order *> &m_orders;
    const Collection<Admin *> &m_admins;
    CatalogService &m_catalogService;
    AttachmentService &m_attachmentService;
};
