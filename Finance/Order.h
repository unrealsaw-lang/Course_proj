#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "Attachment.h"

struct Date {
    int year = 0;
    int month = 0;
    int day = 0;
};

enum class OrderStatus {
    Created = 0,
    Paid = 1,
    Done = 2,
    Cancelled = 3
};

class Item;
class Person;

class Order {
public:
    Order(Date deadline, Item *item, Person *payer, Person *receiver, Date orderDate);
    ~Order() = default;

    int getId() const { return id; }
    void setId(int newId) { id = newId; }
    void setReceiver(Person *newReceiver) { receiver = newReceiver; }

    Date getDeadline() const { return deadline; }
    Date getOrderDate() const { return orderDate; }
    Item *getItem() const { return item; }
    Person *getPayer() const { return payer; }
    Person *getReceiver() const { return receiver; }
    double getPayment() const { return payment; }
    OrderStatus getStatus() const { return status; }
    const std::vector<AttachedFile> &getAttachments() const { return attachments; }

    void setPayment(double amount) { payment = amount; }
    void setStatus(OrderStatus newStatus) { status = newStatus; }

    void complete(Item *targetItem);
    void cancel();
    void attachFile(const AttachedFile &file);
    void removeAttachment(std::size_t index);

private:
    int id = 0;
    Date deadline;
    Date orderDate;
    Item *item = nullptr;
    Person *payer = nullptr;
    Person *receiver = nullptr;
    double payment = 0;
    OrderStatus status = OrderStatus::Created;
    std::vector<AttachedFile> attachments;
};
