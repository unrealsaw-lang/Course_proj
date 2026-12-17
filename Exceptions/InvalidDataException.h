#pragma once

#include "PublishingSystemException.h"

class InvalidDataException : public PublishingSystemException {
public:
    explicit InvalidDataException(const std::string &message)
        : PublishingSystemException("Invalid data error: " + message) {}
};