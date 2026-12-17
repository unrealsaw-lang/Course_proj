#include "Ui/AdminPage.h"
#include "ui_AdminPage.h"

#include <utility>
#include <vector>

#include <QCheckBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSet>
#include <QSpinBox>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

#include "Admin.h"
#include "AttachmentService.h"
#include "AuthorizationInfo.h"
#include "CatalogService.h"
#include "Collection.h"
#include "Item.h"
#include "OrderService.h"
#include "Person.h"
#include "PublishingSystemException.h"
#include "Ui/LoginPage.h"
#include "UserStorage.h"
#include "WorkStorage.h"

namespace {

constexpr int kMinWindowWidth = 920;
constexpr int kMinWindowHeight = 600;
constexpr int kMinPages = 1;
constexpr int kMaxPages = 99999;
constexpr int kDefaultPages = 64;
constexpr int kMinIssue = 1;
constexpr int kMaxIssue = 9999;
constexpr int kMinYear = 1900;
constexpr int kMaxYear = 2027;
constexpr int kDefaultYear = 2026;
constexpr int kMaxPrice = 1000000;
constexpr int kStagesCount = 3;
constexpr int kTabsCount = 4;

constexpr int kOrderNumCol = 0;
constexpr int kOrderTitleCol = 1;
constexpr int kOrderStatusCol = 2;
constexpr int kOrderDeadlineCol = 3;
constexpr int kOrderPaymentCol = 4;
constexpr int kOrderDetailsCol = 5;
constexpr int kOrderCancelCol = 6;

constexpr int kCatalogTitleCol = 0;
constexpr int kCatalogTypeCol = 1;
constexpr int kCatalogPriceCol = 2;
constexpr int kCatalogFilesCol = 3;
constexpr int kCatalogDetailsCol = 4;
constexpr int kCatalogDeleteCol = 5;

constexpr int kUserNumCol = 0;
constexpr int kUserRoleCol = 1;
constexpr int kUserNameCol = 2;
constexpr int kUserLoginCol = 3;
constexpr int kUserStatusCol = 4;
constexpr int kUserActionCol = 5;

constexpr int kProfileLabelCol = 0;
constexpr int kProfileValueCol = 1;

enum class AdminProfileRow : int {
    Login = 0,
    Password = 1,
    Name = 2,
    FirstName = 3,
    LastName = 4
};

const QString kPasswordMask = QStringLiteral("********");

QString resolveAdminRoleLabel(const Person *personPtr) {
    if (const auto *adm = dynamic_cast<const Admin *>(personPtr)) {
        return adm->isChief() ? QStringLiteral("Главный администратор")
                              : QStringLiteral("Администратор");
    }
    if (dynamic_cast<const Author *>(personPtr) != nullptr) {
        return QStringLiteral("Автор");
    }
    return QStringLiteral("Пользователь");
}

} // namespace

AdminWindow::AdminWindow(Publisher &publisher, Admin *admin, QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::AdminWindow)
    , m_publisher(publisher)
    , m_admin(admin)
    , m_uiService(publisher) {
    ui->setupUi(this);
    setMinimumSize(kMinWindowWidth, kMinWindowHeight);

    if (ui->roleBadgeLabel != nullptr) {
        const bool isChief = (m_admin != nullptr && m_admin->isChief());
        ui->roleBadgeLabel->setText(isChief ? QStringLiteral("Роль: Главный администратор")
                                            : QStringLiteral("Роль: Администратор"));
    }

    prepareProfileCells();
    applyRolePermissions();
    bindSignals();
    switchPage(std::to_underlying(AdminTabIndex::Orders));
    refreshOrders();
    refreshCatalog();
    refreshUsers();
    refreshProfile();
}

AdminWindow::~AdminWindow() {
    delete ui;
}

