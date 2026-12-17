#include "Author.h"

#include "Item.h"
#include "InvalidDataException.h"

namespace {

constexpr int kMinValidId = 0;

} // namespace

Author::Author(const std::string &n,
               const std::string &fName,
               const std::string &lName,
               const std::string &em,
               const std::string &ph,
               const std::string &bio)
    : Person(n, fName, lName, em, ph)
    , biography(bio)
    , works() {}

Item *Author::findWorkById(int workId) const {
    return works.findById(workId);
}

void Author::addWork(Item *workPtr) {
    if (workPtr == nullptr) {
        throw InvalidDataException("work pointer is null");
    }
    if (!works.add(workPtr)) {
        return;
    }
    if (workPtr->getId() > kMinValidId) {
        works.reindex();
    }
}

void Author::removeWork(Item *workPtr) {
    if (workPtr == nullptr) {
        throw InvalidDataException("work pointer is null");
    }
    works.remove(workPtr);
}
