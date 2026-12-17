// Book.h
#pragma once

#include <string>

#include "Author.h"

class Publisher;
#include "Item.h"

class Book : public Item {
private:
    Author* author;
    Publisher* publisher;

public:
    Book();
    Book(int id, const std::string& title, const std::string& genre, int pages, int year,
         Author* author, Publisher* publisher, PageFormat format = PageFormat::A5);
    Book(const std::string& title, const std::string& genre, int pages, int year,
         Author* author, Publisher* publisher, PageFormat format = PageFormat::A5);
    ~Book() override = default;

    Author* getAuthor() const { return author; }
    Publisher* getPublisher() const { return publisher; }

    void setAuthor(Author* newAuthor);
    void setPublisher(Publisher* newPublisher);

    double calculatePrice() const override;
    std::string getInfo() const override;
};