void AdminWindow::prepareProfileCells() {
    if (ui->profileTable == nullptr) {
        return;
    }
    for (int row = 0; row < ui->profileTable->rowCount(); ++row) {
        if (ui->profileTable->item(row, kProfileLabelCol) == nullptr) {
            ui->profileTable->setItem(row, kProfileLabelCol, new QTableWidgetItem());
        }
        Qt::ItemFlags flags = ui->profileTable->item(row, kProfileLabelCol)->flags();
        flags &= ~Qt::ItemIsEditable;
        ui->profileTable->item(row, kProfileLabelCol)->setFlags(flags);

        if (ui->profileTable->item(row, kProfileValueCol) == nullptr) {
            ui->profileTable->setItem(row, kProfileValueCol, new QTableWidgetItem());
        }
    }
}

void AdminWindow::applyRolePermissions() {
    const bool isChief = (m_admin != nullptr && m_admin->isChief());
    if (ui->btnAddAdmin != nullptr) {
        ui->btnAddAdmin->setVisible(isChief);
    }
}

void AdminWindow::switchPage(int pageIndex) {
    if (ui->m_stack != nullptr) {
        ui->m_stack->setCurrentIndex(pageIndex);
    }
    QPushButton *const tabs[] = {
        ui->btnExecution, ui->btnCatalog, ui->btnUsers, ui->btnProfile};
    for (int i = 0; i < kTabsCount; ++i) {
        if (tabs[i] != nullptr) {
            tabs[i]->setChecked(i == pageIndex);
        }
    }
}

void AdminWindow::bindNavTab(QPushButton *btn, AdminTabIndex tab, const std::function<void()> &refreshFn) {
    if (btn == nullptr) {
        return;
    }
    const int pageIdx = std::to_underlying(tab);
    connect(btn, &QPushButton::clicked, this, [this, pageIdx, refreshFn]() {
        refreshFn();
        switchPage(pageIdx);
    });
}

void AdminWindow::bindSignals() {
    bindNavTab(ui->btnExecution, AdminTabIndex::Orders, [this]() { refreshOrders(); });
    bindNavTab(ui->btnCatalog, AdminTabIndex::Catalog, [this]() {
        refreshCatalog((ui->catalogSearch != nullptr) ? ui->catalogSearch->text() : QString());
    });
    bindNavTab(ui->btnUsers, AdminTabIndex::Users, [this]() { refreshUsers(); });
    bindNavTab(ui->btnProfile, AdminTabIndex::Profile, [this]() { refreshProfile(); });

    if (ui->btnLogout != nullptr) {
        connect(ui->btnLogout, &QPushButton::clicked, this, [this]() {
            m_uiService.switchToLoginWindow(this);
        });
    }

    if (ui->execOrdersTable != nullptr) {
        connect(ui->execOrdersTable, &QTableWidget::currentCellChanged, this,
                [this](int, int, int, int) { onOrderSelectionChanged(); });
        connect(ui->execOrdersTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
            if (Order *ord = m_rowToOrder.value(row, nullptr)) {
                showOrderDialog(ord);
            }
        });
    }

    if (ui->openExecAttachmentButton != nullptr) {
        connect(ui->openExecAttachmentButton, &QPushButton::clicked, this, [this]() { openSelectedOrderAttachment(); });
    }
    if (ui->saveStagesButton != nullptr) {
        connect(ui->saveStagesButton, &QPushButton::clicked, this, [this]() { saveStagesForSelectedOrder(); });
    }
    if (ui->completeOrderButton != nullptr) {
        connect(ui->completeOrderButton, &QPushButton::clicked, this, [this]() { completeSelectedOrder(); });
    }

    if (ui->btnAddMagazine != nullptr) {
        connect(ui->btnAddMagazine, &QPushButton::clicked, this, [this]() { showAddMagazineDialog(); });
    }
    if (ui->btnMonthlyReport != nullptr) {
        connect(ui->btnMonthlyReport, &QPushButton::clicked, this, [this]() { showMonthlyReportDialog(); });
    }
    if (ui->catalogSearch != nullptr) {
        connect(ui->catalogSearch, &QLineEdit::textChanged, this, [this](const QString &t) { refreshCatalog(t); });
    }
    if (ui->catalogTable != nullptr) {
        connect(ui->catalogTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
            if (Item *it = m_rowToCatalogItem.value(row, nullptr)) {
                showItemDialog(it);
            }
        });
    }

    if (ui->btnAddAdmin != nullptr) {
        connect(ui->btnAddAdmin, &QPushButton::clicked, this, [this]() { showAddAdminDialog(); });
    }

    if (ui->btnEdit != nullptr) {
        connect(ui->btnEdit, &QPushButton::clicked, this, [this]() { beginProfileEdit(); });
    }
    if (ui->btnSave != nullptr) {
        connect(ui->btnSave, &QPushButton::clicked, this, [this]() { saveProfileChanges(); });
    }
    if (ui->btnDeleteAccount != nullptr) {
        connect(ui->btnDeleteAccount, &QPushButton::clicked, this, [this]() { showAccountDialog(); });
    }
}

