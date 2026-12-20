#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "Attachment.h"

struct Date {
    int year;
    int month;
    int day;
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
    int id;
    Date deadline;
    Date orderDate;
    Item *item;
    Person *payer;
    Person *receiver;
    double payment;
    OrderStatus status = OrderStatus::Created;
    std::vector<AttachedFile> attachments;
};
