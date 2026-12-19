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

    enum class AdminProfileRow : int {
        Login = 0,
        Password = 1,
        Name = 2,
        FirstName = 3,
        LastName = 4
    };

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

    bool isCheckedSafe(const QCheckBox *box) noexcept {
        return box != nullptr && box->isChecked();
    }

    struct MagazineFormWidgets {
        QLineEdit *titleEdit = nullptr;
        QLineEdit *fieldEdit = nullptr;
        QSpinBox *pagesSpin = nullptr;
        QSpinBox *issueSpin = nullptr;
        QSpinBox *yearSpin = nullptr;
        QDoubleSpinBox *priceSpin = nullptr;
    };

    void submitMagazineDialog(QDialog &dlg,
                              Publisher &publisher,
                              UiService &uiService,
                              const MagazineFormWidgets &w,
                              const std::function<void()> &onPublished) {
        try {
            MagazineSpec spec;
            spec.title = w.titleEdit->text().trimmed().toStdString();
            spec.field = w.fieldEdit->text().trimmed().toStdString();
            spec.pageCount = w.pagesSpin->value();
            spec.issue = w.issueSpin->value();
            spec.year = w.yearSpin->value();
            spec.customPrice = w.priceSpin->value();
            publisher.createAndPublishMagazine(spec);
            WorkStorage storage;
            storage.syncFromPublisher(publisher);
            onPublished();
            dlg.accept();
        } catch (const PublishingSystemException &ex) {
            uiService.showError(&dlg, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
        }
    }

    void submitAdminDialog(QDialog &dlg,
                           Publisher &publisher,
                           Admin *actor,
                           UiService &uiService,
                           QLineEdit *loginEdit,
                           QLineEdit *passEdit,
                           QLineEdit *nameEdit,
                           const std::function<void()> &onCreated) {
        try {
            CreateAdminRequest req{
                actor,
                loginEdit->text().trimmed().toStdString(),
                passEdit->text().toStdString(),
                nameEdit->text().trimmed().toStdString(),
                "",
                ""
            };
            publisher.createAdminAccount(req);
            UserStorage storage;
            storage.syncFromPublisher(publisher);
            onCreated();
            dlg.accept();
        } catch (const PublishingSystemException &ex) {
            uiService.showError(&dlg, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
        }
    }

}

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
    m_uiService.prepareProfileTable(ui->profileTable);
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
            showOrderDialog(orderFromRow(row));
        });
    }

    if (ui->openExecAttachmentButton != nullptr) {
        connect(ui->openExecAttachmentButton, &QPushButton::clicked, this, &AdminWindow::openSelectedOrderAttachment);
    }
    if (ui->saveStagesButton != nullptr) {
        connect(ui->saveStagesButton, &QPushButton::clicked, this, &AdminWindow::saveStagesForSelectedOrder);
    }
    if (ui->completeOrderButton != nullptr) {
        connect(ui->completeOrderButton, &QPushButton::clicked, this, &AdminWindow::completeSelectedOrder);
    }

    if (ui->btnAddMagazine != nullptr) {
        connect(ui->btnAddMagazine, &QPushButton::clicked, this, &AdminWindow::showAddMagazineDialog);
    }
    if (ui->btnMonthlyReport != nullptr) {
        connect(ui->btnMonthlyReport, &QPushButton::clicked, this, &AdminWindow::showMonthlyReportDialog);
    }
    if (ui->catalogSearch != nullptr) {
        connect(ui->catalogSearch, &QLineEdit::textChanged, this, &AdminWindow::refreshCatalog);
    }
    if (ui->catalogTable != nullptr) {
        connect(ui->catalogTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
            showItemDialog(catalogItemFromRow(row));
        });
    }

    if (ui->btnAddAdmin != nullptr) {
        connect(ui->btnAddAdmin, &QPushButton::clicked, this, &AdminWindow::showAddAdminDialog);
    }

    const auto bindBtn = [this](QPushButton *btn, auto slotFn) {
        if (btn != nullptr) {
            connect(btn, &QPushButton::clicked, this, [this, slotFn]() { (this->*slotFn)(); });
        }
    };
    bindBtn(ui->btnEdit, &AdminWindow::beginProfileEdit);
    bindBtn(ui->btnSave, &AdminWindow::saveProfileChanges);
    bindBtn(ui->btnDeleteAccount, &AdminWindow::showAccountDialog);
}

