#pragma once

#include "PublishingSystemException.h"

class NotFoundException : public PublishingSystemException {
public:
    explicit NotFoundException(const std::string &message)
        : PublishingSystemException("Object not found: " + message) {}
};