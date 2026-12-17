#pragma once

#include <string>
#include <vector>
#include "Attachment.h"

enum class PageFormat {
    A5 = 0,
    A4 = 1,
    A3 = 2
};

class Item {
private:
    int id;
    std::string title;
    std::string genre;
    int pages;
    int year;
    double customPrice;
    PageFormat pageFormat;
protected:
    std::vector<AttachedFile> attachments;
public:
    Item();
    Item(int id, const std::string& title, const std::string& genre, int pages, int year,
         PageFormat format = PageFormat::A4);
    Item(const std::string& title, const std::string& genre, int pages, int year,
         PageFormat format = PageFormat::A4);
    virtual ~Item() = default;

    void attachFile(const AttachedFile &file) { attachments.push_back(file); }
    bool removeAttachmentAt(std::size_t index) {
        if (index >= attachments.size())return false;
        attachments.erase(attachments.begin() + static_cast<std::ptrdiff_t>(index));
        return true;
    }

    int getId() const { return id; }
    const std::string& getTitle() const { return title; }
    const std::string& getGenre() const { return genre; }
    int getPages() const { return pages; }
    int getYear() const { return year; }
    double getCustomPrice() const { return customPrice; }
    bool hasCustomPrice() const { return customPrice >= 0.0; }
    PageFormat getPageFormat() const { return pageFormat; }

    void setId(int newId) { id = newId; }
    void setTitle(const std::string& newTitle);
    void setGenre(const std::string& newGenre);
    void setPages(int newPages);
    void setYear(int newYear);
    void setCustomPrice(double newPrice);
    void clearCustomPrice() { customPrice = -1.0; }
    void setPageFormat(PageFormat newFormat) { pageFormat = newFormat; }

    static double getFormatMultiplier(PageFormat format);
    double getFormatMultiplier() const { return getFormatMultiplier(pageFormat); }
    static std::string pageFormatToString(PageFormat format);
    static PageFormat pageFormatFromString(const std::string& value);

    const std::vector<AttachedFile>& getAttachments() const { return attachments; }
    void addAttachment(const AttachedFile& file);
    void clearAttachments() { attachments.clear(); }

    virtual double calculatePrice() const = 0;
    virtual std::string getInfo() const = 0;
};
