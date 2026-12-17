// Author.h
#pragma once

#include <string>
#include <vector>
#include "Collection.h"
#include "Person.h"

class Item;

class Author : public Person {
public:
    Author(const std::string &name,
           const std::string &firstName,
           const std::string &lastName,
           const std::string &email,
           const std::string &phone,
           const std::string &bio);
    ~Author() override = default;

    const std::vector<Item *> &getWorks() const { return works.items(); }
    int getWorksCount() const { return static_cast<int>(works.size()); }
    const std::string &getBiography() const { return biography; }
    Item *findWorkById(int workId) const;

    void setBiography(const std::string &newBiography) { biography = newBiography; }

    void addWork(Item *workPtr);
    void removeWork(Item *workPtr);

private:
    std::string biography;
    Collection<Item *> works;
};