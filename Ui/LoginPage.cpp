#include "Ui/LoginPage.h"
#include "ui_LoginPage.h"

#include <QComboBox>
#include <QDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QStringLiteral>
#include <QTimer>
#include <QVBoxLayout>

#include "Admin.h"
#include "Author.h"
#include "Client.h"
#include "PublishingSystemException.h"
#include "Ui/AdminPage.h"
#include "Ui/AuthorPage.h"
#include "Ui/UserPage.h"

login::login(Publisher &publisher, QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::login)
    , m_publisher(publisher) {
    ui->setupUi(this);

    configureWindowState();
    loadUsers();
    bindSignals();
}

login::~login() {
    delete ui;
}

void login::configureWindowState() {
    Qt::WindowFlags flags = windowFlags();
    flags &= ~Qt::WindowMaximizeButtonHint;
    setWindowFlags(flags);
    setFixedSize(size());
}

void login::bindSignals() {
    if (ui->pushButton != nullptr) {
        ui->pushButton->setAutoDefault(true);
        ui->pushButton->setDefault(true);
        connect(ui->pushButton, &QPushButton::clicked, this, [this]() {
            attemptLogin();
        });
    }

    if (ui->lineEdit != nullptr) {
        connect(ui->lineEdit, &QLineEdit::returnPressed, this, [this]() {
            attemptLogin();
        });
    }

    if (ui->lineEdit_2 != nullptr) {
        connect(ui->lineEdit_2, &QLineEdit::returnPressed, this, [this]() {
            attemptLogin();
        });
    }

    if (ui->registerButton != nullptr) {
        connect(ui->registerButton, &QPushButton::clicked, this, [this]() {
            showRegistrationDialog();
        });
    }
}

void login::loadUsers() {
    m_userStorage.loadUsers(m_publisher);
}

void login::attemptLogin() {
    std::string loginStr;
    if (ui->lineEdit != nullptr) {
        loginStr = ui->lineEdit->text().trimmed().toStdString();
    }

    std::string passStr;
    if (ui->lineEdit_2 != nullptr) {
        passStr = ui->lineEdit_2->text().toStdString();
    }

    Person *matched = nullptr;
    try {
        matched = m_publisher.login(loginStr, passStr);
    } catch (const PublishingSystemException &ex) {
        if (ui->lineEdit_2 != nullptr) {
            ui->lineEdit_2->clear();
        }
        QMessageBox::warning(
            this,
            QStringLiteral("Авторизация"),
            QString::fromStdString(ex.what())
            );
        return;
    }

    if (matched == nullptr) {
        if (ui->lineEdit_2 != nullptr) {
            ui->lineEdit_2->clear();
        }
        QMessageBox::warning(
            this,
            QStringLiteral("Авторизация"),
            QStringLiteral("Неверный логин или пароль")
            );
        return;
    }

    if (deactivatedIds().contains(matched->getId())) {
        if (ui->lineEdit_2 != nullptr) {
            ui->lineEdit_2->clear();
        }
        QMessageBox::warning(
            this,
            QStringLiteral("Доступ ограничен"),
            QStringLiteral("Учётная запись деактивирована администратором!")
            );
        return;
    }

    openRoleWindow(matched);
}

QSet<int> &login::deactivatedIds() {
    static QSet<int> ids;
    return ids;
}

void login::openRoleWindow(Person *matched) {
    if (matched == nullptr) {
        return;
    }

    if (auto *admin = dynamic_cast<Admin *>(matched)) {
        auto *win = new AdminWindow(m_publisher, admin);
        win->show();
    } else if (auto *author = dynamic_cast<Author *>(matched)) {
        auto *win = new AuthorWindow(m_publisher, author);
        win->show();
    } else if (auto *client = dynamic_cast<Client *>(matched)) {
        auto *win = new MainWindow(m_publisher, client);
        win->show();
    } else {
        return;
    }

    close();
}


