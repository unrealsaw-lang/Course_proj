#include "Ui/UserPage.h"
#include "ui_UserPage.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>
#include <vector>

#include <QCalendarWidget>
#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

#include "Admin.h"
#include "AttachmentService.h"
#include "AuthorizationInfo.h"
#include "CatalogService.h"
#include "Client.h"
#include "Collection.h"
#include "OrderService.h"
#include "PublishingSystemException.h"
#include "UserStorage.h"

namespace {

    constexpr int kMinWindowWidth = 860;
    constexpr int kMinWindowHeight = 560;
    constexpr double kDefaultDepositAmount = 100.0;
    constexpr double kMinDepositAmount = 0.01;
    constexpr double kMaxDepositAmount = 100000000.0;
    constexpr int kMoneyDecimals = 2;
    constexpr int kDefaultQuantity = 1;
    constexpr int kMinQuantity = 1;
    constexpr int kMaxQuantity = 9999;
    constexpr int kMaxPageCount = 99999;
    constexpr int kMinYear = 1900;
    constexpr int kMaxYear = 2027;
    constexpr int kDefaultDeadlineDays = 7;
    constexpr int kMaxTitleLength = 60;
    constexpr int kOrderNumberCol = 0;
    constexpr int kCatalogDetailsCol = 4;
    constexpr int kCatalogQuantityColumn = 5;
    constexpr int kCatalogOrderCol = 6;
    constexpr int kOrderDetailsCol = 5;
    constexpr int kOrderCancelCol = 6;
    constexpr int kProfileLabelColumn = 0;
    constexpr int kProfileValueColumn = 1;

    enum class ClientTabIndex : int {
        Order = 0,
        Catalog = 1,
        Balance = 2,
        Profile = 3
    };

    enum class ProfileRow : int {
        Login = 0,
        Password = 1,
        Name = 2,
        FirstName = 3,
        LastName = 4,
        Address = 5
    };

    const QString kPasswordMask = QStringLiteral("********");

    CustomOrderSpec::Kind mapOrderKind(const QString &kindText) {
        using Kind = CustomOrderSpec::Kind;
        if (kindText == QStringLiteral("Книга")) {
            return Kind::Book;
        }
        if (kindText == QStringLiteral("Статья")) {
            return Kind::Article;
        }
        if (kindText == QStringLiteral("Журнал")) {
            return Kind::Magazine;
        }
        return Kind::Custom;
    }

    QString formatMoney(double value) {
        return QString::number(value, 'f', kMoneyDecimals);
    }

    QString defaultTitleForKind(const QString &kind) {
        static const std::map<QString, QString> kTitles{
            {QStringLiteral("Книга"), QStringLiteral("Заказная книга")},
            {QStringLiteral("Статья"), QStringLiteral("Заказная статья")},
            {QStringLiteral("Журнал"), QStringLiteral("Корпоративный журнал")},
            {QStringLiteral("Индивидуальный"), QStringLiteral("Индивидуальный заказ")}
        };
        const auto it = kTitles.find(kind);
        return (it != kTitles.end()) ? it->second : QStringLiteral("Индивидуальный заказ");
    }

    struct OrderDialogWidgets {
        QComboBox *typeCombo = nullptr;
        QLineEdit *titleEdit = nullptr;
        QPushButton *deadlineBtn = nullptr;
        QLineEdit *fieldEdit = nullptr;
        QLabel *countLabel = nullptr;
        QSpinBox *countSpin = nullptr;
        QLabel *yearLabel = nullptr;
        QSpinBox *yearSpin = nullptr;
        QComboBox *paperCombo = nullptr;
        QComboBox *bindingCombo = nullptr;
        QCheckBox *glossyCheck = nullptr;
        QCheckBox *doubleSidedCheck = nullptr;
        QCheckBox *colorPrintCheck = nullptr;
        QLineEdit *noteEdit = nullptr;
        QListWidget *attList = nullptr;
    };

    void updateOrderFieldsByType(const OrderDialogWidgets &w, const QString &typeName) {
        const bool isArticle = (typeName == QStringLiteral("Статья"));
        const bool isCustom = (typeName == QStringLiteral("Индивидуальный"));
        const bool hasFieldAndYear = (typeName == QStringLiteral("Книга")
                                      || typeName == QStringLiteral("Статья")
                                      || typeName == QStringLiteral("Журнал"));

        w.fieldEdit->setEnabled(hasFieldAndYear);
        w.yearSpin->setEnabled(hasFieldAndYear);
        w.yearLabel->setEnabled(hasFieldAndYear);
        w.countLabel->setText(isArticle ? QStringLiteral("Томов:") : QStringLiteral("Страниц:"));
        w.countSpin->setEnabled(!isArticle);
        w.paperCombo->setEnabled(true);
        w.bindingCombo->setEnabled(typeName == QStringLiteral("Книга") || isCustom);
        w.glossyCheck->setEnabled(typeName == QStringLiteral("Книга")
                                  || typeName == QStringLiteral("Журнал")
                                  || isCustom);
    }

    void refreshPendingList(QListWidget *attList, const QList<Attachment> &pending) {
        attList->clear();
        if (pending.isEmpty()) {
            attList->addItem(QStringLiteral("Прикреплённые файлы отобразятся здесь"));
            return;
        }
        for (const Attachment &att : pending) {
            attList->addItem(QStringLiteral("%1 (%2)").arg(
                att.originalName, AttachmentManager::formatSize(att.sizeBytes)));
        }
    }

