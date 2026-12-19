#pragma once

#include <string>
#include <vector>

#include "Attachment.h"
#include "Item.h"
#include "Storage.h"

class Author;
class Publisher;

struct StoredWork {
    int id = 0;
    std::string type;
    std::string title;
    std::string genre;
    int pages = 1;
    int year = 2026;
    int volumes = 1;
    int issue = 1;
    double price = -1.0;
    PageFormat pageFormat = PageFormat::A4;
    std::string authorLogin;
    std::vector<AttachedFile> attachments;
};

class WorkStorage : public Storage {
public:
    WorkStorage() = default;

    static std::string getWorksFilePath();
    bool saveWork(const StoredWork &work);
    bool removeWork(int workId, const std::string &title = "");
    std::vector<StoredWork> loadAllWorks();
    void loadWorks(Publisher &publisher);
    void syncFromPublisher(const Publisher &publisher);
};