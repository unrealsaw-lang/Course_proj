#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "Attachment.h"
#include "Collection.h"
#include "Item.h"
#include "Order.h"

struct AttachmentRequest {
    int ownerId = 0;
    std::string fileName;
    std::string filePath;
    long long sizeBytes = 0;
};

class AttachmentService {
public:
    static constexpr int MAX_ATTACHMENTS = 5;
    static constexpr long long MAX_ATTACHMENT_BYTES = 10LL * 1024 * 1024;

    AttachmentService(Collection<Item *> &catalog, Collection<Order *> &orders) noexcept;

    static void validateMeta(std::string_view fileName, std::string_view filePath, long long sizeBytes);

    void attachToOrder(const AttachmentRequest &req);
    void removeFromOrder(int orderId, std::size_t index);

    void attachToItem(const AttachmentRequest &req);
    void removeFromItem(int itemId, std::size_t index);

private:
    Collection<Item *> &m_catalog;
    Collection<Order *> &m_orders;
};
