// CustomItem.h
#pragma once

#include "Item.h"
#include <string>

class CustomItem : public Item {
private:
    bool colorPrint;
    bool twoSided;
    std::string comment;

public:
    CustomItem();
    CustomItem(int id, const std::string& title, const std::string& genre, int pages, int year,
               bool colorPrint = false, bool twoSided = false, const std::string& comment = "",
               PageFormat format = PageFormat::A4);
    CustomItem(const std::string& title, const std::string& genre, int pages, int year,
               bool colorPrint = false, bool twoSided = false, const std::string& comment = "",
               PageFormat format = PageFormat::A4);
    ~CustomItem() override = default;

    bool isColorPrint() const { return colorPrint; }
    bool isTwoSided() const { return twoSided; }
    const std::string& getComment() const { return comment; }

    void setColorPrint(bool value) { colorPrint = value; }
    void setTwoSided(bool value) { twoSided = value; }
    void setComment(const std::string& value) { comment = value; }

    double calculatePrice() const override;
    std::string getInfo() const override;
};