    void pickDeadline(QDialog &dlg, UiService &uiService, QDate &selectedDeadline, QPushButton *deadlineBtn) {
        QDialog calDlg(&dlg);
        calDlg.setWindowTitle(QStringLiteral("Выбор срока"));
        auto *lay = new QVBoxLayout(&calDlg);
        auto *cal = new QCalendarWidget(&calDlg);
        const QDate today = QDate::currentDate();
        cal->setMinimumDate(today);
        cal->setSelectedDate((selectedDeadline.isValid() && selectedDeadline >= today)
                                 ? selectedDeadline
                                 : today.addDays(kDefaultDeadlineDays));
        auto *btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &calDlg);
        lay->addWidget(cal);
        lay->addWidget(btns);
        QObject::connect(btns, &QDialogButtonBox::accepted, &calDlg, &QDialog::accept);
        QObject::connect(btns, &QDialogButtonBox::rejected, &calDlg, &QDialog::reject);

        if (calDlg.exec() != QDialog::Accepted) {
            return;
        }
        if (cal->selectedDate() < today) {
            uiService.showError(&dlg, QStringLiteral("Срок"),
                                QStringLiteral("Нельзя выбрать дату раньше сегодняшнего дня"));
            return;
        }
        selectedDeadline = cal->selectedDate();
        deadlineBtn->setText(QStringLiteral("Срок: %1").arg(selectedDeadline.toString(QStringLiteral("dd.MM.yyyy"))));
    }

    void addPendingFiles(QDialog &dlg, UiService &uiService, QList<Attachment> &pending, QListWidget *attList) {
        const QStringList paths = QFileDialog::getOpenFileNames(
            &dlg, QStringLiteral("Выберите файлы (до 10 МБ каждый, макс. 5 файлов)"));
        for (const QString &path : paths) {
            try {
                AttachmentManager::validateFile(path, pending.size());
                pending.append(AttachmentManager::copyToStorage(path));
            } catch (const PublishingSystemException &ex) {
                uiService.showError(&dlg, QStringLiteral("Вложение"), QString::fromStdString(ex.what()));
            }
        }
        refreshPendingList(attList, pending);
    }

    void removePendingFile(QList<Attachment> &pending, QListWidget *attList) {
        const int row = attList->currentRow();
        if (row >= 0 && row < pending.size()) {
            QFile::remove(pending[row].storedPath);
            pending.removeAt(row);
            refreshPendingList(attList, pending);
        }
    }

    CustomOrderSpec buildOrderSpec(const OrderDialogWidgets &w, QString &outKind, QString &outTitle) {
        outKind = w.typeCombo->currentText();
        const QString trimmedTitle = w.titleEdit->text().trimmed();
        outTitle = trimmedTitle.isEmpty() ? defaultTitleForKind(outKind) : trimmedTitle.left(kMaxTitleLength);

        CustomOrderSpec spec;
        spec.kind = mapOrderKind(outKind);
        spec.title = outTitle.toStdString();
        spec.field = w.fieldEdit->text().trimmed().toStdString();
        spec.comment = w.noteEdit->text().trimmed().toStdString();
        spec.count = w.countSpin->value();
        spec.year = w.yearSpin->value();
        spec.quantity = kDefaultQuantity;
        spec.pageFormat = static_cast<PageFormat>(w.paperCombo->currentData().toInt());
        spec.hardBinding = (w.bindingCombo->currentText() == QStringLiteral("Твёрдый переплёт"));
        spec.glossyCover = w.glossyCheck->isChecked();
        spec.colorPrint = w.colorPrintCheck->isChecked();
        spec.twoSided = w.doubleSidedCheck->isChecked();
        return spec;
    }

    QString formatOrderParams(const OrderDialogWidgets &w, const CustomOrderSpec &spec) {
        QStringList paramsList{QStringLiteral("Формат: %1").arg(w.paperCombo->currentText())};
        if (spec.kind == CustomOrderSpec::Kind::Book || spec.kind == CustomOrderSpec::Kind::Custom) {
            paramsList << QStringLiteral("Переплёт: %1").arg(w.bindingCombo->currentText());
        }
        if (spec.glossyCover) {
            paramsList << QStringLiteral("Глянцевая обложка");
        }
        if (spec.twoSided) {
            paramsList << QStringLiteral("Двусторонняя печать");
        }
        if (spec.colorPrint) {
            paramsList << QStringLiteral("Цветная печать");
        }
        return paramsList.join(QStringLiteral(", "));
    }

}

