#pragma once

#include "PublishingSystemException.h"

class AuthException : public PublishingSystemException {
public:
    explicit AuthException(const std::string &message) : PublishingSystemException("Ошибка аутентификации: " + message) {}
};
