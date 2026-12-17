#include "Ui/UserPage.h"
#include "ui_UserPage.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <unordered_map>
#include <vector>

#include <QCalendarWidget>
#include <QCheckBox>
#include <QComboBox>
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
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QStringLiteral>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>
#include <QVBoxLayout>

#include "Admin.h"
#include "Article.h"
#include "AuthorizationInfo.h"
#include "Book.h"
#include "Collection.h"
#include "CustomItem.h"
#include "Magazine.h"
#include "PublishingSystemException.h"
#include "Ui/LoginPage.h"

namespace {

constexpr int kDefaultDepositAmount = 100;
constexpr int kMinDepositAmount = 1;
constexpr int kMaxDepositAmount = 100000000;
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
constexpr int kCatalogOrderCol = 6;
constexpr int kOrderDetailsCol = 5;
constexpr int kOrderCancelCol = 6;
constexpr int kDayMonthWidth = 2;
constexpr int kDecimalBase = 10;

constexpr int kCatalogQuantityColumn = 5;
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

} // namespace

MainWindow::MainWindow(Publisher &publisher, Client *client, QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , m_publisher(publisher)
    , m_currentUser(client) {
    ui->setupUi(this);
    setMinimumSize(860, 560);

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
    switchTab(static_cast<int>(ClientTabIndex::Order), ui->orderPage);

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
        Qt::ItemFlags labelFlags = ui->profileTable->item(row, kProfileLabelColumn)->flags();
        labelFlags &= ~Qt::ItemIsEditable;
        ui->profileTable->item(row, kProfileLabelColumn)->setFlags(labelFlags);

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
            switchTab(static_cast<int>(ClientTabIndex::Order), ui->orderPage);
        });
    }

    if (ui->catalogTabButton != nullptr) {
        connect(ui->catalogTabButton, &QPushButton::clicked, this, [this]() {
            QString filter;
            if (ui->catalogSearchEdit != nullptr) {
                filter = ui->catalogSearchEdit->text();
            }
            refreshCatalog(filter);
            switchTab(static_cast<int>(ClientTabIndex::Catalog), ui->catalogPage);
        });
    }

    if (ui->balanceTabButton != nullptr) {
        connect(ui->balanceTabButton, &QPushButton::clicked, this, [this]() {
            refreshBalance();
            switchTab(static_cast<int>(ClientTabIndex::Balance), ui->balancePage);
        });
    }

    if (ui->profileTabButton != nullptr) {
        connect(ui->profileTabButton, &QPushButton::clicked, this, [this]() {
            refreshProfile();
            switchTab(static_cast<int>(ClientTabIndex::Profile), ui->profilePage);
        });
    }

    if (ui->logoutButton != nullptr) {
        connect(ui->logoutButton, &QPushButton::clicked, this, [this]() {
            auto *loginWin = new login(m_publisher);
            loginWin->show();
            hide();
            QTimer::singleShot(0, this, [this]() { deleteLater(); });
        });
    }

    if (ui->addOrderButton != nullptr) {
        connect(ui->addOrderButton, &QPushButton::clicked, this, [this]() {
            showOrderDialog();
        });
    }

    if (ui->ordersTable != nullptr) {
        connect(ui->ordersTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
            QTableWidgetItem *numItem = ui->ordersTable->item(row, kOrderNumberCol);
            if (numItem != nullptr) {
                showOrderDialogInfo(m_numberToOrder.value(numItem->text().toInt(), nullptr));
            }
        });
    }

    if (ui->cancelOrderButton != nullptr) {
        connect(ui->cancelOrderButton, &QPushButton::clicked, this, [this]() {
            const int orderNum = selectedOrderNumber();
            Order *ord = m_numberToOrder.value(orderNum, nullptr);
            if (ord == nullptr) {
                QMessageBox::information(this, QStringLiteral("Заказы"), QStringLiteral("Выберите заказ в таблице"));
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
            int qty = kDefaultQuantity;
            auto *spin = qobject_cast<QSpinBox *>(ui->catalogTable->cellWidget(row, kCatalogQuantityColumn));
            if (spin != nullptr) {
                qty = spin->value();
            }
            showItemDialog(itemPtr, qty);
        });
    }

    if (ui->catalogSearchEdit != nullptr) {
        connect(ui->catalogSearchEdit, &QLineEdit::textChanged, this, [this](const QString &text) {
            refreshCatalog(text);
        });
    }

    if (ui->depositBalanceButton != nullptr) {
        connect(ui->depositBalanceButton, &QPushButton::clicked, this, [this]() {
            depositToBalance();
        });
    }

    if (ui->withdrawBalanceButton != nullptr) {
        connect(ui->withdrawBalanceButton, &QPushButton::clicked, this, [this]() {
            withdrawBalance();
        });
    }

    if (ui->editProfileButton != nullptr) {
        connect(ui->editProfileButton, &QPushButton::clicked, this, [this]() {
            beginProfileEdit();
        });
    }

    if (ui->saveProfileButton != nullptr) {
        connect(ui->saveProfileButton, &QPushButton::clicked, this, [this]() {
            saveProfileChanges();
        });
    }

    if (ui->accountManageButton != nullptr) {
        connect(ui->accountManageButton, &QPushButton::clicked, this, [this]() {
            showAccountDialog();
        });
    }
}

