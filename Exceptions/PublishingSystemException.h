#pragma once

#include <stdexcept>
#include <string>

class PublishingSystemException : public std::runtime_error {
public:
    explicit PublishingSystemException(const std::string &message)
        : std::runtime_error("[PUBLISHING SYSTEM ERROR]: " + message) {}

    ~PublishingSystemException() override = default;
};