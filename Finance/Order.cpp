#include "Order.h"

#include "InvalidDataException.h"
#include "Item.h"
#include "OrderException.h"
#include "Person.h"

Order::Order(Date orderDeadline,
             Item *orderedItem,
             Person *orderPayer,
             Person *orderReceiver,
             Date createdDate)
    : id(0)
    , deadline(orderDeadline)
    , orderDate(createdDate)
    , item(orderedItem)
    , payer(orderPayer)
    , receiver(orderReceiver)
    , payment(0)
    , status(OrderStatus::Created)
    , attachments() {}

void Order::complete(Item *targetItem) {
    (void)targetItem;
    if (status == OrderStatus::Cancelled) {
        throw OrderException("нельзя завершить отменённый заказ");
    }
    status = OrderStatus::Done;
}

void Order::cancel() {
    if (status == OrderStatus::Done) {
        throw OrderException("нельзя отменить выполненный заказ");
    }
    status = OrderStatus::Cancelled;
}

void Order::attachFile(const AttachedFile &file) {
    if (file.fileName.empty() || file.filePath.empty() || file.sizeBytes <= 0) {
        throw InvalidDataException("некорректные данные файла");
    }
    attachments.push_back(file);
}

void Order::removeAttachment(std::size_t index) {
    if (index >= attachments.size()) {
        throw InvalidDataException("неверный индекс вложения");
    }
    attachments.erase(attachments.begin() + static_cast<long>(index));
}
