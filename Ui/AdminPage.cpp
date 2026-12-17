#include "Ui/AdminPage.h"
#include "ui_AdminPage.h"
#include "UserStorage.h"

#include <array>
#include <map>
#include <unordered_map>

#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDialog>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStringLiteral>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>
#include <QVBoxLayout>

#include "Admin.h"
#include "Article.h"
#include "Author.h"
#include "AuthorizationInfo.h"
#include "Book.h"
#include "Client.h"
#include "Collection.h"
#include "CustomItem.h"
#include "FileManager.h"
#include "Magazine.h"
#include "Order.h"
#include "PublishingSystemException.h"
#include "Ui/LoginPage.h"

namespace {

constexpr std::size_t kExecutionStageCount = 3;
constexpr int kProfileRowsCount = 5;
constexpr int kProfileLabelColumn = 0;
constexpr int kProfileValueColumn = 1;

enum class AdminTabIndex : int {
    Execution = 0,
    Catalog = 1,
    Users = 2,
    Profile = 3
};

enum class AdminProfileRow : int {
    Login = 0,
    Password = 1,
    Name = 2,
    FirstName = 3,
    LastName = 4
};

const QString kPasswordMask = QStringLiteral("********");

void fitTable(QTableWidget *table) {
    if (table == nullptr) {
        return;
    }
    table->resizeColumnsToContents();
    table->resizeRowsToContents();
    if (table->horizontalHeader() != nullptr) {
        table->horizontalHeader()->setStretchLastSection(true);
    }
}

} // namespace

AdminWindow::AdminWindow(Publisher &publisher, Admin *admin, QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::AdminWindow)
    , m_publisher(publisher)
    , m_admin(admin) {
    ui->setupUi(this);

    prepareProfileCells();
    applyRolePermissions();
    bindSignals();
    switchPage(static_cast<int>(AdminTabIndex::Execution));

    refreshOrders();
    loadStages();
    refreshUsers();
    refreshCatalog();
    refreshProfile();
}

AdminWindow::~AdminWindow() {
    delete ui;
}

void AdminWindow::prepareProfileCells() {
    if (ui->profileTable == nullptr) {
        return;
    }

    for (int r = 0; r < kProfileRowsCount; ++r) {
        if (ui->profileTable->item(r, kProfileLabelColumn) == nullptr) {
            ui->profileTable->setItem(r, kProfileLabelColumn, new QTableWidgetItem());
        }
        Qt::ItemFlags labelFlags = ui->profileTable->item(r, kProfileLabelColumn)->flags();
        labelFlags &= ~Qt::ItemIsEditable;
        ui->profileTable->item(r, kProfileLabelColumn)->setFlags(labelFlags);

        if (ui->profileTable->item(r, kProfileValueColumn) == nullptr) {
            ui->profileTable->setItem(r, kProfileValueColumn, new QTableWidgetItem());
        }
    }
}

void AdminWindow::applyRolePermissions() {
    const bool isChief = (m_admin != nullptr && m_admin->isChief());
    if (ui->roleBadgeLabel != nullptr) {
        if (isChief) {
            ui->roleBadgeLabel->setText(QStringLiteral("Роль: Главный администратор"));
        } else {
            ui->roleBadgeLabel->setText(QStringLiteral("Роль: Администратор"));
        }
    }
    if (ui->btnAddAdmin != nullptr) {
        ui->btnAddAdmin->setVisible(isChief);
        ui->btnAddAdmin->setEnabled(isChief);
    }
    if (ui->btnDeleteAccount != nullptr && isChief) {
        ui->btnDeleteAccount->setVisible(false);
    }
}

void AdminWindow::switchPage(int pageIndex) {
    const std::array<QPushButton *, 4> navButtons{
        ui->btnExecution,
        ui->btnCatalog,
        ui->btnUsers,
        ui->btnProfile
    };

    for (std::size_t i = 0; i < navButtons.size(); ++i) {
        if (navButtons[i] != nullptr) {
            navButtons[i]->setChecked(static_cast<int>(i) == pageIndex);
        }
    }

    if (ui->m_stack != nullptr && pageIndex >= 0 && pageIndex < ui->m_stack->count()) {
        ui->m_stack->setCurrentIndex(pageIndex);
    }

    if (pageIndex == static_cast<int>(AdminTabIndex::Execution)) {
        refreshOrders();
        loadStages();
    } else if (pageIndex == static_cast<int>(AdminTabIndex::Catalog)) {
        QString filter;
        if (ui->catalogSearch != nullptr) {
            filter = ui->catalogSearch->text();
        }
        refreshCatalog(filter);
    } else if (pageIndex == static_cast<int>(AdminTabIndex::Users)) {
        refreshUsers();
    } else if (pageIndex == static_cast<int>(AdminTabIndex::Profile)) {
        refreshProfile();
    }
}

void AdminWindow::bindSignals() {
    connect(ui->btnExecution, &QPushButton::clicked, this, [this]() {
        switchPage(static_cast<int>(AdminTabIndex::Execution));
    });
    connect(ui->btnCatalog, &QPushButton::clicked, this, [this]() {
        switchPage(static_cast<int>(AdminTabIndex::Catalog));
    });
    connect(ui->btnUsers, &QPushButton::clicked, this, [this]() {
        switchPage(static_cast<int>(AdminTabIndex::Users));
    });
    connect(ui->btnProfile, &QPushButton::clicked, this, [this]() {
        switchPage(static_cast<int>(AdminTabIndex::Profile));
    });

    connect(ui->btnLogout, &QPushButton::clicked, this, [this]() {
        auto *loginWin = new login(m_publisher);
        loginWin->show();
        hide();
        QTimer::singleShot(0, this, [this]() { deleteLater(); });
    });

    connect(ui->execOrdersTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        if (ui->execOrdersTable == nullptr) {
            return;
        }
        QTableWidgetItem *numItem = ui->execOrdersTable->item(row, 0);
        if (numItem != nullptr) {
            Order *ord = m_numToOrderMap.value(numItem->text().toInt(), nullptr);
            if (ord != nullptr) {
                showOrderDialog(ord);
            }
        }
    });

    connect(ui->execOrdersTable, &QTableWidget::currentCellChanged, this, [this](int, int, int, int) {
        loadStages();
    });

    connect(ui->openExecAttachmentButton, &QPushButton::clicked, this, [this]() {
        openSelectedOrderAttachment();
    });

    connect(ui->saveStagesButton, &QPushButton::clicked, this, [this]() {
        Order *ord = selectedOrder();
        if (ord == nullptr) {
            QMessageBox::information(this, QStringLiteral("Заказы"), QStringLiteral("Выберите заказ в таблице"));
            return;
        }
        saveStages(ord->getId());
        QMessageBox::information(this, QStringLiteral("Заказы"), QStringLiteral("Прогресс по этапам сохранён"));
    });

    connect(ui->completeOrderButton, &QPushButton::clicked, this, [this]() {
        completeSelectedOrder();
    });

    connect(ui->catalogSearch, &QLineEdit::textChanged, this, [this](const QString &txt) {
        refreshCatalog(txt);
    });

    if (ui->btnAddMagazine != nullptr) {
        connect(ui->btnAddMagazine, &QPushButton::clicked, this, [this]() {
            showAddMagazineDialog();
        });
    }

    if (ui->btnMonthlyReport != nullptr) {
        connect(ui->btnMonthlyReport, &QPushButton::clicked, this, [this]() {
            showMonthlyReportDialog();
        });
    }

    connect(ui->btnEdit, &QPushButton::clicked, this, [this]() {
        beginProfileEdit();
    });
    connect(ui->btnSave, &QPushButton::clicked, this, [this]() {
        saveProfileChanges();
    });
    connect(ui->btnDeleteAccount, &QPushButton::clicked, this, [this]() {
        showAccountDialog();
    });

    if (ui->btnAddAdmin != nullptr) {
        connect(ui->btnAddAdmin, &QPushButton::clicked, this, [this]() {
            showAddAdminDialog();
        });
    }
}

