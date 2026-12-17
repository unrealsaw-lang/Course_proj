#include "AuthorizationInfo.h"

AuthorizationInfo::AuthorizationInfo(Person *personPtr,
                                     const std::string &newLogin,
                                     const std::string &newPassword)
    : person(personPtr)
    , login(newLogin)
    , password(newPassword) {}

bool AuthorizationInfo::checkDocuments(const std::string &inputLogin,
                                         const std::string &inputPassword) const {
    return login == inputLogin && password == inputPassword;
}