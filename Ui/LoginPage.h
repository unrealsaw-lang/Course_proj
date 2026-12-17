// login.h
#pragma once

#include <QSet>
#include <QString>
#include <QWidget>

#include "Publisher.h"
#include "UserStorage.h"

namespace Ui {
class login;
}

class Person;

class login : public QWidget {
    Q_OBJECT

public:
    explicit login(Publisher &publisher, QWidget *parent = nullptr);
    ~login() override;

    static QSet<int> &deactivatedIds();

private:
    void configureWindowState();
    void bindSignals();
    void loadUsers();
    void attemptLogin();
    void openRoleWindow(Person *matched);
    void showRegistrationDialog();
    void registerAccount(
        Publisher::AccountRole role,
        const QString &userLogin,
        const QString &password,
        const QString &displayName,
        const QString &firstName,
        const QString &lastName,
        const QString &userAddress,
        QWidget *dialogParent
        );

    Ui::login *ui = nullptr;
    Publisher &m_publisher;
    UserStorage m_userStorage;
};