bool AdminWindow::confirmAction(QWidget *parent, const QString &title, const QString &text) {
    QMessageBox box(QMessageBox::Question, title, text, QMessageBox::NoButton, parent);
    QPushButton *btnYes = box.addButton(QStringLiteral("Да"), QMessageBox::AcceptRole);
    box.addButton(QStringLiteral("Нет"), QMessageBox::RejectRole);
    box.exec();
    return box.clickedButton() == btnYes;
}

QString AdminWindow::formatDate(const Date &d) {
    constexpr int kDayMonthWidth = 2;
    constexpr int kDecimalBase = 10;
    return QStringLiteral("%1.%2.%3")
        .arg(d.day, kDayMonthWidth, kDecimalBase, QChar('0'))
        .arg(d.month, kDayMonthWidth, kDecimalBase, QChar('0'))
        .arg(d.year);
}

QString AdminWindow::formatItemInfo(const Item *itemPtr) {
    if (itemPtr == nullptr) {
        return QStringLiteral("Нет данных об издании");
    }

    QStringList lines{
        QStringLiteral("Тип: %1").arg(itemTypeLabel(itemPtr)),
        QStringLiteral("Название: %1").arg(QString::fromStdString(itemPtr->getTitle()))
    };

    if (const auto *mag = dynamic_cast<const Magazine *>(itemPtr)) {
        lines << QStringLiteral("Тематика: %1").arg(QString::fromStdString(mag->getGenre()))
              << QStringLiteral("Номер выпуска: %1").arg(mag->getIssue())
              << QStringLiteral("Число страниц: %1").arg(mag->getPages())
              << QStringLiteral("Год издания: %1").arg(mag->getYear());
    } else if (dynamic_cast<const Book *>(itemPtr) != nullptr) {
        lines << QStringLiteral("Тематика: %1").arg(QString::fromStdString(itemPtr->getGenre()))
              << QStringLiteral("Число страниц: %1").arg(itemPtr->getPages())
              << QStringLiteral("Год издания: %1").arg(itemPtr->getYear());
    } else if (const auto *art = dynamic_cast<const Article *>(itemPtr)) {
        lines << QStringLiteral("Тематика: %1").arg(QString::fromStdString(art->getGenre()))
              << QStringLiteral("Год публикации: %1").arg(art->getYear())
              << QStringLiteral("Число томов: %1").arg(art->getVolumes());
    } else if (const auto *custom = dynamic_cast<const CustomItem *>(itemPtr)) {
        QString colorText = QStringLiteral("Нет");
        if (custom->isColorPrint()) {
            colorText = QStringLiteral("Да");
        }
        QString twoSidedText = QStringLiteral("Нет");
        if (custom->isTwoSided()) {
            twoSidedText = QStringLiteral("Да");
        }
        lines << QStringLiteral("Число страниц: %1").arg(custom->getPages())
              << QStringLiteral("Цветная печать: %1").arg(colorText)
              << QStringLiteral("Двусторонняя печать: %1").arg(twoSidedText);
        const QString note = QString::fromStdString(custom->getComment());
        if (!note.isEmpty()) {
            lines << QStringLiteral("Примечание: %1").arg(note);
        }
    }

    lines << QStringLiteral("Стоимость: %1 BYN").arg(QString::number(itemPtr->calculatePrice(), 'f', 2));
    return lines.join(QStringLiteral("\n"));
}

void AdminWindow::registerOrderNum(Order *ord) {
    if (ord == nullptr) {
        return;
    }
    if (!m_orderNumMap.contains(ord->getId())) {
        const int num = m_nextOrderNum++;
        m_orderNumMap.insert(ord->getId(), num);
        m_numToOrderMap.insert(num, ord);
    }
}

int AdminWindow::registerPersonNum(Person *p) {
    if (p == nullptr) {
        return 0;
    }
    if (!m_personNumMap.contains(p->getId())) {
        m_personNumMap.insert(p->getId(), m_nextPersonNum++);
    }
    return m_personNumMap.value(p->getId());
}

Order *AdminWindow::selectedOrder() const {
    if (ui->execOrdersTable == nullptr) {
        return nullptr;
    }
    const int row = ui->execOrdersTable->currentRow();
    if (row < 0) {
        return nullptr;
    }
    QTableWidgetItem *numItem = ui->execOrdersTable->item(row, 0);
    if (numItem == nullptr) {
        return nullptr;
    }
    return m_numToOrderMap.value(numItem->text().toInt(), nullptr);
}

QString AdminWindow::statusLabel(OrderStatus st) {
    const std::unordered_map<int, QString> labels{
        {static_cast<int>(OrderStatus::Created), QStringLiteral("Создан")},
        {static_cast<int>(OrderStatus::Paid), QStringLiteral("Оплачен")},
        {static_cast<int>(OrderStatus::Done), QStringLiteral("Выполнен")},
        {static_cast<int>(OrderStatus::Cancelled), QStringLiteral("Отменён")}
    };
    const auto it = labels.find(static_cast<int>(st));
    if (it == labels.end()) {
        return QStringLiteral("Неизвестно");
    }
    return it->second;
}