int AdminWindow::registerOrderNum(Order *ord) {
    if (ord == nullptr) {
        return 0;
    }
    if (!m_orderIdToNum.contains(ord->getId())) {
        m_orderIdToNum.insert(ord->getId(), m_nextOrderNum++);
    }
    return m_orderIdToNum.value(ord->getId());
}

Order *AdminWindow::selectedOrder() const {
    if (ui->execOrdersTable == nullptr) {
        return nullptr;
    }
    const int row = ui->execOrdersTable->currentRow();
    if (row < 0) {
        return nullptr;
    }
    if (Order *ord = m_rowToOrder.value(row, nullptr)) {
        return ord;
    }
    QTableWidgetItem *numItem = ui->execOrdersTable->item(row, kOrderNumCol);
    if (numItem == nullptr) {
        return nullptr;
    }
    return numItem->data(Qt::UserRole).value<Order *>();
}

void AdminWindow::onOrderSelectionChanged() {
    Order *ord = selectedOrder();
    loadStagesForOrder(ord);
    refreshAttachmentsForOrder(ord);
}

void AdminWindow::loadStagesForOrder(Order *ord) {
    QList<bool> states{false, false, false};
    if (ord != nullptr && m_stageStates.contains(ord->getId())) {
        const QList<bool> saved = m_stageStates.value(ord->getId());
        for (int i = 0; i < kStagesCount && i < saved.size(); ++i) {
            states[i] = saved[i];
        }
    }
    QCheckBox *const checks[] = {ui->execStage1Check, ui->execStage2Check, ui->execStage3Check};
    for (int i = 0; i < kStagesCount; ++i) {
        if (checks[i] != nullptr) {
            checks[i]->setChecked(states[i]);
        }
    }
}

void AdminWindow::saveStagesForSelectedOrder() {
    Order *ord = selectedOrder();
    if (ord == nullptr) {
        m_uiService.showInfo(this, QStringLiteral("Этапы"), QStringLiteral("Выберите заказ"));
        return;
    }
    const QList<bool> states{
        ui->execStage1Check != nullptr && ui->execStage1Check->isChecked(),
        ui->execStage2Check != nullptr && ui->execStage2Check->isChecked(),
        ui->execStage3Check != nullptr && ui->execStage3Check->isChecked()
    };
    m_stageStates.insert(ord->getId(), states);
    m_uiService.showInfo(this, QStringLiteral("Этапы"), QStringLiteral("Прогресс этапов сохранён"));
}

void AdminWindow::refreshAttachmentsForOrder(Order *ord) {
    if (ui->execAttachmentsList == nullptr) {
        return;
    }
    ui->execAttachmentsList->clear();
    if (ord == nullptr) {
        ui->execAttachmentsList->addItem(QStringLiteral("Ваши файлы отобразятся здесь"));
        return;
    }
    m_uiService.populateAttachmentsList(ui->execAttachmentsList, ord->getAttachments(),
                                        QStringLiteral("Вложений нет"));
}