MainWindow::MainWindow(Publisher &publisher, Client *client, QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , m_publisher(publisher)
    , m_currentUser(client)
    , m_uiService(publisher) {
    ui->setupUi(this);
    setMinimumSize(kMinWindowWidth, kMinWindowHeight);

    for (QPushButton *btn : {
             ui->orderTabButton,
             ui->catalogTabButton,
             ui->balanceTabButton,
             ui->profileTabButton,
             ui->logoutButton
         }) {
        if (btn != nullptr) {
            btn->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        }
    }

    if (ui->roleBadgeLabel != nullptr) {
        ui->roleBadgeLabel->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    }

    prepareProfileCells();

    if (ui->cancelOrderButton != nullptr) {
        ui->cancelOrderButton->hide();
    }

    m_navTabs = {
        ui->orderTabButton,
        ui->catalogTabButton,
        ui->balanceTabButton,
        ui->profileTabButton
    };

    bindSignals();
    switchTab(std::to_underlying(ClientTabIndex::Order), ui->orderPage);

    refreshBalance();
    refreshCatalog();
    refreshProfile();
    refreshOrders();
}

MainWindow::~MainWindow() {
    delete ui;
}

void MainWindow::prepareProfileCells() {
    if (ui->profileTable == nullptr) {
        return;
    }
    for (int row = 0; row < ui->profileTable->rowCount(); ++row) {
        if (ui->profileTable->item(row, kProfileLabelColumn) == nullptr) {
            ui->profileTable->setItem(row, kProfileLabelColumn, new QTableWidgetItem());
        }
        if (QTableWidgetItem *labelItem = ui->profileTable->item(row, kProfileLabelColumn)) {
            Qt::ItemFlags labelFlags = labelItem->flags();
            labelFlags &= ~Qt::ItemIsEditable;
            labelItem->setFlags(labelFlags);
        }
        if (ui->profileTable->item(row, kProfileValueColumn) == nullptr) {
            ui->profileTable->setItem(row, kProfileValueColumn, new QTableWidgetItem());
        }
    }
}

void MainWindow::updateTabStates(int activeIndex) {
    for (int i = 0; i < m_navTabs.size(); ++i) {
        if (m_navTabs[i] != nullptr) {
            m_navTabs[i]->setChecked(i == activeIndex);
        }
    }
}

void MainWindow::switchTab(int index, QWidget *page) {
    updateTabStates(index);
    if (ui->pagesStack != nullptr && page != nullptr) {
        ui->pagesStack->setCurrentWidget(page);
    }
}

void MainWindow::bindSignals() {
    if (ui->orderTabButton != nullptr) {
        connect(ui->orderTabButton, &QPushButton::clicked, this, [this]() {
            refreshOrders();
            switchTab(std::to_underlying(ClientTabIndex::Order), ui->orderPage);
        });
    }
    if (ui->catalogTabButton != nullptr) {
        connect(ui->catalogTabButton, &QPushButton::clicked, this, [this]() {
            const QString filter = (ui->catalogSearchEdit != nullptr) ? ui->catalogSearchEdit->text() : QString();
            refreshCatalog(filter);
            switchTab(std::to_underlying(ClientTabIndex::Catalog), ui->catalogPage);
        });
    }
    if (ui->balanceTabButton != nullptr) {
        connect(ui->balanceTabButton, &QPushButton::clicked, this, [this]() {
            refreshBalance();
            switchTab(std::to_underlying(ClientTabIndex::Balance), ui->balancePage);
        });
    }
    if (ui->profileTabButton != nullptr) {
        connect(ui->profileTabButton, &QPushButton::clicked, this, [this]() {
            refreshProfile();
            switchTab(std::to_underlying(ClientTabIndex::Profile), ui->profilePage);
        });
    }
    if (ui->logoutButton != nullptr) {
        connect(ui->logoutButton, &QPushButton::clicked, this, [this]() {
            m_uiService.switchToLoginWindow(this);
        });
    }
    if (ui->addOrderButton != nullptr) {
        connect(ui->addOrderButton, &QPushButton::clicked, this, &MainWindow::showOrderDialog);
    }
    if (ui->ordersTable != nullptr) {
        connect(ui->ordersTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
            showOrderDialogInfo(orderFromRow(row));
        });
    }
    if (ui->cancelOrderButton != nullptr) {
        connect(ui->cancelOrderButton, &QPushButton::clicked, this, [this]() {
            Order *ord = selectedOrder();
            if (ord == nullptr) {
                m_uiService.showInfo(this, QStringLiteral("Заказы"), QStringLiteral("Выберите заказ в таблице"));
                return;
            }
            cancelOrderById(ord->getId());
        });
    }
    if (ui->catalogTable != nullptr) {
        connect(ui->catalogTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
            Item *itemPtr = m_rowToItem.value(row, nullptr);
            if (itemPtr == nullptr) {
                return;
            }
            auto *spin = qobject_cast<QSpinBox *>(ui->catalogTable->cellWidget(row, kCatalogQuantityColumn));
            showItemDialog(itemPtr, (spin != nullptr) ? spin->value() : kDefaultQuantity);
        });
    }
    if (ui->catalogSearchEdit != nullptr) {
        connect(ui->catalogSearchEdit, &QLineEdit::textChanged, this, &MainWindow::refreshCatalog);
    }
    if (ui->depositBalanceButton != nullptr) {
        connect(ui->depositBalanceButton, &QPushButton::clicked, this, &MainWindow::depositToBalance);
    }
    if (ui->withdrawBalanceButton != nullptr) {
        connect(ui->withdrawBalanceButton, &QPushButton::clicked, this, &MainWindow::withdrawBalance);
    }
    if (ui->editProfileButton != nullptr) {
        connect(ui->editProfileButton, &QPushButton::clicked, this, &MainWindow::beginProfileEdit);
    }
    if (ui->saveProfileButton != nullptr) {
        connect(ui->saveProfileButton, &QPushButton::clicked, this, &MainWindow::saveProfileChanges);
    }
    if (ui->accountManageButton != nullptr) {
        connect(ui->accountManageButton, &QPushButton::clicked, this, &MainWindow::showAccountDialog);
    }
}