QString AdminWindow::itemTypeLabel(const Item *itemPtr) {
    if (itemPtr == nullptr) {
        return QStringLiteral("Индивидуальный");
    }
    if (dynamic_cast<const Book *>(itemPtr) != nullptr) {
        return QStringLiteral("Книга");
    }
    if (dynamic_cast<const Article *>(itemPtr) != nullptr) {
        return QStringLiteral("Статья");
    }
    if (dynamic_cast<const Magazine *>(itemPtr) != nullptr) {
        return QStringLiteral("Журнал");
    }
    return QStringLiteral("Индивидуальный");
}

void AdminWindow::openSelectedOrderAttachment() {
    if (ui->execAttachmentsList == nullptr) {
        return;
    }
    QListWidgetItem *cur = ui->execAttachmentsList->currentItem();
    if (cur == nullptr) {
        QMessageBox::information(this, QStringLiteral("Вложения"), QStringLiteral("Выберите файл в списке"));
        return;
    }
    const QString filePath = cur->data(Qt::UserRole).toString();
    if (filePath.isEmpty()) {
        return;
    }
    try {
        AttachmentManager::openFile(filePath);
    } catch (const PublishingSystemException &ex) {
        QMessageBox::warning(this, QStringLiteral("Вложения"), QString::fromStdString(ex.what()));
    }
}