void AdminWindow::refreshOrders() {
    if (ui->execOrdersTable == nullptr) {
        return;
    }
    ui->execOrdersTable->setRowCount(0);
    m_rowToOrder.clear();

    int row = 0;
    for (Order *ord : m_publisher.getOrders()) {
        if (ord == nullptr) {
            continue;
        }
        const int orderNum = registerOrderNum(ord);
        const QString itemTitle = (ord->getItem() != nullptr)
                                      ? QString::fromStdString(ord->getItem()->getTitle())
                                      : m_uiService.itemTypeLabel(nullptr);

        auto *numCell = new QTableWidgetItem(QString::number(orderNum));
        numCell->setData(Qt::UserRole, QVariant::fromValue(ord));

        ui->execOrdersTable->insertRow(row);
        ui->execOrdersTable->setItem(row, kOrderNumCol, numCell);
        ui->execOrdersTable->setItem(row, kOrderTitleCol, new QTableWidgetItem(itemTitle));
        ui->execOrdersTable->setItem(row, kOrderStatusCol, new QTableWidgetItem(m_uiService.orderStatusLabel(ord->getStatus())));
        ui->execOrdersTable->setItem(row, kOrderDeadlineCol, new QTableWidgetItem(m_uiService.formatDate(ord->getDeadline())));
        ui->execOrdersTable->setItem(row, kOrderPaymentCol, new QTableWidgetItem(QString::number(static_cast<double>(ord->getPayment()), 'f', 2)));

        auto *btnDetails = new QPushButton(QStringLiteral("Подробнее"), ui->execOrdersTable);
        connect(btnDetails, &QPushButton::clicked, this, [this, ord]() { showOrderDialog(ord); });
        ui->execOrdersTable->setCellWidget(row, kOrderDetailsCol, btnDetails);

        auto *btnCancel = new QPushButton(QStringLiteral("Отменить"), ui->execOrdersTable);
        const bool canCancel = (ord->getStatus() != OrderStatus::Done
                                && ord->getStatus() != OrderStatus::Cancelled);
        btnCancel->setEnabled(canCancel);
        const int orderId = ord->getId();
        connect(btnCancel, &QPushButton::clicked, this, [this, orderId]() { cancelOrderById(orderId); });
        ui->execOrdersTable->setCellWidget(row, kOrderCancelCol, btnCancel);

        m_rowToOrder.insert(row, ord);
        ++row;
    }

    ui->execOrdersTable->resizeColumnsToContents();
    ui->execOrdersTable->resizeRowsToContents();
    if (row > 0) {
        ui->execOrdersTable->selectRow(0);
    } else {
        onOrderSelectionChanged();
    }
}

void AdminWindow::refreshCatalog(const QString &filter) {
    if (ui->catalogTable == nullptr) {
        return;
    }
    ui->catalogTable->setRowCount(0);
    m_rowToCatalogItem.clear();

    Collection<Item *> itemsCol;
    for (Item *it : m_publisher.getCatalog()) {
        if (it != nullptr) {
            itemsCol += it;
        }
    }

    const QString q = filter.trimmed().toLower();
    const std::vector<Item *> filtered = itemsCol.filter([&q, this](const Item *it) {
        if (q.isEmpty()) {
            return true;
        }
        return QString::fromStdString(it->getTitle()).toLower().contains(q)
               || m_uiService.itemTypeLabel(it).toLower().contains(q);
    });

    for (std::size_t i = 0; i < filtered.size(); ++i) {
        Item *it = filtered[i];
        const int row = static_cast<int>(i);
        ui->catalogTable->insertRow(row);
        ui->catalogTable->setItem(row, kCatalogTitleCol, new QTableWidgetItem(QString::fromStdString(it->getTitle())));
        ui->catalogTable->setItem(row, kCatalogTypeCol, new QTableWidgetItem(m_uiService.itemTypeLabel(it)));
        ui->catalogTable->setItem(row, kCatalogPriceCol,
                                  new QTableWidgetItem(QString::number(it->calculatePrice(), 'f', 2)));
        ui->catalogTable->setItem(row, kCatalogFilesCol,
                                  new QTableWidgetItem(QString::number(it->getAttachments().size())));

        auto *btnDetails = new QPushButton(QStringLiteral("Подробнее"), ui->catalogTable);
        connect(btnDetails, &QPushButton::clicked, this, [this, it]() { showItemDialog(it); });
        ui->catalogTable->setCellWidget(row, kCatalogDetailsCol, btnDetails);

        auto *btnDel = new QPushButton(QStringLiteral("Удалить"), ui->catalogTable);
        const int itemId = it->getId();
        connect(btnDel, &QPushButton::clicked, this, [this, itemId]() { deleteCatalogItem(itemId); });
        ui->catalogTable->setCellWidget(row, kCatalogDeleteCol, btnDel);

        m_rowToCatalogItem.insert(row, it);
    }
    ui->catalogTable->resizeColumnsToContents();
    ui->catalogTable->resizeRowsToContents();
}