void login::registerAccount(
    Publisher::AccountRole role,
    const QString &userLogin,
    const QString &password,
    const QString &displayName,
    const QString &firstName,
    const QString &lastName,
    const QString &userAddress,
    QWidget *dialogParent
    ) {
    try {
        const std::string cleanLogin = userLogin.trimmed().toStdString();
        const std::string cleanPassword = password.toStdString();
        const std::string cleanDisplayName = displayName.trimmed().toStdString();
        const std::string cleanFirstName = firstName.trimmed().toStdString();
        const std::string cleanLastName = lastName.trimmed().toStdString();
        const std::string cleanAddress = userAddress.trimmed().toStdString();

        RegisterUserRequest req;
        req.role = role;
        req.login = cleanLogin;
        req.password = cleanPassword;
        req.name = cleanDisplayName;
        req.firstName = cleanFirstName;
        req.lastName = cleanLastName;
        req.address = cleanAddress;

        Person *created = m_publisher.registerUserAccount(req);

        StoredUser user;
        user.role = role;
        user.login = cleanLogin;
        user.password = cleanPassword;
        user.displayName = cleanDisplayName;
        user.firstName = cleanFirstName;
        user.lastName = cleanLastName;
        user.address = cleanAddress;
        m_userStorage.saveUser(user);

        QMessageBox::information(
            dialogParent,
            QStringLiteral("Регистрация"),
            QStringLiteral("Аккаунт успешно создан")
            );
        if (auto *dlg = qobject_cast<QDialog *>(dialogParent)) {
            dlg->accept();
        }
        openRoleWindow(created);
    } catch (const PublishingSystemException &ex) {
        QMessageBox::warning(
            dialogParent,
            QStringLiteral("Ошибка регистрации"),
            QString::fromStdString(ex.what())
            );
    }
}

void login::showRegistrationDialog() {
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Регистрация"));

    auto *mainLay = new QVBoxLayout(&dlg);
    auto *form = new QFormLayout();

    auto *roleCombo = new QComboBox(&dlg);
    roleCombo->addItem(QStringLiteral("Пользователь"), static_cast<int>(Publisher::AccountRole::Client));
    roleCombo->addItem(QStringLiteral("Автор"), static_cast<int>(Publisher::AccountRole::Author));

    auto *loginEdit = new QLineEdit(&dlg);
    loginEdit->setPlaceholderText(QStringLiteral("Обязательное поле"));
    if (ui->lineEdit != nullptr && !ui->lineEdit->text().trimmed().isEmpty()) {
        loginEdit->setText(ui->lineEdit->text().trimmed());
    }

    auto *passEdit = new QLineEdit(&dlg);
    passEdit->setEchoMode(QLineEdit::Password);
    passEdit->setPlaceholderText(QStringLiteral("Обязательное поле"));

    auto *nameEdit = new QLineEdit(&dlg);
    nameEdit->setPlaceholderText(QStringLiteral("Обязательное поле"));

    auto *firstNameEdit = new QLineEdit(&dlg);
    firstNameEdit->setPlaceholderText(QStringLiteral("Необязательное поле"));

    auto *lastNameEdit = new QLineEdit(&dlg);
    lastNameEdit->setPlaceholderText(QStringLiteral("Необязательное поле"));

    auto *addressEdit = new QLineEdit(&dlg);
    addressEdit->setPlaceholderText(QStringLiteral("Необязательное поле"));

    form->addRow(QStringLiteral("Роль:"), roleCombo);
    form->addRow(QStringLiteral("Логин:"), loginEdit);
    form->addRow(QStringLiteral("Пароль:"), passEdit);
    form->addRow(QStringLiteral("Имя:"), nameEdit);
    form->addRow(QStringLiteral("Фамилия:"), firstNameEdit);
    form->addRow(QStringLiteral("Отчество:"), lastNameEdit);
    form->addRow(QStringLiteral("Адрес:"), addressEdit);
    mainLay->addLayout(form);

    const auto toggleAddressField = [roleCombo, addressEdit]() {
        const auto selectedRole = static_cast<Publisher::AccountRole>(roleCombo->currentData().toInt());
        addressEdit->setEnabled(selectedRole == Publisher::AccountRole::Client);
    };
    toggleAddressField();
    connect(roleCombo, &QComboBox::currentIndexChanged, &dlg, toggleAddressField);

    auto *btnRow = new QHBoxLayout();
    auto *btnCancel = new QPushButton(QStringLiteral("Отмена"), &dlg);
    auto *btnCreate = new QPushButton(QStringLiteral("Создать аккаунт"), &dlg);
    btnRow->addStretch();
    btnRow->addWidget(btnCancel);
    btnRow->addWidget(btnCreate);
    mainLay->addLayout(btnRow);

    connect(btnCancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(btnCreate, &QPushButton::clicked, &dlg, [this, &dlg, roleCombo, loginEdit, passEdit, nameEdit, firstNameEdit, lastNameEdit, addressEdit]() {
        const auto role = static_cast<Publisher::AccountRole>(roleCombo->currentData().toInt());
        registerAccount(
            role,
            loginEdit->text(),
            passEdit->text(),
            nameEdit->text(),
            firstNameEdit->text(),
            lastNameEdit->text(),
            addressEdit->text(),
            &dlg
            );
    });

    dlg.exec();
}
