#include "AttachmentService.h"

#include <format>

#include "FileManager.h"
#include "InvalidDataException.h"
#include "NotFoundException.h"
#include "OrderException.h"

AttachmentService::AttachmentService(Collection<Item *> &catalog, Collection<Order *> &orders) noexcept
    : m_catalog(catalog)
    , m_orders(orders) {}

void AttachmentService::validateMeta(std::string_view fileName,
                                     std::string_view filePath,
                                     long long sizeBytes) {
    if (fileName.empty() || filePath.empty()) {
        throw InvalidDataException("имя и путь к файлу не должны быть пустыми");
    }
    if (sizeBytes <= 0 || sizeBytes > MAX_ATTACHMENT_BYTES) {
        throw InvalidDataException("размер файла должен быть от 1 байта до 10 МБ");
    }
}

void AttachmentService::attachToOrder(const AttachmentRequest &req) {
    Order *orderPtr = m_orders.findById(req.ownerId);
    if (orderPtr == nullptr) {
        throw NotFoundException(std::format("заказ с id {} не найден", req.ownerId));
    }
    validateMeta(req.fileName, req.filePath, req.sizeBytes);
    if (std::cmp_greater_equal(orderPtr->getAttachments().size(), MAX_ATTACHMENTS)) {
        throw OrderException("достигнут лимит прикреплённых файлов");
    }
    orderPtr->attachFile(AttachedFile{req.fileName, req.filePath, req.sizeBytes});
    FileManager::logInfo("FILES", std::format("К заказу ID={} прикреплён файл: {}", req.ownerId, req.fileName));
}

void AttachmentService::removeFromOrder(int orderId, std::size_t index) {
    Order *orderPtr = m_orders.findById(orderId);
    if (orderPtr == nullptr) {
        throw NotFoundException(std::format("заказ с id {} не найден", orderId));
    }
    orderPtr->removeAttachment(index);
    FileManager::logInfo("FILES", std::format("Из заказа ID={} удалено вложение #{}", orderId, index));
}

void AttachmentService::attachToItem(const AttachmentRequest &req) {
    Item *itemPtr = m_catalog.findById(req.ownerId);
    if (itemPtr == nullptr) {
        throw NotFoundException(std::format("издание с id {} не найдено", req.ownerId));
    }
    validateMeta(req.fileName, req.filePath, req.sizeBytes);
    if (std::cmp_greater_equal(itemPtr->getAttachments().size(), MAX_ATTACHMENTS)) {
        throw InvalidDataException("достигнут лимит прикреплённых файлов");
    }
    itemPtr->attachFile(AttachedFile{req.fileName, req.filePath, req.sizeBytes});
    FileManager::logInfo("FILES", std::format("К изданию ID={} прикреплён файл: {}", req.ownerId, req.fileName));
}

void AttachmentService::removeFromItem(int itemId, std::size_t index) {
    Item *itemPtr = m_catalog.findById(itemId);
    if (itemPtr == nullptr) {
        throw NotFoundException(std::format("издание с id {} не найдено", itemId));
    }
    if (!itemPtr->removeAttachmentAt(index)) {
        throw NotFoundException("вложение не найдено");
    }
    FileManager::logInfo("FILES", std::format("Из издания ID={} удалено вложение #{}", itemId, index));
}