void AdminWindow::refreshUsers() {
    if (ui->usersTable == nullptr) {
        return;
    }
    ui->usersTable->setRowCount(0);

    int row = 0;
    int num = 1;
    for (Person *p : m_publisher.getPeople()) {
        if (p == nullptr) {
            continue;
        }
        const int personId = p->getId();
        const QString loginStr = (p->getAuth() != nullptr)
                                     ? QString::fromStdString(p->getAuth()->getLogin())
                                     : QStringLiteral("-");
        const QString roleStr = resolveAdminRoleLabel(p);
        const bool active = !login::deactivatedIds().contains(personId);

        ui->usersTable->insertRow(row);
        ui->usersTable->setItem(row, kUserNumCol, new QTableWidgetItem(QString::number(num++)));
        ui->usersTable->setItem(row, kUserRoleCol, new QTableWidgetItem(roleStr));
        ui->usersTable->setItem(row, kUserNameCol, new QTableWidgetItem(QString::fromStdString(p->getFullName())));
        ui->usersTable->setItem(row, kUserLoginCol, new QTableWidgetItem(loginStr));
        ui->usersTable->setItem(row, kUserStatusCol, new QTableWidgetItem(active ? QStringLiteral("Активен") : QStringLiteral("Отключён")));

        auto *btnToggle = new QPushButton(active ? QStringLiteral("Отключить") : QStringLiteral("Включить"),
                                          ui->usersTable);
        connect(btnToggle, &QPushButton::clicked, this, [this, personId]() { toggleUserStatus(personId); });
        ui->usersTable->setCellWidget(row, kUserActionCol, btnToggle);
        ++row;
    }
    ui->usersTable->resizeColumnsToContents();
    ui->usersTable->resizeRowsToContents();
}

void AdminWindow::refreshProfile() {
    if (ui->profileTable == nullptr || m_admin == nullptr) {
        return;
    }
    ui->profileTable->setEditTriggers(QAbstractItemView::NoEditTriggers);

    const auto setVal = [this](AdminProfileRow row, const QString &text) {
        const int idx = std::to_underlying(row);
        if (idx >= ui->profileTable->rowCount()) {
            return;
        }
        if (ui->profileTable->item(idx, kProfileValueCol) == nullptr) {
            ui->profileTable->setItem(idx, kProfileValueCol, new QTableWidgetItem());
        }
        ui->profileTable->item(idx, kProfileValueCol)->setText(text);
    };

    const QString loginStr = (m_admin->getAuth() != nullptr)
                                 ? QString::fromStdString(m_admin->getAuth()->getLogin())
                                 : QString();
    setVal(AdminProfileRow::Login, loginStr);
    setVal(AdminProfileRow::Password, kPasswordMask);
    setVal(AdminProfileRow::Name, QString::fromStdString(m_admin->getName()));
    setVal(AdminProfileRow::FirstName, QString::fromStdString(m_admin->getFirstName()));
    setVal(AdminProfileRow::LastName, QString::fromStdString(m_admin->getLastName()));
}