Order *AdminWindow::orderFromRow(int row) const {
    if (ui->execOrdersTable == nullptr || row < 0 || row >= ui->execOrdersTable->rowCount()) {
        return nullptr;
    }
    const QTableWidgetItem *numItem = ui->execOrdersTable->item(row, kOrderNumCol);
    if (numItem == nullptr) {
        return nullptr;
    }
    if (auto *ord = numItem->data(Qt::UserRole).value<Order *>()) {
        return ord;
    }
    return m_publisher.findOrder(numItem->text().toInt());
}

Order *AdminWindow::selectedOrder() const {
    if (ui->execOrdersTable == nullptr) {
        return nullptr;
    }
    return orderFromRow(ui->execOrdersTable->currentRow());
}

Item *AdminWindow::catalogItemFromRow(int row) const {
    return m_rowToCatalogItem.value(row, nullptr);
}

void AdminWindow::onOrderSelectionChanged() {
    Order *ord = selectedOrder();
    loadStagesForOrder(ord);
    refreshAttachmentsForOrder(ord);
}

void AdminWindow::loadStagesForOrder(Order *ord) {
    QList<bool> states(kStagesCount, false);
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
        isCheckedSafe(ui->execStage1Check),
        isCheckedSafe(ui->execStage2Check),
        isCheckedSafe(ui->execStage3Check)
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

    int row = 0;
    for (Order *ord : m_publisher.getOrders()) {
        if (ord == nullptr) {
            continue;
        }
        const int orderId = ord->getId();
        const QString itemTitle = (ord->getItem() != nullptr)
                                      ? QString::fromStdString(ord->getItem()->getTitle())
                                      : m_uiService.itemTypeLabel(nullptr);

        auto *numCell = new QTableWidgetItem(QString::number(orderId));
        numCell->setData(Qt::UserRole, QVariant::fromValue(ord));

        ui->execOrdersTable->insertRow(row);
        ui->execOrdersTable->setItem(row, kOrderNumCol, numCell);
        ui->execOrdersTable->setItem(row, kOrderTitleCol, new QTableWidgetItem(itemTitle));
        ui->execOrdersTable->setItem(row, kOrderStatusCol, new QTableWidgetItem(m_uiService.orderStatusLabel(ord->getStatus())));
        ui->execOrdersTable->setItem(row, kOrderDeadlineCol, new QTableWidgetItem(m_uiService.formatDate(ord->getDeadline())));
        ui->execOrdersTable->setItem(row, kOrderPaymentCol, new QTableWidgetItem(UiService::formatByn(ord->getPayment())));

        auto *btnDetails = new QPushButton(QStringLiteral("Подробнее"), ui->execOrdersTable);
        connect(btnDetails, &QPushButton::clicked, this, [this, ord]() { showOrderDialog(ord); });
        ui->execOrdersTable->setCellWidget(row, kOrderDetailsCol, btnDetails);

        auto *btnCancel = new QPushButton(QStringLiteral("Отменить"), ui->execOrdersTable);
        const bool canCancel = (ord->getStatus() != OrderStatus::Done
                                && ord->getStatus() != OrderStatus::Cancelled);
        btnCancel->setEnabled(canCancel);
        connect(btnCancel, &QPushButton::clicked, this, [this, orderId]() { cancelOrderById(orderId); });
        ui->execOrdersTable->setCellWidget(row, kOrderCancelCol, btnCancel);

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
        ui->catalogTable->setItem(row, kCatalogPriceCol, new QTableWidgetItem(UiService::formatByn(it->calculatePrice())));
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

    const QString loginStr = (m_admin->getAuth() != nullptr)
                                 ? QString::fromStdString(m_admin->getAuth()->getLogin())
                                 : QString();
    m_uiService.setProfileValue(ui->profileTable, std::to_underlying(AdminProfileRow::Login), loginStr);
    m_uiService.setProfileValue(ui->profileTable, std::to_underlying(AdminProfileRow::Password), UiService::passwordMask());
    m_uiService.setProfileValue(ui->profileTable, std::to_underlying(AdminProfileRow::Name), QString::fromStdString(m_admin->getName()));
    m_uiService.setProfileValue(ui->profileTable, std::to_underlying(AdminProfileRow::FirstName), QString::fromStdString(m_admin->getFirstName()));
    m_uiService.setProfileValue(ui->profileTable, std::to_underlying(AdminProfileRow::LastName), QString::fromStdString(m_admin->getLastName()));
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

    MagazineFormWidgets w;
    w.titleEdit = new QLineEdit(&dlg);
    w.fieldEdit = new QLineEdit(&dlg);
    w.pagesSpin = new QSpinBox(&dlg);
    w.pagesSpin->setRange(kMinPages, kMaxPages);
    w.pagesSpin->setValue(kDefaultPages);
    w.issueSpin = new QSpinBox(&dlg);
    w.issueSpin->setRange(kMinIssue, kMaxIssue);
    w.issueSpin->setValue(kMinIssue);
    w.yearSpin = new QSpinBox(&dlg);
    w.yearSpin->setRange(kMinYear, kMaxYear);
    w.yearSpin->setValue(kDefaultYear);
    w.priceSpin = new QDoubleSpinBox(&dlg);
    w.priceSpin->setRange(-1.0, kMaxPrice);
    w.priceSpin->setValue(-1.0);

    form->addRow(QStringLiteral("Название*:"), w.titleEdit);
    form->addRow(QStringLiteral("Рубрика:"), w.fieldEdit);
    form->addRow(QStringLiteral("Страниц:"), w.pagesSpin);
    form->addRow(QStringLiteral("Номер выпуска:"), w.issueSpin);
    form->addRow(QStringLiteral("Год:"), w.yearSpin);
    form->addRow(QStringLiteral("Цена (-1 = авто):"), w.priceSpin);
    lay->addLayout(form);

    auto *btnOk = new QPushButton(QStringLiteral("Опубликовать"), &dlg);
    lay->addWidget(btnOk);
    connect(btnOk, &QPushButton::clicked, &dlg, [this, &dlg, w]() {
        submitMagazineDialog(dlg, m_publisher, m_uiService, w, [this]() { refreshCatalog(); });
    });
    dlg.exec();
}

void AdminWindow::showMonthlyReportDialog() {
    double total = 0.0;
    for (const Order *ord : m_publisher.getOrders()) {
        if (ord != nullptr && ord->getStatus() != OrderStatus::Cancelled) {
            total += ord->getPayment();
        }
    }
    m_uiService.showInfo(this, QStringLiteral("Отчёт"),
                         QStringLiteral("Оборот по активным и выполненным заказам: %1 BYN")
                             .arg(UiService::formatByn(total)));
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
    connect(btnOk, &QPushButton::clicked, &dlg, [this, &dlg, loginEdit, passEdit, nameEdit]() {
        submitAdminDialog(dlg, m_publisher, m_admin, m_uiService, loginEdit, passEdit, nameEdit,
                          [this]() { refreshUsers(); });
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
    m_uiService.beginProfileTableEdit(ui->profileTable, QString::fromStdString(m_admin->getAuth()->getPassword()));
}

void AdminWindow::saveProfileChanges() {
    if (m_admin == nullptr || ui->profileTable == nullptr) {
        return;
    }
    const auto readVal = [this](AdminProfileRow row) {
        return m_uiService.readProfileValue(ui->profileTable, std::to_underlying(row));
    };
    try {
        if (m_admin->getAuth() != nullptr) {
            const QString newLogin = readVal(AdminProfileRow::Login);
            const QString newPass = readVal(AdminProfileRow::Password);
            if (!newLogin.isEmpty()) {
                m_admin->getAuth()->setLogin(newLogin.toStdString());
            }
            if (!newPass.isEmpty() && newPass != UiService::passwordMask()) {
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
    m_uiService.finishProfileTableEdit(ui->profileTable);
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
    const int orderId = ord->getId();
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Заказ №%1").arg(orderId));
    auto *lay = new QVBoxLayout(&dlg);

    const QString info = QStringLiteral(
                             "Заказ №%1\nДата оформления: %2\nСрок выполнения: %3\n"
                             "Статус: %4\nИздание: %5\nСтоимость: %6 BYN")
                             .arg(orderId)
                             .arg(m_uiService.formatDate(ord->getOrderDate()))
                             .arg(m_uiService.formatDate(ord->getDeadline()))
                             .arg(m_uiService.orderStatusLabel(ord->getStatus()))
                             .arg(m_uiService.itemTypeLabel(ord->getItem()))
                             .arg(UiService::formatByn(ord->getPayment()));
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