void MainWindow::cancelOrderById(int orderId) {
    if (!m_uiService.confirmAction(this, QStringLiteral("Отмена заказа"),
                                   QStringLiteral("Вы уверены? Это действие нельзя отменить"))) {
        return;
    }
    try {
        m_publisher.cancelOrder(orderId, dynamic_cast<Admin *>(m_currentUser));
        refreshOrders();
        refreshBalance();
        m_uiService.showInfo(this, QStringLiteral("Заказы"), QStringLiteral("Заказ отменён"));
    } catch (const PublishingSystemException &ex) {
        m_uiService.showError(this, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
    }
}

void MainWindow::depositToBalance() {
    auto *client = dynamic_cast<Client *>(m_currentUser);
    if (client == nullptr) {
        return;
    }
    bool ok = false;
    const double amount = QInputDialog::getDouble(
        this,
        QStringLiteral("Пополнение баланса"),
        QStringLiteral("Введите сумму пополнения:"),
        kDefaultDepositAmount,
        kMinDepositAmount,
        kMaxDepositAmount,
        kMoneyDecimals,
        &ok);
    if (!ok) {
        return;
    }
    try {
        client->deposit(amount);
        UserStorage().syncFromPublisher(m_publisher);
        refreshBalance();
        m_uiService.showInfo(this, QStringLiteral("Баланс"),
                             QStringLiteral("Баланс пополнен на %1").arg(formatMoney(amount)));
    } catch (const PublishingSystemException &ex) {
        m_uiService.showError(this, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
    }
}

void MainWindow::withdrawBalance() {
    auto *client = dynamic_cast<Client *>(m_currentUser);
    if (client == nullptr) {
        return;
    }
    if (client->getBalance() <= 0.0) {
        m_uiService.showInfo(this, QStringLiteral("Баланс"), QStringLiteral("Баланс уже равен 0.00"));
        return;
    }
    if (!m_uiService.confirmAction(this, QStringLiteral("Вывод средств"),
                                   QStringLiteral("Вывести все средства и обнулить баланс?"))) {
        return;
    }
    try {
        client->setBalance(0.0);
        UserStorage().syncFromPublisher(m_publisher);
        refreshBalance();
        m_uiService.showInfo(this, QStringLiteral("Баланс"), QStringLiteral("Средства выведены"));
    } catch (const PublishingSystemException &ex) {
        m_uiService.showError(this, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
    }
}

void MainWindow::beginProfileEdit() {
    if (m_currentUser == nullptr || m_currentUser->getAuth() == nullptr || ui->profileTable == nullptr) {
        return;
    }
    if (QTableWidgetItem *passItem = ui->profileTable->item(std::to_underlying(ProfileRow::Password), kProfileValueColumn)) {
        passItem->setText(QString::fromStdString(m_currentUser->getAuth()->getPassword()));
    }
    ui->profileTable->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    ui->profileTable->setCurrentCell(0, kProfileValueColumn);
    if (QTableWidgetItem *firstItem = ui->profileTable->item(0, kProfileValueColumn)) {
        ui->profileTable->editItem(firstItem);
    }
}

void MainWindow::saveProfileChanges() {
    if (m_currentUser == nullptr || ui->profileTable == nullptr) {
        return;
    }

    const auto readProfileValue = [this](ProfileRow row) -> QString {
        const QTableWidgetItem *item = ui->profileTable->item(std::to_underlying(row), kProfileValueColumn);
        return (item != nullptr) ? item->text().trimmed() : QString();
    };

    try {
        const QString newLogin = readProfileValue(ProfileRow::Login);
        const QString newPass = readProfileValue(ProfileRow::Password);
        if (m_currentUser->getAuth() != nullptr) {
            if (!newLogin.isEmpty()) {
                m_currentUser->getAuth()->setLogin(newLogin.toStdString());
            }
            if (!newPass.isEmpty() && newPass != kPasswordMask) {
                m_currentUser->getAuth()->setPassword(newPass.toStdString());
            }
            m_publisher.syncAuthIndex(m_currentUser);
        }
        const QString newName = readProfileValue(ProfileRow::Name);
        if (!newName.isEmpty()) {
            m_currentUser->setName(newName.toStdString());
        }
        m_currentUser->setFirstName(readProfileValue(ProfileRow::FirstName).toStdString());
        m_currentUser->setLastName(readProfileValue(ProfileRow::LastName).toStdString());
        if (auto *client = dynamic_cast<Client *>(m_currentUser)) {
            client->setAddress(readProfileValue(ProfileRow::Address).toStdString());
        }
        UserStorage().syncFromPublisher(m_publisher);
    } catch (const PublishingSystemException &ex) {
        m_uiService.showError(this, QStringLiteral("Ошибка сохранения"), QString::fromStdString(ex.what()));
        return;
    }

    ui->profileTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    if (QTableWidgetItem *passItem = ui->profileTable->item(std::to_underlying(ProfileRow::Password), kProfileValueColumn)) {
        passItem->setText(kPasswordMask);
    }
    m_uiService.showInfo(this, QStringLiteral("Сохранено"), QStringLiteral("Данные профиля обновлены"));
}

void MainWindow::deleteCurrentAccount() {
    if (m_currentUser == nullptr) {
        return;
    }
    try {
        m_publisher.removePerson(m_currentUser->getId());
    } catch (const PublishingSystemException &ex) {
        m_uiService.showError(this, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
        return;
    }
    m_currentUser = nullptr;
    m_uiService.switchToLoginWindow(this);
}

void MainWindow::showOrderDialog() {
    auto *client = dynamic_cast<Client *>(m_currentUser);
    if (client == nullptr) {
        m_uiService.showError(this, QStringLiteral("Заказ"), QStringLiteral("Войдите как клиент для оформления заказа"));
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Оформление заказа"));
    dlg.setMinimumWidth(680);
    dlg.resize(780, 440);

    QDate selectedDeadline = QDate::currentDate().addDays(kDefaultDeadlineDays);
    QList<Attachment> pendingAttachments;

    auto *mainLay = new QVBoxLayout(&dlg);
    auto *grid = new QGridLayout();
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(8);
    grid->setColumnStretch(1, 1);
    grid->setColumnStretch(3, 1);

    OrderDialogWidgets w;
    w.typeCombo = new QComboBox(&dlg);
    w.typeCombo->addItems({
        QStringLiteral("Книга"), QStringLiteral("Статья"),
        QStringLiteral("Журнал"), QStringLiteral("Индивидуальный")
    });
    w.titleEdit = new QLineEdit(&dlg);
    w.titleEdit->setPlaceholderText(QStringLiteral("Название издания"));
    w.deadlineBtn = new QPushButton(
        QStringLiteral("Срок: %1").arg(selectedDeadline.toString(QStringLiteral("dd.MM.yyyy"))), &dlg);
    w.fieldEdit = new QLineEdit(&dlg);
    w.fieldEdit->setPlaceholderText(QStringLiteral("Область или тематика"));
    w.countLabel = new QLabel(QStringLiteral("Страниц:"), &dlg);
    w.countSpin = new QSpinBox(&dlg);
    w.countSpin->setRange(kMinQuantity, kMaxPageCount);
    w.countSpin->setValue(kDefaultQuantity);
    w.yearLabel = new QLabel(QStringLiteral("Год издания:"), &dlg);
    w.yearSpin = new QSpinBox(&dlg);
    w.yearSpin->setRange(kMinYear, kMaxYear);
    w.yearSpin->setValue(QDate::currentDate().year());
    w.paperCombo = new QComboBox(&dlg);
    w.paperCombo->addItem(QStringLiteral("A4"), std::to_underlying(PageFormat::A4));
    w.paperCombo->addItem(QStringLiteral("A5"), std::to_underlying(PageFormat::A5));
    w.paperCombo->addItem(QStringLiteral("A3"), std::to_underlying(PageFormat::A3));
    w.bindingCombo = new QComboBox(&dlg);
    w.bindingCombo->addItems({QStringLiteral("Мягкий переплёт"), QStringLiteral("Твёрдый переплёт")});

    grid->addWidget(new QLabel(QStringLiteral("Тип:"), &dlg), 0, 0);
    grid->addWidget(w.typeCombo, 0, 1);
    grid->addWidget(new QLabel(QStringLiteral("Название:"), &dlg), 0, 2);
    grid->addWidget(w.titleEdit, 0, 3);
    grid->addWidget(w.deadlineBtn, 0, 4, 1, 2);

    grid->addWidget(new QLabel(QStringLiteral("Область:"), &dlg), 1, 0);
    grid->addWidget(w.fieldEdit, 1, 1);
    grid->addWidget(w.countLabel, 1, 2);
    grid->addWidget(w.countSpin, 1, 3);
    grid->addWidget(w.yearLabel, 1, 4);
    grid->addWidget(w.yearSpin, 1, 5);

    grid->addWidget(new QLabel(QStringLiteral("Формат бумаги:"), &dlg), 2, 0);
    grid->addWidget(w.paperCombo, 2, 1);
    grid->addWidget(new QLabel(QStringLiteral("Переплёт:"), &dlg), 2, 2);
    grid->addWidget(w.bindingCombo, 2, 3, 1, 3);

    auto *checksRow = new QHBoxLayout();
    w.glossyCheck = new QCheckBox(QStringLiteral("Глянцевая обложка"), &dlg);
    w.doubleSidedCheck = new QCheckBox(QStringLiteral("Двусторонняя печать"), &dlg);
    w.colorPrintCheck = new QCheckBox(QStringLiteral("Цветная печать"), &dlg);
    checksRow->addWidget(w.glossyCheck);
    checksRow->addWidget(w.doubleSidedCheck);
    checksRow->addWidget(w.colorPrintCheck);
    checksRow->addStretch();
    grid->addLayout(checksRow, 3, 0, 1, 6);

    w.noteEdit = new QLineEdit(&dlg);
    w.noteEdit->setPlaceholderText(QStringLiteral("Примечание..."));
    grid->addWidget(new QLabel(QStringLiteral("Примечание:"), &dlg), 4, 0);
    grid->addWidget(w.noteEdit, 4, 1, 1, 5);

    auto *filesBtnsRow = new QHBoxLayout();
    auto *addFileBtn = new QPushButton(QStringLiteral("Прикрепить файл (до 10 МБ)"), &dlg);
    auto *remFileBtn = new QPushButton(QStringLiteral("Удалить файл"), &dlg);
    filesBtnsRow->addWidget(addFileBtn);
    filesBtnsRow->addWidget(remFileBtn);
    filesBtnsRow->addStretch();
    grid->addLayout(filesBtnsRow, 5, 0, 1, 6);

    w.attList = new QListWidget(&dlg);
    w.attList->setMaximumHeight(90);
    grid->addWidget(w.attList, 6, 0, 1, 6);
    mainLay->addLayout(grid);

    refreshPendingList(w.attList, pendingAttachments);
    updateOrderFieldsByType(w, w.typeCombo->currentText());

    connect(w.typeCombo, &QComboBox::currentTextChanged, &dlg, [&w](const QString &typeName) {
        updateOrderFieldsByType(w, typeName);
    });
    connect(w.deadlineBtn, &QPushButton::clicked, &dlg, [this, &dlg, &selectedDeadline, &w]() {
        pickDeadline(dlg, m_uiService, selectedDeadline, w.deadlineBtn);
    });
    connect(addFileBtn, &QPushButton::clicked, &dlg, [this, &dlg, &pendingAttachments, &w]() {
        addPendingFiles(dlg, m_uiService, pendingAttachments, w.attList);
    });
    connect(remFileBtn, &QPushButton::clicked, &dlg, [&pendingAttachments, &w]() {
        removePendingFile(pendingAttachments, w.attList);
    });

    auto *bottomRow = new QHBoxLayout();
    auto *btnClose = new QPushButton(QStringLiteral("Закрыть"), &dlg);
    auto *btnPlace = new QPushButton(QStringLiteral("Разместить заказ"), &dlg);
    bottomRow->addWidget(btnClose);
    bottomRow->addStretch();
    bottomRow->addWidget(btnPlace);
    mainLay->addLayout(bottomRow);

    connect(btnClose, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(btnPlace, &QPushButton::clicked, &dlg, [this, &dlg, client, &w, &selectedDeadline, &pendingAttachments]() {
        const QDate today = QDate::currentDate();
        if (!selectedDeadline.isValid() || selectedDeadline < today) {
            m_uiService.showError(&dlg, QStringLiteral("Срок"),
                                  QStringLiteral("Нельзя установить срок раньше текущей даты"));
            return;
        }

        QString kind;
        QString title;
        const CustomOrderSpec spec = buildOrderSpec(w, kind, title);
        const double priceDouble = std::round(m_publisher.calculateCustomOrderPrice(spec) * 100.0) / 100.0;
        const double currentBalance = client->getBalance();

        if (currentBalance + 1e-9 < priceDouble) {
            m_uiService.showError(&dlg, QStringLiteral("Недостаточно средств"),
                                  QStringLiteral("Требуется: %1, доступно на балансе: %2.")
                                      .arg(formatMoney(priceDouble), formatMoney(currentBalance)));
            return;
        }

        const QString confirmMsg = QStringLiteral(
                                       "Подтвердите оформление заказа:\n\n"
                                       "Тип: %1\nНазвание: %2\nСрок: %3\n"
                                       "Параметры: %4\nФайлов: %5\nСтоимость: %6 BYN")
                                       .arg(kind, title, selectedDeadline.toString(QStringLiteral("dd.MM.yyyy")),
                                            formatOrderParams(w, spec))
                                       .arg(pendingAttachments.size())
                                       .arg(formatMoney(priceDouble));

        if (!m_uiService.confirmAction(&dlg, QStringLiteral("Подтверждение заказа"), confirmMsg)) {
            return;
        }

        CustomOrderRequest req;
        req.client = client;
        req.spec = spec;
        req.schedule = OrderSchedule{
                                     Date{selectedDeadline.year(), selectedDeadline.month(), selectedDeadline.day()},
                                     Date{today.year(), today.month(), today.day()}};
        req.files.reserve(static_cast<std::size_t>(pendingAttachments.size()));
        for (const Attachment &att : pendingAttachments) {
            req.files.push_back(OrderAttachmentInput{
                                                     att.originalName.toStdString(), att.storedPath.toStdString(), att.sizeBytes});
        }

        try {
            Order *ord = m_publisher.createCustomClientOrder(req);
            refreshBalance();
            refreshOrders();
            m_uiService.showInfo(&dlg, QStringLiteral("Заказ создан"),
                                 QStringLiteral("Заказ №%1 оформлен").arg(ord->getId()));
            dlg.accept();
        } catch (const PublishingSystemException &ex) {
            refreshBalance();
            m_uiService.showError(&dlg, QStringLiteral("Ошибка заказа"), QString::fromStdString(ex.what()));
        }
    });

    dlg.exec();
}

void MainWindow::refreshBalance() {
    const auto *client = dynamic_cast<const Client *>(m_currentUser);
    const double bal = (client != nullptr) ? client->getBalance() : 0.0;
    if (ui->balanceValueLabel != nullptr) {
        ui->balanceValueLabel->setText(formatMoney(bal));
    }
    if (ui->balanceCurrencyLabel != nullptr) {
        ui->balanceCurrencyLabel->setText(QStringLiteral("BYN"));
    }
}

void MainWindow::placeCatalogOrder(Item *itemPtr, int quantity, QWidget *parentWidget) {
    QWidget *msgParent = (parentWidget != nullptr) ? parentWidget : this;
    auto *client = dynamic_cast<Client *>(m_currentUser);
    if (client == nullptr) {
        m_uiService.showError(msgParent, QStringLiteral("Заказ"), QStringLiteral("Войдите как клиент"));
        return;
    }
    if (itemPtr == nullptr) {
        return;
    }

    const QDate today = QDate::currentDate();
    const QDate deadlineDate = today.addDays(kDefaultDeadlineDays);
    const int qty = std::max(kMinQuantity, quantity);
    const double totalPriceDouble = std::round((itemPtr->calculatePrice() * static_cast<double>(qty)) * 100.0) / 100.0;
    const double currentBalance = client->getBalance();

    if (currentBalance + 1e-9 < totalPriceDouble) {
        m_uiService.showError(msgParent, QStringLiteral("Недостаточно средств"),
                              QStringLiteral("Требуется: %1, доступно на балансе: %2")
                                  .arg(formatMoney(totalPriceDouble), formatMoney(currentBalance)));
        return;
    }

    const QString confirmText = QStringLiteral(
                                    "Оформить заказ?\n\nИздание: %1\nТираж: %2 экз.\nСрок: %3\nСтоимость: %4 BYN")
                                    .arg(QString::fromStdString(itemPtr->getTitle()))
                                    .arg(qty)
                                    .arg(deadlineDate.toString(QStringLiteral("dd.MM.yyyy")))
                                    .arg(formatMoney(totalPriceDouble));

    if (!m_uiService.confirmAction(msgParent, QStringLiteral("Подтверждение заказа"), confirmText)) {
        return;
    }

    const CatalogOrderRequest req{
                                  client,
                                  itemPtr->getId(),
                                  qty,
                                  OrderSchedule{
                                                Date{deadlineDate.year(), deadlineDate.month(), deadlineDate.day()},
                                                Date{today.year(), today.month(), today.day()}}};

    try {
        Order *ord = m_publisher.createCatalogClientOrder(req);
        refreshBalance();
        refreshOrders();
        m_uiService.showInfo(msgParent, QStringLiteral("Заказ оформлен"),
                             QStringLiteral("Заказ №%1 оформлен").arg(ord->getId()));
        if (auto *dlg = qobject_cast<QDialog *>(parentWidget)) {
            dlg->accept();
        }
    } catch (const PublishingSystemException &ex) {
        m_uiService.showError(msgParent, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
    }
}

Order *MainWindow::findOrderById(int orderId) const {
    return m_publisher.findOrder(orderId);
}

Order *MainWindow::orderFromRow(int row) const {
    if (ui->ordersTable == nullptr || row < 0 || row >= ui->ordersTable->rowCount()) {
        return nullptr;
    }
    const QTableWidgetItem *numItem = ui->ordersTable->item(row, kOrderNumberCol);
    if (numItem == nullptr) {
        return nullptr;
    }
    const QVariant ptrData = numItem->data(Qt::UserRole);
    if (ptrData.canConvert<Order *>()) {
        if (auto *ord = ptrData.value<Order *>()) {
            return ord;
        }
    }
    return nullptr;
}

Order *MainWindow::selectedOrder() const {
    if (ui->ordersTable == nullptr) {
        return nullptr;
    }
    return orderFromRow(ui->ordersTable->currentRow());
}

void MainWindow::showItemDialog(Item *itemPtr, int initialQuantity) {
    if (itemPtr == nullptr) {
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Подробнее об издании"));
    auto *lay = new QVBoxLayout(&dlg);

    auto *info = new QLabel(m_uiService.formatItemSummary(itemPtr, true), &dlg);
    info->setWordWrap(true);
    lay->addWidget(info);

    const auto &files = itemPtr->getAttachments();
    if (!files.empty()) {
        lay->addWidget(new QLabel(QStringLiteral("Прикреплённые файлы:"), &dlg));
        auto *filesList = new QListWidget(&dlg);
        m_uiService.populateAttachmentsList(filesList, files);
        lay->addWidget(filesList);

        auto *btnOpenFile = new QPushButton(QStringLiteral("Открыть выбранный файл"), &dlg);
        lay->addWidget(btnOpenFile);
        connect(btnOpenFile, &QPushButton::clicked, &dlg, [&dlg, filesList, this]() {
            m_uiService.openAttachmentFromList(&dlg, filesList);
        });
    }

    auto *qtyRow = new QHBoxLayout();
    qtyRow->addWidget(new QLabel(QStringLiteral("Тираж:"), &dlg));
    auto *qtySpin = new QSpinBox(&dlg);
    qtySpin->setRange(kMinQuantity, kMaxQuantity);
    qtySpin->setValue(std::clamp(initialQuantity, kMinQuantity, kMaxQuantity));
    qtyRow->addWidget(qtySpin);
    qtyRow->addStretch();
    lay->addLayout(qtyRow);

    auto *btnOrder = new QPushButton(QStringLiteral("Оформить"), &dlg);
    lay->addWidget(btnOrder);
    connect(btnOrder, &QPushButton::clicked, &dlg, [this, itemPtr, qtySpin, &dlg]() {
        placeCatalogOrder(itemPtr, qtySpin->value(), &dlg);
    });

    dlg.exec();
}

void MainWindow::showAccountDialog() {
    if (m_currentUser == nullptr) {
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Управление аккаунтом"));
    auto *lay = new QVBoxLayout(&dlg);

    auto *hint = new QLabel(
        QStringLiteral("Удаление аккаунта удалит учётную запись без возможности восстановления"), &dlg);
    hint->setWordWrap(true);
    lay->addWidget(hint);

    auto *btnDel = new QPushButton(QStringLiteral("Удалить аккаунт"), &dlg);
    lay->addWidget(btnDel);

    connect(btnDel, &QPushButton::clicked, &dlg, [this, &dlg]() {
        if (!m_uiService.confirmAction(&dlg, QStringLiteral("Удаление учётной записи"),
                                       QStringLiteral("Вы уверены? Это действие будет нельзя отменить!"))) {
            return;
        }
        dlg.accept();
        deleteCurrentAccount();
    });

    dlg.exec();
}

void MainWindow::refreshCatalog(const QString &filter) {
    if (ui->catalogTable == nullptr) {
        return;
    }
    ui->catalogTable->setRowCount(0);
    m_rowToItem.clear();
    const QString q = filter.trimmed().toLower();

    Collection<Item *> catalogCol;
    for (Item *itemPtr : m_publisher.getCatalog()) {
        if (itemPtr != nullptr) {
            catalogCol += itemPtr;
        }
    }

    const std::vector<Item *> filtered = catalogCol.filter([&q, this](const Item *itemPtr) {
        if (itemPtr == nullptr) {
            return false;
        }
        if (q.isEmpty()) {
            return true;
        }
        const QString title = QString::fromStdString(itemPtr->getTitle());
        const QString typeStr = m_uiService.itemTypeLabel(itemPtr);
        const QString yearStr = (itemPtr->getYear() > 0) ? QString::number(itemPtr->getYear()) : QStringLiteral("-");
        return title.toLower().contains(q) || typeStr.toLower().contains(q) || yearStr.toLower().contains(q);
    });

    for (std::size_t idx = 0; idx < filtered.size(); ++idx) {
        Item *itemPtr = filtered[idx];
        if (itemPtr == nullptr) {
            continue;
        }
        const int row = static_cast<int>(idx);
        const QString yearStr = (itemPtr->getYear() > 0) ? QString::number(itemPtr->getYear()) : QStringLiteral("-");

        ui->catalogTable->insertRow(row);
        ui->catalogTable->setItem(row, 0, new QTableWidgetItem(QString::fromStdString(itemPtr->getTitle())));
        ui->catalogTable->setItem(row, 1, new QTableWidgetItem(m_uiService.itemTypeLabel(itemPtr)));
        ui->catalogTable->setItem(row, 2, new QTableWidgetItem(yearStr));
        ui->catalogTable->setItem(row, 3, new QTableWidgetItem(formatMoney(itemPtr->calculatePrice())));

        auto *qtySpin = new QSpinBox(ui->catalogTable);
        qtySpin->setRange(kMinQuantity, kMaxQuantity);
        qtySpin->setValue(kDefaultQuantity);

        auto *btnDetails = new QPushButton(QStringLiteral("Подробнее"), ui->catalogTable);
        connect(btnDetails, &QPushButton::clicked, this, [this, row, itemPtr, qtySpin]() {
            ui->catalogTable->selectRow(row);
            showItemDialog(itemPtr, qtySpin->value());
        });

        auto *btnOrder = new QPushButton(QStringLiteral("Оформить"), ui->catalogTable);
        connect(btnOrder, &QPushButton::clicked, this, [this, row, itemPtr, qtySpin]() {
            ui->catalogTable->selectRow(row);
            placeCatalogOrder(itemPtr, qtySpin->value(), this);
        });

        ui->catalogTable->setCellWidget(row, kCatalogDetailsCol, btnDetails);
        ui->catalogTable->setCellWidget(row, kCatalogQuantityColumn, qtySpin);
        ui->catalogTable->setCellWidget(row, kCatalogOrderCol, btnOrder);
        m_rowToItem.insert(row, itemPtr);
    }

    ui->catalogTable->resizeColumnsToContents();
    ui->catalogTable->resizeRowsToContents();
    if (!filtered.empty()) {
        ui->catalogTable->selectRow(0);
    }
}

void MainWindow::refreshProfile() {
    if (ui->profileTable == nullptr || m_currentUser == nullptr) {
        return;
    }
    ui->profileTable->setEditTriggers(QAbstractItemView::NoEditTriggers);

    const auto setRowValue = [this](ProfileRow row, const QString &val) {
        const int idx = std::to_underlying(row);
        if (ui->profileTable->item(idx, kProfileValueColumn) == nullptr) {
            ui->profileTable->setItem(idx, kProfileValueColumn, new QTableWidgetItem());
        }
        if (QTableWidgetItem *valItem = ui->profileTable->item(idx, kProfileValueColumn)) {
            valItem->setText(val);
        }
    };

    const QString loginText = (m_currentUser->getAuth() != nullptr)
                                  ? QString::fromStdString(m_currentUser->getAuth()->getLogin())
                                  : QString();
    setRowValue(ProfileRow::Login, loginText);
    setRowValue(ProfileRow::Password, kPasswordMask);
    setRowValue(ProfileRow::Name, QString::fromStdString(m_currentUser->getName()));
    setRowValue(ProfileRow::FirstName, QString::fromStdString(m_currentUser->getFirstName()));
    setRowValue(ProfileRow::LastName, QString::fromStdString(m_currentUser->getLastName()));
    const auto *client = dynamic_cast<const Client *>(m_currentUser);
    setRowValue(ProfileRow::Address, (client != nullptr) ? QString::fromStdString(client->getAddress()) : QString());
}

void MainWindow::refreshOrders() {
    if (ui->ordersTable == nullptr) {
        return;
    }
    ui->ordersTable->setRowCount(0);

    const auto *client = dynamic_cast<const Client *>(m_currentUser);
    if (client == nullptr) {
        return;
    }

    int row = 0;
    for (Order *ord : m_publisher.getOrders()) {
        if (ord == nullptr || ord->getPayer() != client) {
            continue;
        }

        const int orderId = ord->getId();
        const Item *it = ord->getItem();
        const QString itemDesc = (it != nullptr)
                                     ? QStringLiteral("%1 (%2)").arg(QString::fromStdString(it->getTitle()),
                                                                     m_uiService.itemTypeLabel(it))
                                     : m_uiService.itemTypeLabel(nullptr);

        auto *numCell = new QTableWidgetItem(QString::number(row + 1));
        numCell->setData(Qt::UserRole, QVariant::fromValue(ord));

        ui->ordersTable->insertRow(row);
        ui->ordersTable->setItem(row, kOrderNumberCol, numCell);
        ui->ordersTable->setItem(row, 1, new QTableWidgetItem(itemDesc));
        ui->ordersTable->setItem(row, 2, new QTableWidgetItem(m_uiService.orderStatusLabel(ord->getStatus())));
        ui->ordersTable->setItem(row, 3, new QTableWidgetItem(formatMoney(ord->getPayment())));
        ui->ordersTable->setItem(row, 4, new QTableWidgetItem(m_uiService.formatDate(ord->getDeadline())));

        auto *btnDetails = new QPushButton(QStringLiteral("Подробнее"), ui->ordersTable);
        connect(btnDetails, &QPushButton::clicked, this, [this, ord]() { showOrderDialogInfo(ord); });
        ui->ordersTable->setCellWidget(row, kOrderDetailsCol, btnDetails);

        auto *btnCancel = new QPushButton(QStringLiteral("Отменить"), ui->ordersTable);
        const bool canCancel = (ord->getStatus() != OrderStatus::Done
                                && ord->getStatus() != OrderStatus::Cancelled);
        btnCancel->setEnabled(canCancel);
        connect(btnCancel, &QPushButton::clicked, this, [this, orderId]() { cancelOrderById(orderId); });
        ui->ordersTable->setCellWidget(row, kOrderCancelCol, btnCancel);
        ++row;
    }
}

void MainWindow::showOrderDialogInfo(Order *orderPtr) {
    if (orderPtr == nullptr) {
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Заказ №%1").arg(orderPtr->getId()));
    auto *lay = new QVBoxLayout(&dlg);

    const QString info = QStringLiteral(
                             "Заказ №%1\nДата оформления: %2\nСрок выполнения: %3\n"
                             "Статус: %4\nТип издания: %5\nСтоимость: %6 BYN")
                             .arg(orderPtr->getId())
                             .arg(m_uiService.formatDate(orderPtr->getOrderDate()))
                             .arg(m_uiService.formatDate(orderPtr->getDeadline()))
                             .arg(m_uiService.orderStatusLabel(orderPtr->getStatus()))
                             .arg(m_uiService.itemTypeLabel(orderPtr->getItem()))
                             .arg(formatMoney(orderPtr->getPayment()));

    auto *infoLbl = new QLabel(info, &dlg);
    infoLbl->setWordWrap(true);
    lay->addWidget(infoLbl);

    lay->addWidget(new QLabel(QStringLiteral("Прикреплённые файлы:"), &dlg));
    auto *filesList = new QListWidget(&dlg);
    const auto &files = orderPtr->getAttachments();
    m_uiService.populateAttachmentsList(filesList, files, QStringLiteral("Файлы не прикреплены"));
    lay->addWidget(filesList);

    auto *btnRow = new QHBoxLayout();
    auto *btnOpen = new QPushButton(QStringLiteral("Открыть файл"), &dlg);
    auto *btnClose = new QPushButton(QStringLiteral("Закрыть"), &dlg);
    btnOpen->setEnabled(!files.empty());
    btnRow->addWidget(btnOpen);
    btnRow->addStretch();
    btnRow->addWidget(btnClose);
    lay->addLayout(btnRow);

    connect(btnOpen, &QPushButton::clicked, &dlg, [&dlg, filesList, this]() {
        m_uiService.openAttachmentFromList(&dlg, filesList);
    });
    connect(btnClose, &QPushButton::clicked, &dlg, &QDialog::accept);

    dlg.exec();
}
