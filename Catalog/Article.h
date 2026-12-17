#pragma once

#include "Item.h"
#include "Author.h"
#include <string>

class Article : public Item {
private:
    Author* author;
    int volumes;

public:
    Article();
    Article(int id, const std::string& title, const std::string& genre, int pages, int year,
            Author* author, int volumes, PageFormat format = PageFormat::A5);
    Article(const std::string& title, const std::string& genre, int pages, int year,
            Author* author, int volumes, PageFormat format = PageFormat::A5);
    ~Article() override = default;

    Author* getAuthor() const { return author; }
    int getVolumes() const { return volumes; }

    void setAuthor(Author* newAuthor);
    void setVolumes(int newVolumes);

    double calculatePrice() const override;
    std::string getInfo() const override;
};