void MainWindow::cancelOrderById(int orderId) {
    if (!confirmAction(this, QStringLiteral("Отмена заказа"), QStringLiteral("Вы уверены? Это действие нельзя отменить"))) {
        return;
    }
    try {
        m_publisher.cancelOrder(orderId, dynamic_cast<Admin *>(m_currentUser));
        refreshOrders();
        refreshBalance();
        QMessageBox::information(this, QStringLiteral("Заказы"), QStringLiteral("Заказ отменён"));
    } catch (const PublishingSystemException &ex) {
        QMessageBox::warning(this, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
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
        kMinDepositAmount,
        &ok
        );
    if (!ok) {
        return;
    }
    try {
        client->deposit(amount);
        refreshBalance();
        QMessageBox::information(
            this,
            QStringLiteral("Баланс"),
            QStringLiteral("Баланс пополнен на %1").arg(amount)
            );
    } catch (const PublishingSystemException &ex) {
        QMessageBox::warning(this, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
    }
}

void MainWindow::withdrawBalance() {
    auto *client = dynamic_cast<Client *>(m_currentUser);
    if (client == nullptr) {
        return;
    }
    if (client->getBalance() <= 0) {
        QMessageBox::information(this, QStringLiteral("Баланс"), QStringLiteral("Баланс уже равен 0"));
        return;
    }
    if (!confirmAction(this, QStringLiteral("Вывод средств"), QStringLiteral("Вывести все средства и обнулить баланс?"))) {
        return;
    }
    try {
        client->setBalance(0);
        refreshBalance();
        QMessageBox::information(this, QStringLiteral("Баланс"), QStringLiteral("Средства выведены"));
    } catch (const PublishingSystemException &ex) {
        QMessageBox::warning(this, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
    }
}

void MainWindow::beginProfileEdit() {
    if (m_currentUser == nullptr || m_currentUser->getAuth() == nullptr || ui->profileTable == nullptr) {
        return;
    }
    QTableWidgetItem *passItem = ui->profileTable->item(
        static_cast<int>(ProfileRow::Password),
        kProfileValueColumn
        );
    if (passItem != nullptr) {
        passItem->setText(QString::fromStdString(m_currentUser->getAuth()->getPassword()));
    }
    ui->profileTable->setEditTriggers(
        QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed
        );
    ui->profileTable->setCurrentCell(0, kProfileValueColumn);
    ui->profileTable->editItem(ui->profileTable->item(0, kProfileValueColumn));
}

void MainWindow::saveProfileChanges() {
    if (m_currentUser == nullptr || ui->profileTable == nullptr) {
        return;
    }

    const auto readProfileValue = [this](ProfileRow row) -> QString {
        QTableWidgetItem *item = ui->profileTable->item(static_cast<int>(row), kProfileValueColumn);
        if (item == nullptr) {
            return QString();
        }
        return item->text().trimmed();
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
    } catch (const PublishingSystemException &ex) {
        QMessageBox::warning(this, QStringLiteral("Ошибка сохранения"), QString::fromStdString(ex.what()));
        return;
    }

    ui->profileTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    QTableWidgetItem *passItem = ui->profileTable->item(
        static_cast<int>(ProfileRow::Password),
        kProfileValueColumn
        );
    if (passItem != nullptr) {
        passItem->setText(kPasswordMask);
    }
    QMessageBox::information(this, QStringLiteral("Сохранено"), QStringLiteral("Данные профиля обновлены"));
}

void MainWindow::deleteCurrentAccount() {
    if (m_currentUser == nullptr) {
        return;
    }
    try {
        m_publisher.removePerson(m_currentUser->getId());
    } catch (const PublishingSystemException &ex) {
        QMessageBox::warning(this, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
        return;
    }
    m_currentUser = nullptr;
    auto *loginWin = new login(m_publisher);
    loginWin->show();
    hide();
    QTimer::singleShot(0, this, [this]() { deleteLater(); });
}

void MainWindow::showOrderDialog() {
    auto *client = dynamic_cast<Client *>(m_currentUser);
    if (client == nullptr) {
        QMessageBox::warning(this, QStringLiteral("Заказ"), QStringLiteral("Войдите как клиент для оформления заказа"));
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Оформление заказа"));
    dlg.setMinimumWidth(680);
    dlg.resize(780, 440);

    auto *mainLay = new QVBoxLayout(&dlg);
    auto *grid = new QGridLayout();
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(8);
    grid->setColumnStretch(1, 1);
    grid->setColumnStretch(3, 1);

    auto *typeCombo = new QComboBox(&dlg);
    typeCombo->addItems({
        QStringLiteral("Книга"),
        QStringLiteral("Статья"),
        QStringLiteral("Журнал"),
        QStringLiteral("Индивидуальный")
    });

    auto *titleEdit = new QLineEdit(&dlg);
    titleEdit->setPlaceholderText(QStringLiteral("Название издания"));

    auto *deadlineBtn = new QPushButton(
        QStringLiteral("Срок: %1").arg(m_selectedDeadline.toString(QStringLiteral("dd.MM.yyyy"))),
        &dlg
        );

    auto *fieldEdit = new QLineEdit(&dlg);
    fieldEdit->setPlaceholderText(QStringLiteral("Область или тематика"));

    auto *countLabel = new QLabel(QStringLiteral("Страниц:"), &dlg);
    auto *countSpin = new QSpinBox(&dlg);
    countSpin->setRange(kMinQuantity, kMaxPageCount);
    countSpin->setValue(kDefaultQuantity);

    auto *yearLabel = new QLabel(QStringLiteral("Год издания:"), &dlg);
    auto *yearSpin = new QSpinBox(&dlg);
    yearSpin->setRange(kMinYear, kMaxYear);
    yearSpin->setValue(QDate::currentDate().year());

    auto *paperCombo = new QComboBox(&dlg);
    paperCombo->addItem(QStringLiteral("A4"), static_cast<int>(PageFormat::A4));
    paperCombo->addItem(QStringLiteral("A5"), static_cast<int>(PageFormat::A5));
    paperCombo->addItem(QStringLiteral("A3"), static_cast<int>(PageFormat::A3));

    auto *bindingCombo = new QComboBox(&dlg);
    bindingCombo->addItems({QStringLiteral("Мягкий переплёт"), QStringLiteral("Твёрдый переплёт")});

    grid->addWidget(new QLabel(QStringLiteral("Тип:"), &dlg), 0, 0);
    grid->addWidget(typeCombo, 0, 1);
    grid->addWidget(new QLabel(QStringLiteral("Название:"), &dlg), 0, 2);
    grid->addWidget(titleEdit, 0, 3);
    grid->addWidget(deadlineBtn, 0, 4, 1, 2);

    grid->addWidget(new QLabel(QStringLiteral("Область:"), &dlg), 1, 0);
    grid->addWidget(fieldEdit, 1, 1);
    grid->addWidget(countLabel, 1, 2);
    grid->addWidget(countSpin, 1, 3);
    grid->addWidget(yearLabel, 1, 4);
    grid->addWidget(yearSpin, 1, 5);

    grid->addWidget(new QLabel(QStringLiteral("Формат бумаги:"), &dlg), 2, 0);
    grid->addWidget(paperCombo, 2, 1);
    grid->addWidget(new QLabel(QStringLiteral("Переплёт:"), &dlg), 2, 2);
    grid->addWidget(bindingCombo, 2, 3, 1, 3);

    auto *checksRow = new QHBoxLayout();
    auto *glossyCheck = new QCheckBox(QStringLiteral("Глянцевая обложка"), &dlg);
    auto *doubleSidedCheck = new QCheckBox(QStringLiteral("Двусторонняя печать"), &dlg);
    auto *colorPrintCheck = new QCheckBox(QStringLiteral("Цветная печать"), &dlg);
    checksRow->addWidget(glossyCheck);
    checksRow->addWidget(doubleSidedCheck);
    checksRow->addWidget(colorPrintCheck);
    checksRow->addStretch();
    grid->addLayout(checksRow, 3, 0, 1, 6);

    auto *noteEdit = new QLineEdit(&dlg);
    noteEdit->setPlaceholderText(QStringLiteral("Примечание..."));
    grid->addWidget(new QLabel(QStringLiteral("Примечание:"), &dlg), 4, 0);
    grid->addWidget(noteEdit, 4, 1, 1, 5);

    auto *filesBtnsRow = new QHBoxLayout();
    auto *addFileBtn = new QPushButton(QStringLiteral("Прикрепить файл (до 10 МБ)"), &dlg);
    auto *remFileBtn = new QPushButton(QStringLiteral("Удалить файл"), &dlg);
    filesBtnsRow->addWidget(addFileBtn);
    filesBtnsRow->addWidget(remFileBtn);
    filesBtnsRow->addStretch();
    grid->addLayout(filesBtnsRow, 5, 0, 1, 6);

    auto *attList = new QListWidget(&dlg);
    attList->setMaximumHeight(90);
    grid->addWidget(attList, 6, 0, 1, 6);

    mainLay->addLayout(grid);

    const auto refreshAttachments = [&]() {
        attList->clear();
        if (m_pendingAttachments.isEmpty()) {
            attList->addItem(QStringLiteral("Прикреплённые файлы отобразятся здесь"));
            return;
        }
        for (const Attachment &att : m_pendingAttachments) {
            attList->addItem(
                QStringLiteral("%1 (%2)").arg(att.originalName, AttachmentManager::formatSize(att.sizeBytes))
                );
        }
    };
    refreshAttachments();

    const auto updateFieldsByType = [&](const QString &typeName) {
        const bool isArticle = (typeName == QStringLiteral("Статья"));
        const bool isCustom = (typeName == QStringLiteral("Индивидуальный"));
        const bool hasFieldAndYear = (
            typeName == QStringLiteral("Книга")
            || typeName == QStringLiteral("Статья")
            || typeName == QStringLiteral("Журнал")
            );

        fieldEdit->setEnabled(hasFieldAndYear);
        yearSpin->setEnabled(hasFieldAndYear);
        yearLabel->setEnabled(hasFieldAndYear);
        if (isArticle) {
            countLabel->setText(QStringLiteral("Томов:"));
            countSpin->setEnabled(false);
        } else {
            countLabel->setText(QStringLiteral("Страниц:"));
            countSpin->setEnabled(true);
        }
        paperCombo->setEnabled(true);
        bindingCombo->setEnabled(typeName == QStringLiteral("Книга") || isCustom);
        glossyCheck->setEnabled(
            typeName == QStringLiteral("Книга")
            || typeName == QStringLiteral("Журнал")
            || isCustom
            );
    };
    updateFieldsByType(typeCombo->currentText());

    connect(typeCombo, &QComboBox::currentTextChanged, &dlg, updateFieldsByType);

    connect(deadlineBtn, &QPushButton::clicked, &dlg, [&]() {
        QDialog calDlg(&dlg);
        calDlg.setWindowTitle(QStringLiteral("Выбор срока"));
        auto *lay = new QVBoxLayout(&calDlg);
        auto *cal = new QCalendarWidget(&calDlg);
        const QDate today = QDate::currentDate();
        cal->setMinimumDate(today);
        if (m_selectedDeadline.isValid() && m_selectedDeadline >= today) {
            cal->setSelectedDate(m_selectedDeadline);
        } else {
            cal->setSelectedDate(today.addDays(kDefaultDeadlineDays));
        }
        auto *btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &calDlg);
        lay->addWidget(cal);
        lay->addWidget(btns);
        connect(btns, &QDialogButtonBox::accepted, &calDlg, &QDialog::accept);
        connect(btns, &QDialogButtonBox::rejected, &calDlg, &QDialog::reject);

        if (calDlg.exec() == QDialog::Accepted) {
            if (cal->selectedDate() < today) {
                QMessageBox::warning(&dlg, QStringLiteral("Срок"), QStringLiteral("Нельзя выбрать дату раньше сегодняшнего дня"));
                return;
            }
            m_selectedDeadline = cal->selectedDate();
            deadlineBtn->setText(QStringLiteral("Срок: %1").arg(m_selectedDeadline.toString(QStringLiteral("dd.MM.yyyy"))));
        }
    });

    connect(addFileBtn, &QPushButton::clicked, &dlg, [&]() {
        const QStringList paths = QFileDialog::getOpenFileNames(
            &dlg,
            QStringLiteral("Выберите файлы (до 10 МБ каждый, макс. 5 файлов)")
            );
        for (const QString &path : paths) {
            try {
                AttachmentManager::validateFile(path, m_pendingAttachments.size());
                m_pendingAttachments.append(AttachmentManager::copyToStorage(path));
            } catch (const PublishingSystemException &ex) {
                QMessageBox::warning(&dlg, QStringLiteral("Вложение"), QString::fromStdString(ex.what()));
            }
        }
        refreshAttachments();
    });

    connect(remFileBtn, &QPushButton::clicked, &dlg, [&]() {
        const int row = attList->currentRow();
        if (row >= 0 && row < m_pendingAttachments.size()) {
            QFile::remove(m_pendingAttachments[row].storedPath);
            m_pendingAttachments.removeAt(row);
            refreshAttachments();
        }
    });

    auto *bottomRow = new QHBoxLayout();
    auto *btnClose = new QPushButton(QStringLiteral("Закрыть"), &dlg);
    auto *btnPlace = new QPushButton(QStringLiteral("Разместить заказ"), &dlg);
    bottomRow->addWidget(btnClose);
    bottomRow->addStretch();
    bottomRow->addWidget(btnPlace);
    mainLay->addLayout(bottomRow);

    connect(btnClose, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(btnPlace, &QPushButton::clicked, &dlg, [&]() {
        const QDate today = QDate::currentDate();
        if (!m_selectedDeadline.isValid() || m_selectedDeadline < today) {
            QMessageBox::warning(&dlg, QStringLiteral("Срок"), QStringLiteral("Нельзя установить срок раньше текущей даты"));
            return;
        }

        const QString kind = typeCombo->currentText();
        const std::map<QString, QString> defaultTitles{
            {QStringLiteral("Книга"), QStringLiteral("Заказная книга")},
            {QStringLiteral("Статья"), QStringLiteral("Заказная статья")},
            {QStringLiteral("Журнал"), QStringLiteral("Корпоративный журнал")},
            {QStringLiteral("Индивидуальный"), QStringLiteral("Индивидуальный заказ")}
        };

        QString title = titleEdit->text().trimmed();
        if (title.isEmpty()) {
            title = defaultTitles.at(kind);
        } else {
            title = title.left(kMaxTitleLength);
        }

        Publisher::CustomItemKind itemKind = Publisher::CustomItemKind::Custom;
        if (kind == QStringLiteral("Книга")) {
            itemKind = Publisher::CustomItemKind::Book;
        } else if (kind == QStringLiteral("Статья")) {
            itemKind = Publisher::CustomItemKind::Article;
        } else if (kind == QStringLiteral("Журнал")) {
            itemKind = Publisher::CustomItemKind::Magazine;
        }

        Publisher::CustomOrderSpec spec;
        spec.kind = itemKind;
        spec.title = title.toStdString();
        spec.field = fieldEdit->text().trimmed().toStdString();
        spec.comment = noteEdit->text().trimmed().toStdString();
        spec.count = countSpin->value();
        spec.year = yearSpin->value();
        spec.quantity = 1;
        spec.pageFormat = static_cast<PageFormat>(paperCombo->currentData().toInt());
        spec.hardBinding = (bindingCombo->currentText() == QStringLiteral("Твёрдый переплёт"));
        spec.glossyCover = glossyCheck->isChecked();
        spec.colorPrint = colorPrintCheck->isChecked();
        spec.twoSided = doubleSidedCheck->isChecked();
        spec.deadline = Date{m_selectedDeadline.year(), m_selectedDeadline.month(), m_selectedDeadline.day()};
        spec.orderDate = Date{today.year(), today.month(), today.day()};

        const double priceDouble = m_publisher.calculateCustomOrderPrice(spec);
        const int price = static_cast<int>(std::llround(priceDouble));

        if (client->getBalance() < price) {
            QMessageBox::warning(
                &dlg,
                QStringLiteral("Недостаточно средств"),
                QStringLiteral("Требуется: %1, доступно на балансе: %2.").arg(price).arg(client->getBalance())
                );
            return;
        }

        QStringList paramsList;
        paramsList << QStringLiteral("Формат: %1").arg(paperCombo->currentText());
        if (itemKind == Publisher::CustomItemKind::Book || itemKind == Publisher::CustomItemKind::Custom) {
            paramsList << QStringLiteral("Переплёт: %1").arg(bindingCombo->currentText());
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

        const QString confirmMsg = QStringLiteral(
                                       "Подтвердите оформление заказа:\n\n"
                                       "Тип: %1\n"
                                       "Название: %2\n"
                                       "Срок: %3\n"
                                       "Параметры: %4\n"
                                       "Файлов: %5\n"
                                       "Стоимость: %6 BYN"
                                       )
                                       .arg(kind, title, m_selectedDeadline.toString(QStringLiteral("dd.MM.yyyy")), paramsList.join(QStringLiteral(", ")))
                                       .arg(m_pendingAttachments.size())
                                       .arg(QString::number(priceDouble, 'f', 2));

        if (!confirmAction(&dlg, QStringLiteral("Подтверждение заказа"), confirmMsg)) {
            return;
        }

        std::vector<Publisher::OrderAttachmentInput> files;
        files.reserve(static_cast<std::size_t>(m_pendingAttachments.size()));
        for (const Attachment &att : m_pendingAttachments) {
            files.push_back(Publisher::OrderAttachmentInput{
                att.originalName.toStdString(),
                att.storedPath.toStdString(),
                att.sizeBytes
            });
        }

        try {
            Order *ord = m_publisher.createCustomClientOrder(client, spec, files);
            refreshBalance();
            registerOrderNumber(ord);
            const int orderNum = m_orderIdToNumber.value(ord->getId());
            m_pendingAttachments.clear();
            refreshOrders();
            QMessageBox::information(&dlg, QStringLiteral("Заказ создан"), QStringLiteral("Заказ №%1 оформлен").arg(orderNum));
            dlg.accept();
        } catch (const PublishingSystemException &ex) {
            refreshBalance();
            QMessageBox::warning(&dlg, QStringLiteral("Ошибка заказа"), QString::fromStdString(ex.what()));
        }
    });

    dlg.exec();
}

void MainWindow::refreshBalance() {
    auto *client = dynamic_cast<Client *>(m_currentUser);
    int bal = 0;
    if (client != nullptr) {
        bal = client->getBalance();
    }
    if (ui->balanceValueLabel != nullptr) {
        ui->balanceValueLabel->setText(QString::number(bal));
    }
}

void MainWindow::placeCatalogOrder(Item *itemPtr, int quantity, QWidget *parentWidget) {
    QWidget *msgParent = this;
    if (parentWidget != nullptr) {
        msgParent = parentWidget;
    }

    auto *client = dynamic_cast<Client *>(m_currentUser);
    if (client == nullptr) {
        QMessageBox::warning(msgParent, QStringLiteral("Заказ"), QStringLiteral("Войдите как клиент"));
        return;
    }
    if (itemPtr == nullptr) {
        return;
    }

    const QDate today = QDate::currentDate();
    QDate deadlineDate = today.addDays(kDefaultDeadlineDays);
    if (m_selectedDeadline.isValid() && m_selectedDeadline >= today) {
        deadlineDate = m_selectedDeadline;
    }

    const int qty = std::max(kMinQuantity, quantity);
    const double totalPriceDouble = itemPtr->calculatePrice() * static_cast<double>(qty);
    const int totalPrice = static_cast<int>(std::llround(totalPriceDouble));

    if (client->getBalance() < totalPrice) {
        QMessageBox::warning(
            msgParent,
            QStringLiteral("Недостаточно средств"),
            QStringLiteral("Требуется: %1, доступно на балансе: %2").arg(totalPrice).arg(client->getBalance())
            );
        return;
    }

    const QString confirmText = QStringLiteral(
                                    "Оформить заказ?\n\n"
                                    "Издание: %1\n"
                                    "Тираж: %2 экз.\n"
                                    "Срок: %3\n"
                                    "Стоимость: %4 BYN"
                                    )
                                    .arg(QString::fromStdString(itemPtr->getTitle()))
                                    .arg(qty)
                                    .arg(deadlineDate.toString(QStringLiteral("dd.MM.yyyy")))
                                    .arg(QString::number(totalPriceDouble, 'f', 2));

    if (!confirmAction(msgParent, QStringLiteral("Подтверждение заказа"), confirmText)) {
        return;
    }

    const Date deadline{deadlineDate.year(), deadlineDate.month(), deadlineDate.day()};
    const Date created{today.year(), today.month(), today.day()};

    try {
        Order *ord = m_publisher.createCatalogClientOrder(client, itemPtr->getId(), qty, deadline, created);
        refreshBalance();
        registerOrderNumber(ord);
        refreshOrders();
        QMessageBox::information(
            msgParent,
            QStringLiteral("Заказ оформлен"),
            QStringLiteral("Заказ №%1 оформлен").arg(m_orderIdToNumber.value(ord->getId()))
            );
        if (auto *dlg = qobject_cast<QDialog *>(parentWidget)) {
            dlg->accept();
        }
    } catch (const PublishingSystemException &ex) {
        QMessageBox::warning(msgParent, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
    }
}

bool MainWindow::confirmAction(QWidget *parent, const QString &title, const QString &text) {
    QMessageBox box(QMessageBox::Question, title, text, QMessageBox::NoButton, parent);
    QPushButton *btnYes = box.addButton(QStringLiteral("Да"), QMessageBox::AcceptRole);
    box.addButton(QStringLiteral("Нет"), QMessageBox::RejectRole);
    box.exec();
    return box.clickedButton() == btnYes;
}

QString MainWindow::formatItemInfo(const Item *itemPtr) {
    if (itemPtr == nullptr) {
        return QStringLiteral("Нет данных об издании");
    }

    QStringList lines{
        QStringLiteral("Тип: %1").arg(itemTypeLabel(itemPtr)),
        QStringLiteral("Название: %1").arg(QString::fromStdString(itemPtr->getTitle())),
        QStringLiteral("Формат: %1").arg(QString::fromStdString(Item::pageFormatToString(itemPtr->getPageFormat())))
    };

    if (dynamic_cast<const Book *>(itemPtr) != nullptr || dynamic_cast<const Magazine *>(itemPtr) != nullptr) {
        lines << QStringLiteral("Тематика: %1").arg(QString::fromStdString(itemPtr->getGenre()))
              << QStringLiteral("Число страниц: %1").arg(itemPtr->getPages())
              << QStringLiteral("Год издания: %1").arg(itemPtr->getYear());
    } else if (const auto *art = dynamic_cast<const Article *>(itemPtr)) {
        lines << QStringLiteral("Тематика: %1").arg(QString::fromStdString(art->getGenre()))
              << QStringLiteral("Год публикации: %1").arg(art->getYear())
              << QStringLiteral("Число томов: %1").arg(art->getVolumes());
    } else if (const auto *custom = dynamic_cast<const CustomItem *>(itemPtr)) {
        lines << QStringLiteral("Число страниц: %1").arg(custom->getPages());
        QString colorText = QStringLiteral("Нет");
        if (custom->isColorPrint()) {
            colorText = QStringLiteral("Да");
        }
        QString duplexText = QStringLiteral("Нет");
        if (custom->isTwoSided()) {
            duplexText = QStringLiteral("Да");
        }
        lines << QStringLiteral("Цветная печать: %1").arg(colorText)
              << QStringLiteral("Двусторонняя печать: %1").arg(duplexText);
        const QString note = QString::fromStdString(custom->getComment());
        if (!note.isEmpty()) {
            lines << QStringLiteral("Примечание: %1").arg(note);
        }
    }

    lines << QStringLiteral("Стоимость за экземпляр: %1 BYN").arg(QString::number(itemPtr->calculatePrice(), 'f', 2));
    return lines.join(QStringLiteral("\n"));
}

void MainWindow::registerOrderNumber(Order *orderPtr) {
    if (orderPtr == nullptr) {
        return;
    }
    if (!m_orderIdToNumber.contains(orderPtr->getId())) {
        const int num = m_nextOrderNumber++;
        m_orderIdToNumber.insert(orderPtr->getId(), num);
        m_numberToOrder.insert(num, orderPtr);
    }
}

int MainWindow::selectedOrderNumber() const {
    if (ui->ordersTable == nullptr) {
        return 0;
    }
    const int row = ui->ordersTable->currentRow();
    if (row < 0) {
        return 0;
    }
    QTableWidgetItem *numItem = ui->ordersTable->item(row, kOrderNumberCol);
    if (numItem == nullptr) {
        return 0;
    }
    return numItem->text().toInt();
}

QString MainWindow::formatDate(const Date &d) {
    return QStringLiteral("%1.%2.%3")
        .arg(d.day, kDayMonthWidth, kDecimalBase, QChar('0'))
        .arg(d.month, kDayMonthWidth, kDecimalBase, QChar('0'))
        .arg(d.year);
}

QString MainWindow::statusLabel(OrderStatus st) {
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

QString MainWindow::itemTypeLabel(const Item *itemPtr) {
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

void MainWindow::showItemDialog(Item *itemPtr, int initialQuantity) {
    if (itemPtr == nullptr) {
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Подробнее об издании"));
    auto *lay = new QVBoxLayout(&dlg);

    auto *info = new QLabel(formatItemInfo(itemPtr), &dlg);
    info->setWordWrap(true);
    lay->addWidget(info);

    const auto &files = itemPtr->getAttachments();
    if (!files.empty()) {
        lay->addWidget(new QLabel(QStringLiteral("Прикреплённые файлы:"), &dlg));
        auto *filesList = new QListWidget(&dlg);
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
        lay->addWidget(filesList);

        auto *btnOpenFile = new QPushButton(QStringLiteral("Открыть выбранный файл"), &dlg);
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
        QStringLiteral("Удаление аккаунта удалит учётную запись без возможности восстановления"),
        &dlg
        );
    hint->setWordWrap(true);
    lay->addWidget(hint);

    auto *btnDel = new QPushButton(QStringLiteral("Удалить аккаунт"), &dlg);
    lay->addWidget(btnDel);

    connect(btnDel, &QPushButton::clicked, &dlg, [this, &dlg]() {
        if (!confirmAction(&dlg, QStringLiteral("Удаление учётной записи"), QStringLiteral("Вы уверены? Это действие будет нельзя отменить!"))) {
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
            catalogCol.add(itemPtr);
        }
    }

    const std::vector<Item *> filtered = catalogCol.filter([&q](Item *itemPtr) {
        if (q.isEmpty()) {
            return true;
        }
        const QString title = QString::fromStdString(itemPtr->getTitle());
        const QString typeStr = itemTypeLabel(itemPtr);
        QString yearStr = QStringLiteral("-");
        if (itemPtr->getYear() > 0) {
            yearStr = QString::number(itemPtr->getYear());
        }
        return title.toLower().contains(q)
               || typeStr.toLower().contains(q)
               || yearStr.toLower().contains(q);
    });

    int row = 0;
    for (Item *itemPtr : filtered) {
        const QString title = QString::fromStdString(itemPtr->getTitle());
        const QString typeStr = itemTypeLabel(itemPtr);
        QString yearStr = QStringLiteral("-");
        if (itemPtr->getYear() > 0) {
            yearStr = QString::number(itemPtr->getYear());
        }
        const QString priceStr = QString::number(itemPtr->calculatePrice(), 'f', 2);

        ui->catalogTable->insertRow(row);
        ui->catalogTable->setItem(row, 0, new QTableWidgetItem(title));
        ui->catalogTable->setItem(row, 1, new QTableWidgetItem(typeStr));
        ui->catalogTable->setItem(row, 2, new QTableWidgetItem(yearStr));
        ui->catalogTable->setItem(row, 3, new QTableWidgetItem(priceStr));

        auto *qtySpin = new QSpinBox(ui->catalogTable);
        qtySpin->setRange(kMinQuantity, kMaxQuantity);
        qtySpin->setValue(kDefaultQuantity);

        auto *btnDetails = new QPushButton(QStringLiteral("Подробнее"), ui->catalogTable);
        const int currentRow = row;
        connect(btnDetails, &QPushButton::clicked, this, [this, currentRow, itemPtr, qtySpin]() {
            ui->catalogTable->selectRow(currentRow);
            showItemDialog(itemPtr, qtySpin->value());
        });

        auto *btnOrder = new QPushButton(QStringLiteral("Оформить"), ui->catalogTable);
        connect(btnOrder, &QPushButton::clicked, this, [this, currentRow, itemPtr, qtySpin]() {
            ui->catalogTable->selectRow(currentRow);
            placeCatalogOrder(itemPtr, qtySpin->value(), this);
        });

        ui->catalogTable->setCellWidget(row, kCatalogDetailsCol, btnDetails);
        ui->catalogTable->setCellWidget(row, kCatalogQuantityColumn, qtySpin);
        ui->catalogTable->setCellWidget(row, kCatalogOrderCol, btnOrder);

        m_rowToItem.insert(row, itemPtr);
        ++row;
    }

    ui->catalogTable->resizeColumnsToContents();
    ui->catalogTable->resizeRowsToContents();

    if (row > 0) {
        ui->catalogTable->selectRow(0);
    }
}

void MainWindow::refreshProfile() {
    if (ui->profileTable == nullptr) {
        return;
    }
    ui->profileTable->setEditTriggers(QAbstractItemView::NoEditTriggers);

    const auto setRowValue = [this](ProfileRow row, const QString &val) {
        const int idx = static_cast<int>(row);
        if (ui->profileTable->item(idx, kProfileValueColumn) == nullptr) {
            ui->profileTable->setItem(idx, kProfileValueColumn, new QTableWidgetItem());
        }
        ui->profileTable->item(idx, kProfileValueColumn)->setText(val);
    };

    if (m_currentUser == nullptr) {
        return;
    }

    QString loginText;
    if (m_currentUser->getAuth() != nullptr) {
        loginText = QString::fromStdString(m_currentUser->getAuth()->getLogin());
    }
    setRowValue(ProfileRow::Login, loginText);
    setRowValue(ProfileRow::Password, kPasswordMask);
    setRowValue(ProfileRow::Name, QString::fromStdString(m_currentUser->getName()));
    setRowValue(ProfileRow::FirstName, QString::fromStdString(m_currentUser->getFirstName()));
    setRowValue(ProfileRow::LastName, QString::fromStdString(m_currentUser->getLastName()));

    if (const auto *client = dynamic_cast<const Client *>(m_currentUser)) {
        setRowValue(ProfileRow::Address, QString::fromStdString(client->getAddress()));
    } else {
        setRowValue(ProfileRow::Address, QString());
    }
}

void MainWindow::refreshOrders() {
    if (ui->ordersTable == nullptr) {
        return;
    }
    ui->ordersTable->setRowCount(0);

    auto *client = dynamic_cast<Client *>(m_currentUser);
    if (client == nullptr) {
        return;
    }

    int row = 0;
    for (Order *ord : m_publisher.getOrders()) {
        if (ord == nullptr || ord->getPayer() != client) {
            continue;
        }

        registerOrderNumber(ord);
        const int num = m_orderIdToNumber.value(ord->getId());
        const Item *it = ord->getItem();

        QString itemDesc = itemTypeLabel(nullptr);
        if (it != nullptr) {
            itemDesc = QStringLiteral("%1 (%2)").arg(QString::fromStdString(it->getTitle()), itemTypeLabel(it));
        }

        ui->ordersTable->insertRow(row);
        ui->ordersTable->setItem(row, 0, new QTableWidgetItem(QString::number(num)));
        ui->ordersTable->setItem(row, 1, new QTableWidgetItem(itemDesc));
        ui->ordersTable->setItem(row, 2, new QTableWidgetItem(statusLabel(ord->getStatus())));
        ui->ordersTable->setItem(row, 3, new QTableWidgetItem(QString::number(static_cast<double>(ord->getPayment()), 'f', 2)));
        ui->ordersTable->setItem(row, 4, new QTableWidgetItem(formatDate(ord->getDeadline())));

        auto *btnDetails = new QPushButton(QStringLiteral("Подробнее"), ui->ordersTable);
        connect(btnDetails, &QPushButton::clicked, this, [this, ord]() { showOrderDialogInfo(ord); });
        ui->ordersTable->setCellWidget(row, kOrderDetailsCol, btnDetails);

        auto *btnCancel = new QPushButton(QStringLiteral("Отменить"), ui->ordersTable);
        const bool canCancel = (ord->getStatus() != OrderStatus::Done
                                && ord->getStatus() != OrderStatus::Cancelled);
        btnCancel->setEnabled(canCancel);
        const int orderId = ord->getId();
        connect(btnCancel, &QPushButton::clicked, this, [this, orderId]() {
            cancelOrderById(orderId);
        });
        ui->ordersTable->setCellWidget(row, kOrderCancelCol, btnCancel);

        ++row;
    }
}

void MainWindow::showOrderDialogInfo(Order *orderPtr) {
    if (orderPtr == nullptr) {
        return;
    }

    registerOrderNumber(orderPtr);
    const int orderNum = m_orderIdToNumber.value(orderPtr->getId());

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Заказ №%1").arg(orderNum));
    auto *lay = new QVBoxLayout(&dlg);

    const QString info = QStringLiteral(
                             "Заказ №%1\n"
                             "Дата оформления: %2\n"
                             "Срок выполнения: %3\n"
                             "Статус: %4\n"
                             "Тип издания: %5\n"
                             "Стоимость: %6 BYN"
                             )
                             .arg(orderNum)
                             .arg(formatDate(orderPtr->getOrderDate()))
                             .arg(formatDate(orderPtr->getDeadline()))
                             .arg(statusLabel(orderPtr->getStatus()))
                             .arg(itemTypeLabel(orderPtr->getItem()))
                             .arg(QString::number(static_cast<double>(orderPtr->getPayment()), 'f', 2));

    auto *infoLbl = new QLabel(info, &dlg);
    infoLbl->setWordWrap(true);
    lay->addWidget(infoLbl);

    lay->addWidget(new QLabel(QStringLiteral("Прикреплённые файлы:"), &dlg));
    auto *filesList = new QListWidget(&dlg);
    const auto &files = orderPtr->getAttachments();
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

    auto *btnRow = new QHBoxLayout();
    auto *btnOpen = new QPushButton(QStringLiteral("Открыть файл"), &dlg);
    auto *btnClose = new QPushButton(QStringLiteral("Закрыть"), &dlg);
    btnOpen->setEnabled(!files.empty());
    btnRow->addWidget(btnOpen);
    btnRow->addStretch();
    btnRow->addWidget(btnClose);
    lay->addLayout(btnRow);

    connect(btnOpen, &QPushButton::clicked, &dlg, [&dlg, filesList]() {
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
    connect(btnClose, &QPushButton::clicked, &dlg, &QDialog::accept);

    dlg.exec();
}