void AdminWindow::openSelectedOrderAttachment() {
    if (ui->execAttachmentsList == nullptr) {
        return;
    }
    m_uiService.openAttachmentFromList(this, ui->execAttachmentsList);
}

void AdminWindow::completeSelectedOrder() {
    Order *ord = selectedOrder();
    if (ord == nullptr) {
        m_uiService.showInfo(this, QStringLiteral("Заказы"), QStringLiteral("Выберите заказ"));
        return;
    }
    try {
        m_publisher.completeOrder(ord->getId(), m_admin);
        refreshOrders();
        m_uiService.showInfo(this, QStringLiteral("Заказы"), QStringLiteral("Заказ выполнен"));
    } catch (const PublishingSystemException &ex) {
        m_uiService.showError(this, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
    }
}

void AdminWindow::cancelOrderById(int orderId) {
    if (!m_uiService.confirmAction(this, QStringLiteral("Отмена заказа"), QStringLiteral("Отменить заказ?"))) {
        return;
    }
    try {
        m_publisher.cancelOrder(orderId, m_admin);
        refreshOrders();
        m_uiService.showInfo(this, QStringLiteral("Заказы"), QStringLiteral("Заказ отменён"));
    } catch (const PublishingSystemException &ex) {
        m_uiService.showError(this, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
    }
}

void AdminWindow::deleteCatalogItem(int itemId) {
    if (!m_uiService.confirmAction(this, QStringLiteral("Удаление издания"), QStringLiteral("Удалить издание из каталога?"))) {
        return;
    }
    try {
        m_publisher.removeItemById(itemId);
        WorkStorage storage;
        storage.syncFromPublisher(m_publisher);
        refreshCatalog();
    } catch (const PublishingSystemException &ex) {
        m_uiService.showError(this, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
    }
}

void AdminWindow::showAddMagazineDialog() {
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Новый выпуск журнала"));
    auto *lay = new QVBoxLayout(&dlg);
    auto *form = new QFormLayout();

    auto *titleEdit = new QLineEdit(&dlg);
    auto *fieldEdit = new QLineEdit(&dlg);
    auto *pagesSpin = new QSpinBox(&dlg);
    pagesSpin->setRange(kMinPages, kMaxPages);
    pagesSpin->setValue(kDefaultPages);
    auto *issueSpin = new QSpinBox(&dlg);
    issueSpin->setRange(kMinIssue, kMaxIssue);
    issueSpin->setValue(kMinIssue);
    auto *yearSpin = new QSpinBox(&dlg);
    yearSpin->setRange(kMinYear, kMaxYear);
    yearSpin->setValue(kDefaultYear);
    auto *priceSpin = new QDoubleSpinBox(&dlg);
    priceSpin->setRange(-1.0, kMaxPrice);
    priceSpin->setValue(-1.0);

    form->addRow(QStringLiteral("Название*:"), titleEdit);
    form->addRow(QStringLiteral("Рубрика:"), fieldEdit);
    form->addRow(QStringLiteral("Страниц:"), pagesSpin);
    form->addRow(QStringLiteral("Номер выпуска:"), issueSpin);
    form->addRow(QStringLiteral("Год:"), yearSpin);
    form->addRow(QStringLiteral("Цена (-1 = авто):"), priceSpin);
    lay->addLayout(form);

    auto *btnOk = new QPushButton(QStringLiteral("Опубликовать"), &dlg);
    lay->addWidget(btnOk);
    connect(btnOk, &QPushButton::clicked, &dlg, [&]() {
        try {
            MagazineSpec spec;
            spec.title = titleEdit->text().trimmed().toStdString();
            spec.field = fieldEdit->text().trimmed().toStdString();
            spec.pageCount = pagesSpin->value();
            spec.issue = issueSpin->value();
            spec.year = yearSpin->value();
            spec.customPrice = priceSpin->value();
            m_publisher.createAndPublishMagazine(spec);
            WorkStorage storage;
            storage.syncFromPublisher(m_publisher);
            refreshCatalog();
            dlg.accept();
        } catch (const PublishingSystemException &ex) {
            m_uiService.showError(&dlg, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
        }
    });
    dlg.exec();
}

void AdminWindow::showMonthlyReportDialog() {
    double total = 0.0;
    for (const Order *ord : m_publisher.getOrders()) {
        if (ord != nullptr && ord->getStatus() != OrderStatus::Cancelled) {
            total += static_cast<double>(ord->getPayment());
        }
    }
    m_uiService.showInfo(this, QStringLiteral("Отчёт"),
                         QStringLiteral("Оборот по активным и выполненным заказам: %1 BYN")
                             .arg(QString::number(total, 'f', 2)));
}

void AdminWindow::toggleUserStatus(int personId) {
    QSet<int> &disabled = login::deactivatedIds();
    if (disabled.contains(personId)) {
        disabled.remove(personId);
    } else {
        disabled.insert(personId);
    }
    refreshUsers();
}

void AdminWindow::showAddAdminDialog() {
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Новый администратор"));
    auto *lay = new QVBoxLayout(&dlg);
    auto *form = new QFormLayout();
    auto *loginEdit = new QLineEdit(&dlg);
    auto *passEdit = new QLineEdit(&dlg);
    passEdit->setEchoMode(QLineEdit::Password);
    auto *nameEdit = new QLineEdit(&dlg);
    form->addRow(QStringLiteral("Логин*:"), loginEdit);
    form->addRow(QStringLiteral("Пароль*:"), passEdit);
    form->addRow(QStringLiteral("Имя*:"), nameEdit);
    lay->addLayout(form);

    auto *btnOk = new QPushButton(QStringLiteral("Создать"), &dlg);
    lay->addWidget(btnOk);
    connect(btnOk, &QPushButton::clicked, &dlg, [&]() {
        try {
            CreateAdminRequest req{m_admin, loginEdit->text().trimmed().toStdString(), passEdit->text().toStdString(), nameEdit->text().trimmed().toStdString(), "", ""};
            m_publisher.createAdminAccount(req);
            UserStorage storage;
            storage.syncFromPublisher(m_publisher);
            refreshUsers();
            dlg.accept();
        } catch (const PublishingSystemException &ex) {
            m_uiService.showError(&dlg, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
        }
    });
    dlg.exec();
}

void AdminWindow::removeSubAdmin(int adminId) {
    try {
        m_publisher.removeAdminAccount(m_admin, adminId);
        UserStorage storage;
        storage.syncFromPublisher(m_publisher);
        refreshUsers();
    } catch (const PublishingSystemException &ex) {
        m_uiService.showError(this, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
    }
}

void AdminWindow::beginProfileEdit() {
    if (m_admin == nullptr || m_admin->getAuth() == nullptr || ui->profileTable == nullptr) {
        return;
    }
    if (QTableWidgetItem *passItem = ui->profileTable->item(std::to_underlying(AdminProfileRow::Password), kProfileValueCol)) {
        passItem->setText(QString::fromStdString(m_admin->getAuth()->getPassword()));
    }
    ui->profileTable->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    ui->profileTable->setCurrentCell(0, kProfileValueCol);
    ui->profileTable->editItem(ui->profileTable->item(0, kProfileValueCol));
}

void AdminWindow::saveProfileChanges() {
    if (m_admin == nullptr || ui->profileTable == nullptr) {
        return;
    }
    const auto readVal = [this](AdminProfileRow row) -> QString {
        const int idx = std::to_underlying(row);
        if (idx >= ui->profileTable->rowCount()) {
            return QString();
        }
        QTableWidgetItem *item = ui->profileTable->item(idx, kProfileValueCol);
        return (item != nullptr) ? item->text().trimmed() : QString();
    };
    try {
        if (m_admin->getAuth() != nullptr) {
            const QString newLogin = readVal(AdminProfileRow::Login);
            const QString newPass = readVal(AdminProfileRow::Password);
            if (!newLogin.isEmpty()) {
                m_admin->getAuth()->setLogin(newLogin.toStdString());
            }
            if (!newPass.isEmpty() && newPass != kPasswordMask) {
                m_admin->getAuth()->setPassword(newPass.toStdString());
            }
            m_publisher.syncAuthIndex(m_admin);
        }
        const QString newName = readVal(AdminProfileRow::Name);
        if (!newName.isEmpty()) {
            m_admin->setName(newName.toStdString());
        }
        m_admin->setFirstName(readVal(AdminProfileRow::FirstName).toStdString());
        m_admin->setLastName(readVal(AdminProfileRow::LastName).toStdString());
    } catch (const PublishingSystemException &ex) {
        m_uiService.showError(this, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
        return;
    }
    ui->profileTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    if (QTableWidgetItem *passItem = ui->profileTable->item(std::to_underlying(AdminProfileRow::Password), kProfileValueCol)) {
        passItem->setText(kPasswordMask);
    }
    m_uiService.showInfo(this, QStringLiteral("Сохранено"), QStringLiteral("Профиль обновлён"));
}

void AdminWindow::showAccountDialog() {
    if (!m_uiService.confirmAction(this, QStringLiteral("Удаление аккаунта"),
                                   QStringLiteral("Удалить учётную запись администратора?"))) {
        return;
    }
    deleteCurrentAdminAccount();
}

void AdminWindow::deleteCurrentAdminAccount() {
    if (m_admin == nullptr) {
        return;
    }
    try {
        m_publisher.removePerson(m_admin->getId());
    } catch (const PublishingSystemException &ex) {
        m_uiService.showError(this, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
        return;
    }
    m_admin = nullptr;
    m_uiService.switchToLoginWindow(this);
}

void AdminWindow::showOrderDialog(Order *ord) {
    if (ord == nullptr) {
        return;
    }
    const int orderNum = registerOrderNum(ord);
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Заказ №%1").arg(orderNum));
    auto *lay = new QVBoxLayout(&dlg);

    const QString info = QStringLiteral(
                             "Заказ №%1\nДата оформления: %2\nСрок выполнения: %3\n"
                             "Статус: %4\nИздание: %5\nСтоимость: %6 BYN")
                             .arg(orderNum)
                             .arg(m_uiService.formatDate(ord->getOrderDate()))
                             .arg(m_uiService.formatDate(ord->getDeadline()))
                             .arg(m_uiService.orderStatusLabel(ord->getStatus()))
                             .arg(m_uiService.itemTypeLabel(ord->getItem()))
                             .arg(QString::number(static_cast<double>(ord->getPayment()), 'f', 2));
    auto *lbl = new QLabel(info, &dlg);
    lbl->setWordWrap(true);
    lay->addWidget(lbl);

    auto *btnClose = new QPushButton(QStringLiteral("Закрыть"), &dlg);
    lay->addWidget(btnClose);
    connect(btnClose, &QPushButton::clicked, &dlg, &QDialog::accept);
    dlg.exec();
}

void AdminWindow::showItemDialog(Item *itemPtr) {
    if (itemPtr == nullptr) {
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Карточка издания"));
    auto *lay = new QVBoxLayout(&dlg);

    auto *lbl = new QLabel(m_uiService.formatItemSummary(itemPtr, true), &dlg);
    lbl->setWordWrap(true);
    lay->addWidget(lbl);

    auto *filesList = new QListWidget(&dlg);
    m_uiService.populateAttachmentsList(filesList, itemPtr->getAttachments(), QStringLiteral("Файлы не прикреплены"));
    lay->addWidget(filesList);

    auto *btnOpen = new QPushButton(QStringLiteral("Открыть файл"), &dlg);
    btnOpen->setEnabled(!itemPtr->getAttachments().empty());
    lay->addWidget(btnOpen);
    connect(btnOpen, &QPushButton::clicked, &dlg, [&dlg, filesList, this]() {
        m_uiService.openAttachmentFromList(&dlg, filesList);
    });

    dlg.exec();
}
