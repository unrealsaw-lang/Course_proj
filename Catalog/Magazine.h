// Magazine.h
#pragma once

#include <string>

class Publisher;
#include "Item.h"

class Magazine : public Item {
private:
    int issue;
    Publisher* publisher;

public:
    Magazine();
    Magazine(int id, const std::string& title, const std::string& genre, int pages, int year,
             int issue, Publisher* publisher, PageFormat format = PageFormat::A4);
    Magazine(const std::string& title, const std::string& genre, int pages, int year,
             int issue, Publisher* publisher, PageFormat format = PageFormat::A4);
    ~Magazine() override = default;

    int getIssue() const { return issue; }
    Publisher* getPublisher() const { return publisher; }

    void setIssue(int newIssue);
    void setPublisher(Publisher* newPublisher);

    double calculatePrice() const override;
    std::string getInfo() const override;
};