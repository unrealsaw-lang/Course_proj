#pragma once

#include <string>
#include "Publisher.h"

class Author;
class Item;

class WorkStorage {
public:
    explicit WorkStorage(std::string dbPath = "publishing_system.sqlite");

    bool init();
    bool saveWork(const Author &author, const Item &item);
    bool deleteWork(const std::string &authorLogin, const std::string &title, int year);
    int loadWorks(Publisher &publisher);

private:
    std::string m_dbPath;
};