void AdminWindow::completeSelectedOrder() {
    Order *ord = selectedOrder();
    if (ord == nullptr) {
        QMessageBox::information(this, QStringLiteral("Заказы"), QStringLiteral("Выберите заказ в таблице"));
        return;
    }

    const int num = m_orderNumMap.value(ord->getId());
    saveStages(ord->getId());

    const bool allStagesDone = (ui->execStage1Check != nullptr && ui->execStage1Check->isChecked())
                               && (ui->execStage2Check != nullptr && ui->execStage2Check->isChecked())
                               && (ui->execStage3Check != nullptr && ui->execStage3Check->isChecked());

    if (!allStagesDone) {
        QMessageBox::warning(
            this,
            QStringLiteral("Заказы"),
            QStringLiteral("Для завершения заказа должны быть выполнены все 3 этапа")
            );
        return;
    }

    try {
        m_publisher.completeOrder(ord->getId(), m_admin);
        m_stageStates.remove(ord->getId());
        refreshOrders();
        loadStages();
        QMessageBox::information(this, QStringLiteral("Заказы"), QStringLiteral("Заказ №%1 выполнен").arg(num));
    } catch (const PublishingSystemException &ex) {
        QMessageBox::warning(this, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
    }
}

void AdminWindow::cancelOrderById(int orderId) {
    if (!confirmAction(this, QStringLiteral("Отмена заказа"), QStringLiteral("Вы уверены? Это действие нельзя отменить"))) {
        return;
    }
    try {
        m_publisher.cancelOrder(orderId, m_admin);
        refreshOrders();
        loadStages();
        QMessageBox::information(this, QStringLiteral("Заказы"), QStringLiteral("Заказ отменён"));
    } catch (const PublishingSystemException &ex) {
        QMessageBox::warning(this, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
    }
}

void AdminWindow::beginProfileEdit() {
    if (m_admin == nullptr || m_admin->getAuth() == nullptr || ui->profileTable == nullptr) {
        return;
    }
    QTableWidgetItem *passItem = ui->profileTable->item(
        static_cast<int>(AdminProfileRow::Password),
        kProfileValueColumn
        );
    if (passItem != nullptr) {
        passItem->setText(QString::fromStdString(m_admin->getAuth()->getPassword()));
    }
    ui->profileTable->setEditTriggers(
        QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed
        );
    ui->profileTable->setCurrentCell(0, kProfileValueColumn);
    ui->profileTable->editItem(ui->profileTable->item(0, kProfileValueColumn));
}

void AdminWindow::saveProfileChanges() {
    if (m_admin == nullptr || ui->profileTable == nullptr) {
        return;
    }

    const auto readRow = [this](AdminProfileRow row) -> QString {
        QTableWidgetItem *item = ui->profileTable->item(static_cast<int>(row), kProfileValueColumn);
        if (item == nullptr) {
            return QString();
        }
        return item->text().trimmed();
    };

    try {
        const QString newLogin = readRow(AdminProfileRow::Login);
        const QString newPass = readRow(AdminProfileRow::Password);
        if (m_admin->getAuth() != nullptr) {
            if (!newLogin.isEmpty()) {
                m_admin->getAuth()->setLogin(newLogin.toStdString());
            }
            if (!newPass.isEmpty() && newPass != kPasswordMask) {
                m_admin->getAuth()->setPassword(newPass.toStdString());
            }
        }
        const QString newName = readRow(AdminProfileRow::Name);
        if (!newName.isEmpty()) {
            m_admin->setName(newName.toStdString());
        }
        m_admin->setFirstName(readRow(AdminProfileRow::FirstName).toStdString());
        m_admin->setLastName(readRow(AdminProfileRow::LastName).toStdString());
    } catch (const PublishingSystemException &ex) {
        QMessageBox::warning(this, QStringLiteral("Ошибка сохранения"), QString::fromStdString(ex.what()));
        return;
    }

    ui->profileTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    QTableWidgetItem *passItem = ui->profileTable->item(
        static_cast<int>(AdminProfileRow::Password),
        kProfileValueColumn
        );
    if (passItem != nullptr) {
        passItem->setText(kPasswordMask);
    }
    FileManager::logInfo("PROFILE", "Обновлён профиль администратора ID=" + std::to_string(m_admin->getId()));
    QMessageBox::information(this, QStringLiteral("Сохранено"), QStringLiteral("Данные администратора обновлены"));
}

void AdminWindow::deleteCurrentAdminAccount() {
    if (m_admin == nullptr) {
        return;
    }
    try {
        m_publisher.removePerson(m_admin->getId());
    } catch (const PublishingSystemException &ex) {
        QMessageBox::warning(this, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
        return;
    }
    m_admin = nullptr;
    auto *loginWin = new login(m_publisher);
    loginWin->show();
    hide();
    QTimer::singleShot(0, this, [this]() { deleteLater(); });
}

void AdminWindow::toggleUserStatus(int personId) {
    Person *target = m_publisher.findPerson(personId);
    if (target == nullptr) {
        return;
    }
    if (dynamic_cast<Admin *>(target) != nullptr) {
        QMessageBox::warning(this, QStringLiteral("Ограничение доступа"), QStringLiteral("Нельзя деактивировать администратора"));
        return;
    }

    auto &deactivated = login::deactivatedIds();
    if (deactivated.contains(personId)) {
        if (!confirmAction(this, QStringLiteral("Активация"), QStringLiteral("Активировать учётную запись пользователя?"))) {
            return;
        }
        deactivated.remove(personId);
        FileManager::logInfo("USERS", "Активирована учётная запись ID=" + std::to_string(personId));
        refreshUsers();
        QMessageBox::information(this, QStringLiteral("Пользователи"), QStringLiteral("Учётная запись активирована"));
    } else {
        if (!confirmAction(this, QStringLiteral("Деактивация"), QStringLiteral("Деактивировать учётную запись пользователя?"))) {
            return;
        }
        deactivated.insert(personId);
        FileManager::logInfo("USERS", "Деактивирована учётная запись ID=" + std::to_string(personId));
        refreshUsers();
        QMessageBox::information(this, QStringLiteral("Пользователи"), QStringLiteral("Учётная запись деактивирована"));
    }
}

void AdminWindow::showAccountDialog() {
    if (m_admin == nullptr) {
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Управление аккаунтом"));
    auto *lay = new QVBoxLayout(&dlg);

    auto *hint = new QLabel(
        QStringLiteral("Удаление аккаунта удалит учётную запись без возможности восстановления"),
        &dlg
        );
    hint->setWordWrap(true);
    lay->addWidget(hint);

    auto *btnDel = new QPushButton(QStringLiteral("Удалить аккаунт"), &dlg);
    lay->addWidget(btnDel);

    connect(btnDel, &QPushButton::clicked, &dlg, [this, &dlg]() {
        if (!confirmAction(&dlg, QStringLiteral("Удаление учётной записи"), QStringLiteral("Вы уверены? Это действие нельзя отменить"))) {
            return;
        }
        dlg.accept();
        deleteCurrentAdminAccount();
    });

    dlg.exec();
}

void AdminWindow::showOrderDialog(Order *ord) {
    if (ord == nullptr) {
        return;
    }
    registerOrderNum(ord);
    const int num = m_orderNumMap.value(ord->getId());

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Информация о заказе №%1").arg(num));
    auto *lay = new QVBoxLayout(&dlg);

    auto *box = new QPlainTextEdit(&dlg);
    box->setReadOnly(true);

    const Item *it = ord->getItem();
    const Person *cl = ord->getPayer();

    QString itemTitle = QStringLiteral("-");
    if (it != nullptr) {
        itemTitle = QString::fromStdString(it->getTitle());
    }

    QString clientInfo = QStringLiteral("-");
    if (cl != nullptr) {
        QString loginStr = QStringLiteral("-");
        if (cl->getAuth() != nullptr) {
            loginStr = QString::fromStdString(cl->getAuth()->getLogin());
        }
        clientInfo = QStringLiteral("%1 (%2)").arg(QString::fromStdString(cl->getFullName()), loginStr);
    }

    QStringList filesText;
    for (const AttachedFile &f : ord->getAttachments()) {
        filesText << QStringLiteral("%1 (%2)").arg(
            QString::fromStdString(f.fileName),
            AttachmentManager::formatSize(f.sizeBytes)
            );
    }

    QString filesLine = QStringLiteral("нет");
    if (!filesText.isEmpty()) {
        filesLine = filesText.join(QStringLiteral(", "));
    }

    box->setPlainText(QStringLiteral(
                          "Номер заказа: %1\n"
                          "Статус: %2\n"
                          "Стоимость: %3 BYN\n"
                          "Издание: %4\n"
                          "Тип издания: %5\n"
                          "Клиент: %6\n"
                          "Дата оформления: %7\n"
                          "Срок выполнения: %8\n"
                          "Прикреплённые файлы: %9"
                          )
                          .arg(num)
                          .arg(statusLabel(ord->getStatus()))
                          .arg(QString::number(static_cast<double>(ord->getPayment()), 'f', 2))
                          .arg(itemTitle, itemTypeLabel(it), clientInfo, formatDate(ord->getOrderDate()), formatDate(ord->getDeadline()), filesLine));

    lay->addWidget(box);

    auto *btnClose = new QPushButton(QStringLiteral("Закрыть"), &dlg);
    lay->addWidget(btnClose);
    connect(btnClose, &QPushButton::clicked, &dlg, &QDialog::accept);

    dlg.exec();
}

void AdminWindow::loadStages() {
    Order *ord = selectedOrder();
    int orderId = 0;
    if (ord != nullptr) {
        orderId = ord->getId();
    }

    const QList<bool> saved = m_stageStates.value(orderId);
    const std::array<QCheckBox *, kExecutionStageCount> stageBoxes{
        ui->execStage1Check,
        ui->execStage2Check,
        ui->execStage3Check
    };

    for (std::size_t idx = 0; idx < stageBoxes.size(); ++idx) {
        if (stageBoxes[idx] != nullptr) {
            const bool checked = (static_cast<std::size_t>(saved.size()) == kExecutionStageCount)
            && saved[static_cast<int>(idx)];
            stageBoxes[idx]->setChecked(checked);
        }
    }

    if (ui->execAttachmentsList == nullptr || ui->openExecAttachmentButton == nullptr) {
        return;
    }

    ui->execAttachmentsList->clear();
    if (ord == nullptr || ord->getAttachments().empty()) {
        ui->execAttachmentsList->addItem(QStringLiteral("Файлы не прикреплены"));
        ui->openExecAttachmentButton->setEnabled(false);
    } else {
        for (const AttachedFile &f : ord->getAttachments()) {
            auto *it = new QListWidgetItem(
                QStringLiteral("%1 (%2)").arg(
                    QString::fromStdString(f.fileName),
                    AttachmentManager::formatSize(f.sizeBytes)
                    ),
                ui->execAttachmentsList
                );
            it->setData(Qt::UserRole, QString::fromStdString(f.filePath));
        }
        ui->openExecAttachmentButton->setEnabled(true);
    }
}

void AdminWindow::saveStages(int orderId) {
    if (orderId <= 0 || ui->execStage1Check == nullptr) {
        return;
    }
    const std::map<int, QList<bool>> updated{{
        orderId,
        {
            ui->execStage1Check->isChecked(),
            ui->execStage2Check != nullptr && ui->execStage2Check->isChecked(),
            ui->execStage3Check != nullptr && ui->execStage3Check->isChecked()
        }
    }};
    m_stageStates[orderId] = updated.at(orderId);
}

void AdminWindow::showAddAdminDialog() {
    if (m_admin == nullptr || !m_admin->isChief()) {
        QMessageBox::warning(this, QStringLiteral("Доступ запрещён"), QStringLiteral("Добавлять администраторов может только главный администратор"));
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Новый администратор"));
    dlg.setMinimumWidth(380);
    auto *lay = new QVBoxLayout(&dlg);

    auto *loginEdit = new QLineEdit(&dlg);
    loginEdit->setPlaceholderText(QStringLiteral("Логин *"));
    auto *passEdit = new QLineEdit(&dlg);
    passEdit->setPlaceholderText(QStringLiteral("Пароль *"));
    passEdit->setEchoMode(QLineEdit::Password);
    auto *nameEdit = new QLineEdit(&dlg);
    nameEdit->setPlaceholderText(QStringLiteral("Имя *"));
    auto *firstNameEdit = new QLineEdit(&dlg);
    firstNameEdit->setPlaceholderText(QStringLiteral("Фамилия"));
    auto *lastNameEdit = new QLineEdit(&dlg);
    lastNameEdit->setPlaceholderText(QStringLiteral("Отчество"));

    lay->addWidget(new QLabel(QStringLiteral("Логин:"), &dlg));
    lay->addWidget(loginEdit);
    lay->addWidget(new QLabel(QStringLiteral("Пароль:"), &dlg));
    lay->addWidget(passEdit);
    lay->addWidget(new QLabel(QStringLiteral("Имя:"), &dlg));
    lay->addWidget(nameEdit);
    lay->addWidget(new QLabel(QStringLiteral("Фамилия:"), &dlg));
    lay->addWidget(firstNameEdit);
    lay->addWidget(new QLabel(QStringLiteral("Отчество:"), &dlg));
    lay->addWidget(lastNameEdit);

    auto *btnRow = new QHBoxLayout();
    auto *btnCancel = new QPushButton(QStringLiteral("Отмена"), &dlg);
    auto *btnCreate = new QPushButton(QStringLiteral("Создать"), &dlg);
    btnRow->addWidget(btnCancel);
    btnRow->addStretch();
    btnRow->addWidget(btnCreate);
    lay->addLayout(btnRow);

    connect(btnCancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(btnCreate, &QPushButton::clicked, &dlg, [&]() {
        const QString loginStr = loginEdit->text().trimmed();
        const QString passStr = passEdit->text().trimmed();
        const QString nameStr = nameEdit->text().trimmed();
        const QString fNameStr = firstNameEdit->text().trimmed();
        const QString lNameStr = lastNameEdit->text().trimmed();

        try {
            Admin *created = m_publisher.createAdminAccount(
                m_admin,
                loginStr.toStdString(),
                passStr.toStdString(),
                nameStr.toStdString(),
                fNameStr.toStdString(),
                lNameStr.toStdString(),
                Admin::AdminRole::Regular
                );

            UserStorage storage;
            StoredUser su;
            su.role = Publisher::AccountRole::Admin;
            su.adminRole = created->getAdminRole();
            su.login = loginStr.toStdString();
            su.password = passStr.toStdString();
            su.displayName = nameStr.toStdString();
            su.firstName = fNameStr.toStdString();
            su.lastName = lNameStr.toStdString();
            storage.saveUser(su);

            refreshUsers();
            QMessageBox::information(&dlg, QStringLiteral("Администраторы"), QStringLiteral("Администратор успешно добавлен"));
            dlg.accept();
        } catch (const PublishingSystemException &ex) {
            QMessageBox::warning(&dlg, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
        }
    });

    dlg.exec();
}

void AdminWindow::removeSubAdmin(int adminId) {
    if (m_admin == nullptr || !m_admin->isChief()) {
        return;
    }
    Person *target = m_publisher.findPerson(adminId);
    if (target == nullptr) {
        return;
    }
    std::string targetLogin;
    if (target->getAuth() != nullptr) {
        targetLogin = target->getAuth()->getLogin();
    }

    if (!confirmAction(this, QStringLiteral("Удаление администратора"), QStringLiteral("Удалить учётную запись администратора?"))) {
        return;
    }

    try {
        m_publisher.removeAdminAccount(m_admin, adminId);
        if (!targetLogin.empty()) {
            UserStorage storage;
            storage.removeUserByLogin(targetLogin);
        }
        refreshUsers();
        QMessageBox::information(this, QStringLiteral("Администраторы"), QStringLiteral("Администратор удалён"));
    } catch (const PublishingSystemException &ex) {
        QMessageBox::warning(this, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
    }
}

void AdminWindow::refreshUsers() {
    if (ui->usersTable == nullptr) {
        return;
    }
    ui->usersTable->setRowCount(0);
    const auto &deactivated = login::deactivatedIds();
    const bool viewerIsChief = (m_admin != nullptr && m_admin->isChief());

    int row = 0;
    const auto addPersonRow = [this, &deactivated, viewerIsChief, &row](Person *p, const QString &role) {
        if (p == nullptr) {
            return;
        }
        const int num = registerPersonNum(p);
        const QString trimmedName = QString::fromStdString(p->getFullName()).trimmed();
        QString fullName = QStringLiteral("-");
        if (!trimmedName.isEmpty()) {
            fullName = trimmedName;
        }

        QString loginStr = QStringLiteral("-");
        if (p->getAuth() != nullptr) {
            loginStr = QString::fromStdString(p->getAuth()->getLogin());
        }

        const auto *adminPtr = dynamic_cast<const Admin *>(p);
        const bool isAdminPerson = (adminPtr != nullptr);
        const bool isTargetChief = (isAdminPerson && adminPtr->isChief());

        const bool isDeactivated = deactivated.contains(p->getId());
        QString statusText = QStringLiteral("Активен");
        QString btnLabel = QStringLiteral("Деактивировать");
        if (isDeactivated) {
            statusText = QStringLiteral("Деактивирован");
            btnLabel = QStringLiteral("Активировать");
        }

        ui->usersTable->insertRow(row);
        ui->usersTable->setItem(row, 0, new QTableWidgetItem(QString::number(num)));
        ui->usersTable->setItem(row, 1, new QTableWidgetItem(role));
        ui->usersTable->setItem(row, 2, new QTableWidgetItem(fullName));
        ui->usersTable->setItem(row, 3, new QTableWidgetItem(loginStr));
        ui->usersTable->setItem(row, 4, new QTableWidgetItem(statusText));

        const int currentRow = row;
        const int personId = p->getId();

        if (isAdminPerson) {
            auto *btnAction = new QPushButton(QStringLiteral("Удалить"), ui->usersTable);
            const bool canRemove = viewerIsChief && !isTargetChief && (m_admin->getId() != personId);
            btnAction->setEnabled(canRemove);
            if (!canRemove) {
                btnAction->setText(QStringLiteral("Недоступно"));
            }
            connect(btnAction, &QPushButton::clicked, this, [this, currentRow, personId]() {
                ui->usersTable->selectRow(currentRow);
                removeSubAdmin(personId);
            });
            ui->usersTable->setCellWidget(row, 5, btnAction);
        } else {
            auto *btnToggle = new QPushButton(btnLabel, ui->usersTable);
            connect(btnToggle, &QPushButton::clicked, this, [this, currentRow, personId]() {
                ui->usersTable->selectRow(currentRow);
                toggleUserStatus(personId);
            });
            ui->usersTable->setCellWidget(row, 5, btnToggle);
        }
        ++row;
    };

    for (Client *c : m_publisher.getClients()) {
        addPersonRow(c, QStringLiteral("Пользователь"));
    }
    for (Author *a : m_publisher.getAuthors()) {
        addPersonRow(a, QStringLiteral("Автор"));
    }
    for (Admin *ad : m_publisher.getAdmins()) {
        QString roleTitle = QStringLiteral("Администратор");
        if (ad != nullptr && ad->isChief()) {
            roleTitle = QStringLiteral("Главный администратор");
        }
        addPersonRow(ad, roleTitle);
    }

    fitTable(ui->usersTable);

    if (row > 0) {
        ui->usersTable->selectRow(0);
    }
}

void AdminWindow::refreshOrders() {
    if (ui->execOrdersTable == nullptr) {
        return;
    }

    Order *prev = selectedOrder();
    int prevId = 0;
    if (prev != nullptr) {
        prevId = prev->getId();
    }

    ui->execOrdersTable->setRowCount(0);

    int execRow = 0;
    int selectRow = -1;

    for (Order *ord : m_publisher.getOrders()) {
        if (ord == nullptr) {
            continue;
        }
        registerOrderNum(ord);
        const int num = m_orderNumMap.value(ord->getId());
        const Item *it = ord->getItem();

        QString itemDesc = itemTypeLabel(nullptr);
        if (it != nullptr) {
            itemDesc = QStringLiteral("%1 (%2)").arg(QString::fromStdString(it->getTitle()), itemTypeLabel(it));
        }

        ui->execOrdersTable->insertRow(execRow);
        ui->execOrdersTable->setItem(execRow, 0, new QTableWidgetItem(QString::number(num)));
        ui->execOrdersTable->setItem(execRow, 1, new QTableWidgetItem(itemDesc));
        ui->execOrdersTable->setItem(execRow, 2, new QTableWidgetItem(statusLabel(ord->getStatus())));
        ui->execOrdersTable->setItem(execRow, 3, new QTableWidgetItem(formatDate(ord->getDeadline())));
        ui->execOrdersTable->setItem(execRow, 4, new QTableWidgetItem(QString::number(static_cast<double>(ord->getPayment()), 'f', 2)));

        auto *btnDetails = new QPushButton(QStringLiteral("Подробнее"), ui->execOrdersTable);
        const int currentRow = execRow;
        connect(btnDetails, &QPushButton::clicked, this, [this, currentRow, ord]() {
            ui->execOrdersTable->selectRow(currentRow);
            showOrderDialog(ord);
        });
        ui->execOrdersTable->setCellWidget(execRow, 5, btnDetails);

        auto *btnCancel = new QPushButton(QStringLiteral("Отменить"), ui->execOrdersTable);
        const bool canCancel = (ord->getStatus() != OrderStatus::Done
                                && ord->getStatus() != OrderStatus::Cancelled);
        btnCancel->setEnabled(canCancel);
        const int orderId = ord->getId();
        connect(btnCancel, &QPushButton::clicked, this, [this, currentRow, orderId]() {
            ui->execOrdersTable->selectRow(currentRow);
            cancelOrderById(orderId);
        });
        ui->execOrdersTable->setCellWidget(execRow, 6, btnCancel);

        if (ord->getId() == prevId) {
            selectRow = execRow;
        }
        ++execRow;
    }

    fitTable(ui->execOrdersTable);

    if (execRow > 0) {
        int targetRow = 0;
        if (selectRow >= 0) {
            targetRow = selectRow;
        }
        ui->execOrdersTable->selectRow(targetRow);
    }
}

void AdminWindow::refreshCatalog(const QString &filter) {
    if (ui->catalogTable == nullptr) {
        return;
    }
    ui->catalogTable->setRowCount(0);
    const QString q = filter.trimmed().toLower();

    Collection<Item *> catalogView;
    for (Item *itemPtr : m_publisher.getCatalog()) {
        if (itemPtr == nullptr) {
            continue;
        }
        catalogView.add(itemPtr);
    }

    const std::vector<Item *> filtered = catalogView.filter([&q](Item *itemPtr) {
        if (q.isEmpty()) {
            return true;
        }
        const QString title = QString::fromStdString(itemPtr->getTitle());
        const QString kind = itemTypeLabel(itemPtr);
        return title.toLower().contains(q) || kind.toLower().contains(q);
    });

    int row = 0;
    for (Item *itemPtr : filtered) {
        const QString title = QString::fromStdString(itemPtr->getTitle());
        const QString kind = itemTypeLabel(itemPtr);
        const QString priceStr = QString::number(itemPtr->calculatePrice(), 'f', 2);

        ui->catalogTable->insertRow(row);
        ui->catalogTable->setItem(row, 0, new QTableWidgetItem(title));
        ui->catalogTable->setItem(row, 1, new QTableWidgetItem(kind));
        ui->catalogTable->setItem(row, 2, new QTableWidgetItem(priceStr));
        ui->catalogTable->setItem(row, 3, new QTableWidgetItem(QString::number(itemPtr->getAttachments().size())));

        auto *btnDetails = new QPushButton(QStringLiteral("Подробнее"), ui->catalogTable);
        connect(btnDetails, &QPushButton::clicked, this, [this, itemPtr]() { showItemDialog(itemPtr); });
        ui->catalogTable->setCellWidget(row, 4, btnDetails);

        auto *btnDeleteRow = new QPushButton(QStringLiteral("Удалить"), ui->catalogTable);
        const int itemId = itemPtr->getId();
        connect(btnDeleteRow, &QPushButton::clicked, this, [this, itemId]() {
            if (!confirmAction(this, QStringLiteral("Удаление издания"), QStringLiteral("Вы уверены? Это действие нельзя отменить"))) {
                return;
            }
            deleteCatalogItem(itemId);
        });
        ui->catalogTable->setCellWidget(row, 5, btnDeleteRow);

        ++row;
    }

    fitTable(ui->catalogTable);
}

void AdminWindow::showAddMagazineDialog() {
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Новый журнал"));
    dlg.setMinimumWidth(400);
    auto *lay = new QVBoxLayout(&dlg);

    auto *titleEdit = new QLineEdit(&dlg);
    titleEdit->setPlaceholderText(QStringLiteral("Название журнала (обязательное)"));

    auto *fieldEdit = new QLineEdit(&dlg);
    fieldEdit->setPlaceholderText(QStringLiteral("Тематика"));

    auto *issueEdit = new QLineEdit(&dlg);
    issueEdit->setPlaceholderText(QStringLiteral("Номер выпуска (обязательное)"));

    auto *pagesEdit = new QLineEdit(&dlg);
    pagesEdit->setPlaceholderText(QStringLiteral("Количество страниц (обязательное)"));

    auto *yearEdit = new QLineEdit(QString::number(QDate::currentDate().year()), &dlg);
    yearEdit->setPlaceholderText(QStringLiteral("Год издания (обязательное)"));

    auto *priceEdit = new QLineEdit(&dlg);
    priceEdit->setPlaceholderText(QStringLiteral("Новая стоимость"));

    lay->addWidget(new QLabel(QStringLiteral("Название:"), &dlg));
    lay->addWidget(titleEdit);
    lay->addWidget(new QLabel(QStringLiteral("Тематика:"), &dlg));
    lay->addWidget(fieldEdit);
    lay->addWidget(new QLabel(QStringLiteral("Номер выпуска:"), &dlg));
    lay->addWidget(issueEdit);
    lay->addWidget(new QLabel(QStringLiteral("Количество страниц:"), &dlg));
    lay->addWidget(pagesEdit);
    lay->addWidget(new QLabel(QStringLiteral("Год:"), &dlg));
    lay->addWidget(yearEdit);
    lay->addWidget(new QLabel(QStringLiteral("Стоимость (BYN):"), &dlg));
    lay->addWidget(priceEdit);

    auto *btnRow = new QHBoxLayout();
    auto *btnCancel = new QPushButton(QStringLiteral("Отмена"), &dlg);
    auto *btnCreate = new QPushButton(QStringLiteral("Создать"), &dlg);
    btnRow->addWidget(btnCancel);
    btnRow->addStretch();
    btnRow->addWidget(btnCreate);
    lay->addLayout(btnRow);

    connect(btnCancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(btnCreate, &QPushButton::clicked, &dlg, [&]() {
        const QString title = titleEdit->text().trimmed();
        const QString field = fieldEdit->text().trimmed();

        bool okIssue = false;
        const int issue = issueEdit->text().trimmed().toInt(&okIssue);
        if (!okIssue || issue <= 0) {
            QMessageBox::warning(&dlg, QStringLiteral("Журнал"), QStringLiteral("Введите корректный положительный номер выпуска"));
            return;
        }

        bool okPages = false;
        const int pages = pagesEdit->text().trimmed().toInt(&okPages);
        if (!okPages || pages <= 0) {
            QMessageBox::warning(&dlg, QStringLiteral("Журнал"), QStringLiteral("Введите корректное положительное число страниц"));
            return;
        }

        bool okYear = false;
        const int year = yearEdit->text().trimmed().toInt(&okYear);
        if (!okYear || year <= 0) {
            QMessageBox::warning(&dlg, QStringLiteral("Журнал"), QStringLiteral("Введите корректный год издания"));
            return;
        }

        double customPrice = -1.0;
        const QString rawPrice = priceEdit->text().trimmed();
        if (!rawPrice.isEmpty()) {
            QString normalized = rawPrice;
            normalized.replace(QChar(','), QChar('.'));
            bool okPrice = false;
            const double val = normalized.toDouble(&okPrice);
            if (!okPrice || val < 0.0) {
                QMessageBox::warning(&dlg, QStringLiteral("Журнал"), QStringLiteral("Введите корректную неотрицательную стоимость"));
                return;
            }
            customPrice = val;
        }

        try {
            m_publisher.createAndPublishMagazine(
                title.toStdString(),
                field.toStdString(),
                pages,
                year,
                issue,
                customPrice
                );

            QString searchFilter;
            if (ui->catalogSearch != nullptr) {
                searchFilter = ui->catalogSearch->text();
            }
            refreshCatalog(searchFilter);
            QMessageBox::information(&dlg, QStringLiteral("Журнал"), QStringLiteral("Журнал добавлен в каталог"));
            dlg.accept();
        } catch (const PublishingSystemException &ex) {
            QMessageBox::warning(&dlg, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
        }
    });

    dlg.exec();
}

void AdminWindow::showMonthlyReportDialog() {
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Бухгалтерский отчёт за месяц"));
    dlg.setMinimumWidth(360);
    auto *lay = new QVBoxLayout(&dlg);

    auto *monthCombo = new QComboBox(&dlg);
    monthCombo->addItems({
        QStringLiteral("1 - Январь"), QStringLiteral("2 - Февраль"), QStringLiteral("3 - Март"),
        QStringLiteral("4 - Апрель"), QStringLiteral("5 - Май"), QStringLiteral("6 - Июнь"),
        QStringLiteral("7 - Июль"), QStringLiteral("8 - Август"), QStringLiteral("9 - Сентябрь"),
        QStringLiteral("10 - Октябрь"), QStringLiteral("11 - Ноябрь"), QStringLiteral("12 - Декабрь")
    });
    const QDate now = QDate::currentDate();
    monthCombo->setCurrentIndex(now.month() - 1);

    auto *yearEdit = new QLineEdit(QString::number(now.year()), &dlg);

    lay->addWidget(new QLabel(QStringLiteral("Отчётный месяц:"), &dlg));
    lay->addWidget(monthCombo);
    lay->addWidget(new QLabel(QStringLiteral("Отчётный год:"), &dlg));
    lay->addWidget(yearEdit);

    auto *btnRow = new QHBoxLayout();
    auto *btnCancel = new QPushButton(QStringLiteral("Отмена"), &dlg);
    auto *btnExport = new QPushButton(QStringLiteral("Сохранить PDF..."), &dlg);
    btnRow->addWidget(btnCancel);
    btnRow->addStretch();
    btnRow->addWidget(btnExport);
    lay->addLayout(btnRow);

    connect(btnCancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(btnExport, &QPushButton::clicked, &dlg, [&]() {
        bool okYear = false;
        const int year = yearEdit->text().trimmed().toInt(&okYear);
        if (!okYear || year <= 0) {
            QMessageBox::warning(&dlg, QStringLiteral("Отчёт"), QStringLiteral("Введите корректный год"));
            return;
        }
        const int month = monthCombo->currentIndex() + 1;
        const QString defaultName = QStringLiteral("sales_report_%1_%2.pdf")
                                        .arg(year)
                                        .arg(month, 2, 10, QChar('0'));

        const QString filePath = QFileDialog::getSaveFileName(
            &dlg,
            QStringLiteral("Сохранить бухгалтерский отчёт"),
            defaultName,
            QStringLiteral("PDF документы (*.pdf)")
            );
        if (filePath.isEmpty()) {
            return;
        }

        try {
            double totalRevenue = 0.0;
            const int count = FileManager::generateMonthlySalesPdfReport(
                m_publisher, year, month, filePath, totalRevenue
                );
            QMessageBox::information(
                &dlg,
                QStringLiteral("Отчёт сформирован"),
                QStringLiteral("PDF-отчёт успешно сохранён.\nПозиций в отчёте: %1\nИТОГО выручка: %2 BYN")
                    .arg(count)
                    .arg(QString::number(totalRevenue, 'f', 2))
                );
            dlg.accept();
        } catch (const PublishingSystemException &ex) {
            QMessageBox::warning(&dlg, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
        }
    });

    dlg.exec();
}

void AdminWindow::deleteCatalogItem(int itemId) {
    try {
        m_publisher.removeItemById(itemId);
        QString searchText;
        if (ui->catalogSearch != nullptr) {
            searchText = ui->catalogSearch->text();
        }
        refreshCatalog(searchText);
        refreshOrders();
        loadStages();
        QMessageBox::information(this, QStringLiteral("Каталог"), QStringLiteral("Издание удалено"));
    } catch (const PublishingSystemException &ex) {
        QMessageBox::warning(this, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
    }
}

void AdminWindow::updateCatalogItemPrice(int itemId, double price) {
    try {
        m_publisher.setItemPrice(itemId, price);
        refreshOrders();
        loadStages();
        QString searchText;
        if (ui->catalogSearch != nullptr) {
            searchText = ui->catalogSearch->text();
        }
        refreshCatalog(searchText);
        QMessageBox::information(this, QStringLiteral("Стоимость"), QStringLiteral("Стоимость обновлена"));
    } catch (const PublishingSystemException &ex) {
        QMessageBox::warning(this, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
    }
}

void AdminWindow::showItemDialog(Item *itemPtr) {
    if (itemPtr == nullptr) {
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Подробнее об издании"));
    auto *lay = new QVBoxLayout(&dlg);

    auto *info = new QLabel(formatItemInfo(itemPtr), &dlg);
    info->setWordWrap(true);
    lay->addWidget(info);

    lay->addWidget(new QLabel(QStringLiteral("Прикреплённые файлы:"), &dlg));
    auto *filesList = new QListWidget(&dlg);
    const auto &files = itemPtr->getAttachments();
    if (files.empty()) {
        filesList->addItem(QStringLiteral("Файлы не прикреплены"));
    } else {
        for (const AttachedFile &f : files) {
            auto *it = new QListWidgetItem(
                QStringLiteral("%1 (%2)").arg(
                    QString::fromStdString(f.fileName),
                    AttachmentManager::formatSize(f.sizeBytes)
                    ),
                filesList
                );
            it->setData(Qt::UserRole, QString::fromStdString(f.filePath));
        }
    }
    lay->addWidget(filesList);

    auto *btnOpenFile = new QPushButton(QStringLiteral("Открыть выбранный файл"), &dlg);
    btnOpenFile->setEnabled(!files.empty());
    lay->addWidget(btnOpenFile);
    connect(btnOpenFile, &QPushButton::clicked, &dlg, [&dlg, filesList]() {
        QListWidgetItem *cur = filesList->currentItem();
        if (cur == nullptr) {
            return;
        }
        try {
            AttachmentManager::openFile(cur->data(Qt::UserRole).toString());
        } catch (const PublishingSystemException &ex) {
            QMessageBox::warning(&dlg, QStringLiteral("Файл"), QString::fromStdString(ex.what()));
        }
    });

    auto *priceEdit = new QLineEdit(&dlg);
    priceEdit->setPlaceholderText(QStringLiteral("Новая стоимость"));
    lay->addWidget(priceEdit);

    auto *row = new QHBoxLayout();
    auto *btnPrice = new QPushButton(QStringLiteral("Задать стоимость"), &dlg);
    auto *btnDel = new QPushButton(QStringLiteral("Удалить"), &dlg);
    row->addWidget(btnPrice);
    row->addWidget(btnDel);
    row->addStretch();
    lay->addLayout(row);

    connect(btnPrice, &QPushButton::clicked, &dlg, [this, &dlg, priceEdit, itemPtr]() {
        QString text = priceEdit->text().trimmed();
        text.replace(QChar(','), QChar('.'));
        bool ok = false;
        const double p = text.toDouble(&ok);
        if (!ok || p < 0.0) {
            QMessageBox::warning(&dlg, QStringLiteral("Стоимость"), QStringLiteral("Введите корректную неотрицательную стоимость"));
            return;
        }
        updateCatalogItemPrice(itemPtr->getId(), p);
        dlg.accept();
    });

    connect(btnDel, &QPushButton::clicked, &dlg, [this, &dlg, itemPtr]() {
        if (!confirmAction(&dlg, QStringLiteral("Удаление издания"), QStringLiteral("Вы уверены? Это действие нельзя отменить"))) {
            return;
        }
        deleteCatalogItem(itemPtr->getId());
        dlg.accept();
    });

    dlg.exec();
}

void AdminWindow::refreshProfile() {
    if (ui->profileTable == nullptr) {
        return;
    }
    ui->profileTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    if (m_admin == nullptr) {
        return;
    }

    QString loginText;
    if (m_admin->getAuth() != nullptr) {
        loginText = QString::fromStdString(m_admin->getAuth()->getLogin());
    }
    ui->profileTable->item(static_cast<int>(AdminProfileRow::Login), kProfileValueColumn)->setText(loginText);
    ui->profileTable->item(static_cast<int>(AdminProfileRow::Password), kProfileValueColumn)->setText(kPasswordMask);
    ui->profileTable->item(static_cast<int>(AdminProfileRow::Name), kProfileValueColumn)->setText(
        QString::fromStdString(m_admin->getName())
        );
    ui->profileTable->item(static_cast<int>(AdminProfileRow::FirstName), kProfileValueColumn)->setText(
        QString::fromStdString(m_admin->getFirstName())
        );
    ui->profileTable->item(static_cast<int>(AdminProfileRow::LastName), kProfileValueColumn)->setText(
        QString::fromStdString(m_admin->getLastName())
        );
}
