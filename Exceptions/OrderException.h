#pragma once

#include "PublishingSystemException.h"

class OrderException : public PublishingSystemException {
public:
    explicit OrderException(const std::string &message)
        : PublishingSystemException("Order error: " + message) {}
};