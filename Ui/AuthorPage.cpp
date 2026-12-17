#include "Ui/AuthorPage.h"
#include "ui_AuthorPage.h"

#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

#include <QComboBox>
#include <QDate>
#include <QDialog>
#include <QFile>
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

#include "Article.h"
#include "AttachmentService.h"
#include "AuthorizationInfo.h"
#include "Book.h"
#include "Collection.h"
#include "PublishingSystemException.h"
#include "Ui/LoginPage.h"
#include "WorkStorage.h"

namespace {

constexpr int kDefaultBookPages = 100;
constexpr int kDefaultArticleVolumes = 1;
constexpr int kProfileRowsCount = 5;
constexpr int kWorksNumberColumn = 0;
constexpr int kWorksTitleColumn = 1;
constexpr int kWorksTypeColumn = 2;
constexpr int kWorksActionColumn = 3;
constexpr int kProfileLabelColumn = 0;
constexpr int kProfileValueColumn = 1;
constexpr int kPriceFieldMaxWidth = 130;
constexpr int kPriceDecimals = 2;

enum class AuthorTabIndex : int {
    Works = 0,
    Profile = 1
};

enum class AuthorProfileRow : int {
    Login = 0,
    Password = 1,
    Name = 2,
    FirstName = 3,
    LastName = 4
};

const QString kPasswordMask = QStringLiteral("********");
const QString kManuscriptFilter = QStringLiteral(
    "Книги и рукописи (*.epub *.pdf *.docx *.txt *.md *.rtf);;Все файлы (*.*)"
    );

void fitTable(QTableWidget *table) {
    if (table == nullptr) {
        return;
    }
    table->resizeColumnsToContents();
    table->resizeRowsToContents();
    if (QHeaderView *header = table->horizontalHeader()) {
        header->setStretchLastSection(true);
    }
}

bool parseBynPrice(const QString &rawText, double &outPrice) {
    QString normalized = rawText.trimmed();
    normalized.replace(QChar(','), QChar('.'));
    if (normalized.isEmpty()) {
        return false;
    }
    bool ok = false;
    const double val = normalized.toDouble(&ok);
    if (!ok || !std::isfinite(val) || val < 0.0) {
        return false;
    }
    outPrice = val;
    return true;
}

QString formatByn(double amount) {
    return QString::number(amount, 'f', kPriceDecimals);
}

QString workKindLabel(const Item *itemPtr) {
    if (dynamic_cast<const Book *>(itemPtr) != nullptr) {
        return QStringLiteral("Книга");
    }
    return QStringLiteral("Статья");
}

void attachToItem(Publisher &publisher, int itemId, const Attachment &att) {
    AttachmentRequest req;
    req.ownerId = itemId;
    req.fileName = att.originalName.toStdString();
    req.filePath = att.storedPath.toStdString();
    req.sizeBytes = att.sizeBytes;
    publisher.attachItemFile(req);
}

void persistWork(const Author &author, const Item &workItem) {
    WorkStorage storage;
    StoredWork record;
    if (const auto *auth = author.getAuth()) {
        record.authorLogin = auth->getLogin();
    }
    record.title = workItem.getTitle();
    record.genre = workItem.getGenre();
    record.year = workItem.getYear();
    record.pages = workItem.getPages();
    for (const AttachedFile &f : workItem.getAttachments()) {
        record.attachments.push_back(f);
    }
    (void)storage.saveWork(record);
}
} // namespace

AuthorWindow::AuthorWindow(Publisher &publisher, Author *author, QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::AuthorWindow)
    , m_publisher(publisher)
    , m_author(author) {
    ui->setupUi(this);

    prepareProfileCells();
    bindSignals();
    switchPage(std::to_underlying(AuthorTabIndex::Works));

    refreshWorks();
    refreshProfile();
}

AuthorWindow::~AuthorWindow() {
    delete ui;
    ui = nullptr;
}

void AuthorWindow::prepareProfileCells() {
    if (ui == nullptr || ui->profileTable == nullptr) {
        return;
    }

    for (int r = 0; r < kProfileRowsCount; ++r) {
        if (ui->profileTable->item(r, kProfileLabelColumn) == nullptr) {
            ui->profileTable->setItem(r, kProfileLabelColumn, new QTableWidgetItem());
        }
        if (QTableWidgetItem *labelItem = ui->profileTable->item(r, kProfileLabelColumn)) {
            Qt::ItemFlags labelFlags = labelItem->flags();
            labelFlags &= ~Qt::ItemIsEditable;
            labelItem->setFlags(labelFlags);
        }

        if (ui->profileTable->item(r, kProfileValueColumn) == nullptr) {
            ui->profileTable->setItem(r, kProfileValueColumn, new QTableWidgetItem());
        }
    }
}

void AuthorWindow::switchPage(int pageIndex) {
    if (ui == nullptr) {
        return;
    }
    if (ui->btnWorks != nullptr) {
        ui->btnWorks->setChecked(pageIndex == std::to_underlying(AuthorTabIndex::Works));
    }
    if (ui->btnProfile != nullptr) {
        ui->btnProfile->setChecked(pageIndex == std::to_underlying(AuthorTabIndex::Profile));
    }
    if (ui->m_stack != nullptr && pageIndex >= 0 && pageIndex < ui->m_stack->count()) {
        ui->m_stack->setCurrentIndex(pageIndex);
    }

    if (pageIndex == std::to_underlying(AuthorTabIndex::Works)) {
        const QString filter = (ui->searchEdit != nullptr) ? ui->searchEdit->text() : QString();
        refreshWorks(filter);
    } else if (pageIndex == std::to_underlying(AuthorTabIndex::Profile)) {
        refreshProfile();
    }
}

void AuthorWindow::bindSignals() {
    if (ui == nullptr) {
        return;
    }
    if (ui->btnWorks != nullptr) {
        connect(ui->btnWorks, &QPushButton::clicked, this, [this]() {
            switchPage(std::to_underlying(AuthorTabIndex::Works));
        });
    }
    if (ui->btnProfile != nullptr) {
        connect(ui->btnProfile, &QPushButton::clicked, this, [this]() {
            switchPage(std::to_underlying(AuthorTabIndex::Profile));
        });
    }
    if (ui->btnLogout != nullptr) {
        connect(ui->btnLogout, &QPushButton::clicked, this, [this]() {
            auto *loginWin = new login(m_publisher);
            loginWin->show();
            hide();
            QTimer::singleShot(0, this, [this]() { deleteLater(); });
        });
    }

    if (ui->btnPublishWork != nullptr) {
        connect(ui->btnPublishWork, &QPushButton::clicked, this, [this]() { showPublishDialog(); });
    }
    if (ui->searchEdit != nullptr) {
        connect(ui->searchEdit, &QLineEdit::textChanged, this, [this](const QString &txt) { refreshWorks(txt); });
    }
    if (ui->worksTable != nullptr) {
        connect(ui->worksTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
            if (ui == nullptr || ui->worksTable == nullptr || m_author == nullptr) {
                return;
            }
            const QTableWidgetItem *idItem = ui->worksTable->item(row, kWorksNumberColumn);
            if (idItem == nullptr) {
                return;
            }
            const int rowNum = idItem->text().toInt();
            const auto &works = m_author->getWorks();
            if (rowNum >= 1 && static_cast<std::size_t>(rowNum) <= works.size()) {
                showWorkDialog(works[static_cast<std::size_t>(rowNum - 1)]);
            }
        });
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

bool AuthorWindow::confirmAction(QWidget *parent, const QString &title, const QString &text) {
    QMessageBox box(QMessageBox::Question, title, text, QMessageBox::NoButton, parent);
    QPushButton *btnYes = box.addButton(QStringLiteral("Да"), QMessageBox::AcceptRole);
    box.addButton(QStringLiteral("Нет"), QMessageBox::RejectRole);
    box.exec();
    return box.clickedButton() == btnYes;
}

QString AuthorWindow::formatWorkInfo(const Item *itemPtr) {
    if (itemPtr == nullptr) {
        return QString();
    }

    QStringList lines;
    if (const auto *book = dynamic_cast<const Book *>(itemPtr)) {
        lines << QStringLiteral("Тип: Книга")
              << QStringLiteral("Название: %1").arg(QString::fromStdString(book->getTitle()))
              << QStringLiteral("Тематика: %1").arg(QString::fromStdString(book->getGenre()))
              << QStringLiteral("Страниц: %1").arg(book->getPages())
              << QStringLiteral("Год: %1").arg(book->getYear());
    } else if (const auto *art = dynamic_cast<const Article *>(itemPtr)) {
        lines << QStringLiteral("Тип: Статья")
              << QStringLiteral("Название: %1").arg(QString::fromStdString(art->getTitle()))
              << QStringLiteral("Тематика: %1").arg(QString::fromStdString(art->getGenre()))
              << QStringLiteral("Год: %1").arg(art->getYear())
              << QStringLiteral("Томов: %1").arg(art->getVolumes());
    }
    lines << QStringLiteral("Стоимость: %1 BYN").arg(formatByn(itemPtr->calculatePrice()));
    return lines.join(QStringLiteral("\n"));
}

void AuthorWindow::beginProfileEdit() {
    if (ui == nullptr || ui->profileTable == nullptr) {
        return;
    }
    if (m_author != nullptr && m_author->getAuth() != nullptr) {
        QTableWidgetItem *passItem = ui->profileTable->item(
            std::to_underlying(AuthorProfileRow::Password),
            kProfileValueColumn
            );
        if (passItem != nullptr) {
            passItem->setText(QString::fromStdString(m_author->getAuth()->getPassword()));
        }
        ui->profileTable->setEditTriggers(
            QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed
            );
        ui->profileTable->setCurrentCell(0, kProfileValueColumn);
        if (QTableWidgetItem *firstItem = ui->profileTable->item(0, kProfileValueColumn)) {
            ui->profileTable->editItem(firstItem);
        }
    }
    if (ui->bioEdit != nullptr) {
        ui->bioEdit->setReadOnly(false);
    }
}

void AuthorWindow::saveProfileChanges() {
    if (ui == nullptr || m_author == nullptr || ui->profileTable == nullptr) {
        return;
    }

    const auto readRow = [this](AuthorProfileRow row) -> QString {
        const QTableWidgetItem *item = ui->profileTable->item(std::to_underlying(row), kProfileValueColumn);
        if (item == nullptr) {
            return QString();
        }
        return item->text().trimmed();
    };

    try {
        const QString newLogin = readRow(AuthorProfileRow::Login);
        const QString newPass = readRow(AuthorProfileRow::Password);
        if (m_author->getAuth() != nullptr) {
            if (!newLogin.isEmpty()) {
                m_author->getAuth()->setLogin(newLogin.toStdString());
            }
            if (!newPass.isEmpty() && newPass != kPasswordMask) {
                m_author->getAuth()->setPassword(newPass.toStdString());
            }
            m_publisher.syncAuthIndex(m_author);
        }
        const QString newName = readRow(AuthorProfileRow::Name);
        if (!newName.isEmpty()) {
            m_author->setName(newName.toStdString());
        }
        m_author->setFirstName(readRow(AuthorProfileRow::FirstName).toStdString());
        m_author->setLastName(readRow(AuthorProfileRow::LastName).toStdString());
        if (ui->bioEdit != nullptr) {
            m_author->setBiography(ui->bioEdit->toPlainText().trimmed().toStdString());
        }
    } catch (const PublishingSystemException &ex) {
        QMessageBox::warning(this, QStringLiteral("Ошибка сохранения"), QString::fromStdString(ex.what()));
        return;
    }

    ui->profileTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    QTableWidgetItem *passItem = ui->profileTable->item(
        std::to_underlying(AuthorProfileRow::Password),
        kProfileValueColumn
        );
    if (passItem != nullptr) {
        passItem->setText(kPasswordMask);
    }
    if (ui->bioEdit != nullptr) {
        ui->bioEdit->setReadOnly(true);
    }
    QMessageBox::information(this, QStringLiteral("Сохранено"), QStringLiteral("Данные автора обновлены."));
}

void AuthorWindow::deleteCurrentAuthorAccount() {
    if (m_author == nullptr) {
        return;
    }
    try {
        m_publisher.removePerson(m_author->getId());
    } catch (const PublishingSystemException &ex) {
        QMessageBox::warning(this, QStringLiteral("Ошибка"), QString::fromStdString(ex.what()));
        return;
    }
    m_author = nullptr;
    auto *loginWin = new login(m_publisher);
    loginWin->show();
    hide();
    QTimer::singleShot(0, this, [this]() { deleteLater(); });
}

void AuthorWindow::showPublishDialog() {
    if (m_author == nullptr) {
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Публикация работы"));
    auto *lay = new QVBoxLayout(&dlg);

    auto *formRow = new QHBoxLayout();
    auto *typeCombo = new QComboBox(&dlg);
    typeCombo->addItems({QStringLiteral("Книга"), QStringLiteral("Статья")});

    auto *titleEdit = new QLineEdit(&dlg);
    titleEdit->setPlaceholderText(QStringLiteral("Название"));

    auto *fieldEdit = new QLineEdit(&dlg);
    fieldEdit->setPlaceholderText(QStringLiteral("Тематика"));

    auto *countEdit = new QLineEdit(&dlg);
    countEdit->setPlaceholderText(QStringLiteral("Стр."));

    auto *priceEdit = new QLineEdit(&dlg);
    priceEdit->setPlaceholderText(QStringLiteral("Стоимость"));
    priceEdit->setMaximumWidth(kPriceFieldMaxWidth);

    auto *btnParse = new QPushButton(QStringLiteral("Авто-разбор рукописи"), &dlg);
    auto *btnPublish = new QPushButton(QStringLiteral("Опубликовать"), &dlg);

    formRow->addWidget(typeCombo);
    formRow->addWidget(titleEdit, 1);
    formRow->addWidget(fieldEdit);
    formRow->addWidget(countEdit);
    formRow->addWidget(priceEdit);
    formRow->addWidget(btnParse);
    formRow->addWidget(btnPublish);
    lay->addLayout(formRow);

    auto *metricsLbl = new QLabel(QStringLiteral("Выберите файл рукописи для авто-заполнения сведений."), &dlg);
    metricsLbl->setWordWrap(true);
    lay->addWidget(metricsLbl);

    lay->addWidget(new QLabel(QStringLiteral("Описание работы:"), &dlg));
    auto *descEdit = new QPlainTextEdit(&dlg);
    lay->addWidget(descEdit);

    auto *filesRow = new QHBoxLayout();
    auto *addFileBtn = new QPushButton(QStringLiteral("Прикрепить файл (до 10 МБ)"), &dlg);
    auto *remFileBtn = new QPushButton(QStringLiteral("Удалить файл"), &dlg);
    auto *attList = new QListWidget(&dlg);

    const auto refreshPending = [&]() {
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
    refreshPending();

    EbookData importedData;
    bool hasImportedData = false;

    connect(btnParse, &QPushButton::clicked, &dlg, [&]() {
        const QString path = QFileDialog::getOpenFileName(
            &dlg,
            QStringLiteral("Выберите файл книги или рукописи"),
            QString(),
            kManuscriptFilter
            );
        if (path.isEmpty()) {
            return;
        }

        Attachment addedSingle;
        bool addedSingleFlag = false;
        try {
            AttachmentManager::validateFile(path, m_pendingAttachments.size());
            addedSingle = AttachmentManager::copyToStorage(path);
            m_pendingAttachments.append(addedSingle);
            addedSingleFlag = true;
            refreshPending();
        } catch (const PublishingSystemException &ex) {
            QMessageBox::warning(&dlg, QStringLiteral("Вложение"), QString::fromStdString(ex.what()));
            return;
        }

        const int countBeforeThisFile = m_pendingAttachments.size() - (addedSingleFlag ? 1 : 0);
        try {
            importedData = m_importer.importFromFile(
                path,
                titleEdit->text(),
                countBeforeThisFile
                );
            hasImportedData = true;
        } catch (const PublishingSystemException &ex) {
            if (addedSingleFlag) {
                QFile::remove(addedSingle.storedPath);
                m_pendingAttachments.removeLast();
                refreshPending();
            }
            QMessageBox::warning(&dlg, QStringLiteral("Авто-разбор"), QString::fromStdString(ex.what()));
            return;
        }

        if (addedSingleFlag && !importedData.preparedAttachments.isEmpty()) {
            const bool isSplitParts = (importedData.preparedAttachments.size() > 1)
            || (importedData.preparedAttachments.first().originalName != addedSingle.originalName);
            if (isSplitParts) {
                QFile::remove(addedSingle.storedPath);
                m_pendingAttachments.removeLast();
                for (const Attachment &part : importedData.preparedAttachments) {
                    if (m_pendingAttachments.size() >= AttachmentManager::MAX_FILES) {
                        break;
                    }
                    m_pendingAttachments.append(part);
                }
                refreshPending();
            }
        }

        const int typeIdx = typeCombo->findText(importedData.suggestedType);
        if (typeIdx >= 0) {
            typeCombo->setCurrentIndex(typeIdx);
        }
        if (!importedData.title.isEmpty()) {
            titleEdit->setText(importedData.title);
        }
        if (!importedData.field.isEmpty()) {
            fieldEdit->setText(importedData.field);
        }
        countEdit->setText(QString::number(importedData.countValue));
        if (!importedData.annotation.isEmpty()) {
            descEdit->setPlainText(importedData.annotation);
        }

        metricsLbl->setText(
            QStringLiteral(
                "Формат: %1  Объём: ~%2 стр.  Чтение: ~%3 мин.\n"
                "Глав найдено: %4"
                )
                .arg(importedData.formatLabel)
                .arg(importedData.estimatedPages)
                .arg(importedData.readingMinutes)
                .arg(importedData.chapters.size())
            );
    });

    filesRow->addWidget(addFileBtn);
    filesRow->addWidget(remFileBtn);
    filesRow->addWidget(attList, 1);
    lay->addLayout(filesRow);

    connect(addFileBtn, &QPushButton::clicked, &dlg, [&]() {
        const QStringList paths = QFileDialog::getOpenFileNames(
            &dlg,
            QStringLiteral("Выберите файлы работы (до 10 МБ каждый, макс. 5 файлов)")
            );
        for (const QString &path : paths) {
            try {
                AttachmentManager::validateFile(path, m_pendingAttachments.size());
                m_pendingAttachments.append(AttachmentManager::copyToStorage(path));
            } catch (const PublishingSystemException &ex) {
                QMessageBox::warning(&dlg, QStringLiteral("Вложение"), QString::fromStdString(ex.what()));
            }
        }
        refreshPending();
    });

    connect(remFileBtn, &QPushButton::clicked, &dlg, [&]() {
        const int row = attList->currentRow();
        if (row >= 0 && row < m_pendingAttachments.size()) {
            QFile::remove(m_pendingAttachments[row].storedPath);
            m_pendingAttachments.removeAt(row);
            refreshPending();
        }
    });

    connect(btnPublish, &QPushButton::clicked, &dlg, [&]() {
        const QString title = titleEdit->text().trimmed();
        if (title.isEmpty()) {
            QMessageBox::warning(&dlg, QStringLiteral("Публикация"), QStringLiteral("Введите название работы."));
            return;
        }

        double customPriceByn = 0.0;
        const bool hasCustomPrice = parseBynPrice(priceEdit->text(), customPriceByn);
        if (!priceEdit->text().trimmed().isEmpty() && !hasCustomPrice) {
            QMessageBox::warning(
                &dlg,
                QStringLiteral("Стоимость"),
                QStringLiteral("Введите корректную стоимость в BYN (неотрицательное число).")
                );
            return;
        }

        const QString trimmedField = fieldEdit->text().trimmed();
        const QString field = trimmedField.isEmpty() ? QStringLiteral("Общее") : trimmedField;

        const bool isBookType = (typeCombo->currentText() == QStringLiteral("Книга"));
        int countVal = countEdit->text().toInt();
        if (countVal <= 0) {
            countVal = isBookType ? kDefaultBookPages : kDefaultArticleVolumes;
        }

        const int year = QDate::currentDate().year();
        Item *published = nullptr;

        try {
            if (isBookType) {
                auto *book = new Book(
                    title.toStdString(),
                    field.toStdString(),
                    countVal,
                    year,
                    m_author,
                    &m_publisher
                    );
                if (hasImportedData) {
                    m_importer.applyToBook(book, importedData);
                }
                if (hasCustomPrice) {
                    book->setCustomPrice(customPriceByn);
                }
                m_importer.attachWork(book, m_author, m_publisher);
                published = book;
            } else {
                auto *art = new Article(
                    title.toStdString(),
                    field.toStdString(),
                    kDefaultBookPages,
                    year,
                    m_author,
                    countVal
                    );
                if (hasCustomPrice) {
                    art->setCustomPrice(customPriceByn);
                }
                m_importer.attachWork(art, m_author, m_publisher);
                published = art;
            }

            if (published != nullptr) {
                for (const Attachment &att : m_pendingAttachments) {
                    attachToItem(m_publisher, published->getId(), att);
                }
                if (m_author != nullptr) {
                    persistWork(*m_author, *published);
                }
            }
        } catch (const PublishingSystemException &ex) {
            QMessageBox::warning(&dlg, QStringLiteral("Ошибка публикации"), QString::fromStdString(ex.what()));
            return;
        }

        m_pendingAttachments.clear();
        const QString filter = (ui != nullptr && ui->searchEdit != nullptr) ? ui->searchEdit->text() : QString();
        refreshWorks(filter);
        QMessageBox::information(&dlg, QStringLiteral("Опубликовано"), QStringLiteral("Работа опубликована в каталоге."));
        dlg.accept();
    });

    dlg.exec();
}

void AuthorWindow::showAccountDialog() {
    if (m_author == nullptr) {
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Управление аккаунтом"));
    auto *lay = new QVBoxLayout(&dlg);

    auto *hint = new QLabel(
        QStringLiteral("Удаление аккаунта удалит учётную запись без возможности восстановления."),
        &dlg
        );
    hint->setWordWrap(true);
    lay->addWidget(hint);

    auto *btnDel = new QPushButton(QStringLiteral("Удалить аккаунт"), &dlg);
    lay->addWidget(btnDel);

    connect(btnDel, &QPushButton::clicked, &dlg, [this, &dlg]() {
        if (!confirmAction(&dlg, QStringLiteral("Удаление учётной записи"), QStringLiteral("Вы уверены? Это действие нельзя отменить."))) {
            return;
        }
        dlg.accept();
        deleteCurrentAuthorAccount();
    });

    dlg.exec();
}

void AuthorWindow::refreshWorks(const QString &filter) {
    if (ui == nullptr || ui->worksTable == nullptr) {
        return;
    }
    ui->worksTable->setRowCount(0);

    if (m_author == nullptr) {
        fitTable(ui->worksTable);
        return;
    }

    const QString q = filter.trimmed().toLower();
    Collection<Item *> worksCol;
    for (Item *itemPtr : m_author->getWorks()) {
        if (itemPtr != nullptr) {
            worksCol.add(itemPtr);
        }
    }

    const std::vector<Item *> filtered = worksCol.filter([&q](const Item *itemPtr) {
        if (itemPtr == nullptr) {
            return false;
        }
        if (q.isEmpty()) {
            return true;
        }
        const QString title = QString::fromStdString(itemPtr->getTitle());
        const QString kind = workKindLabel(itemPtr);
        return title.toLower().contains(q) || kind.toLower().contains(q);
    });

    int tableRow = 0;
    for (Item *itemPtr : filtered) {
        if (itemPtr == nullptr) {
            continue;
        }

        const QString title = QString::fromStdString(itemPtr->getTitle());
        const QString kind = workKindLabel(itemPtr);
        const QString numStr = QString::number(tableRow + 1);

        if (!q.isEmpty() && !numStr.contains(q)) {
            const bool matchesText = title.toLower().contains(q) || kind.toLower().contains(q);
            if (!matchesText) {
                continue;
            }
        }

        ui->worksTable->insertRow(tableRow);
        ui->worksTable->setItem(tableRow, kWorksNumberColumn, new QTableWidgetItem(numStr));
        ui->worksTable->setItem(tableRow, kWorksTitleColumn, new QTableWidgetItem(title));
        ui->worksTable->setItem(tableRow, kWorksTypeColumn, new QTableWidgetItem(kind));

        auto *btnDetails = new QPushButton(QStringLiteral("Подробнее"), ui->worksTable);
        const int currentRow = tableRow;
        connect(btnDetails, &QPushButton::clicked, this, [this, currentRow, itemPtr]() {
            if (ui != nullptr && ui->worksTable != nullptr) {
                ui->worksTable->selectRow(currentRow);
            }
            showWorkDialog(itemPtr);
        });
        ui->worksTable->setCellWidget(tableRow, kWorksActionColumn, btnDetails);

        ++tableRow;
    }

    fitTable(ui->worksTable);

    if (tableRow > 0) {
        ui->worksTable->selectRow(0);
    }
}

void AuthorWindow::refreshProfile() {
    if (ui == nullptr || ui->profileTable == nullptr) {
        return;
    }
    ui->profileTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    if (ui->bioEdit != nullptr) {
        ui->bioEdit->setReadOnly(true);
    }
    if (m_author == nullptr) {
        return;
    }

    QString loginText;
    if (m_author->getAuth() != nullptr) {
        loginText = QString::fromStdString(m_author->getAuth()->getLogin());
    }
    if (QTableWidgetItem *loginItem = ui->profileTable->item(std::to_underlying(AuthorProfileRow::Login), kProfileValueColumn)) {
        loginItem->setText(loginText);
    }
    if (QTableWidgetItem *passItem = ui->profileTable->item(std::to_underlying(AuthorProfileRow::Password), kProfileValueColumn)) {
        passItem->setText(kPasswordMask);
    }
    if (QTableWidgetItem *nameItem = ui->profileTable->item(std::to_underlying(AuthorProfileRow::Name), kProfileValueColumn)) {
        nameItem->setText(QString::fromStdString(m_author->getName()));
    }
    if (QTableWidgetItem *firstItem = ui->profileTable->item(std::to_underlying(AuthorProfileRow::FirstName), kProfileValueColumn)) {
        firstItem->setText(QString::fromStdString(m_author->getFirstName()));
    }
    if (QTableWidgetItem *lastItem = ui->profileTable->item(std::to_underlying(AuthorProfileRow::LastName), kProfileValueColumn)) {
        lastItem->setText(QString::fromStdString(m_author->getLastName()));
    }
    if (ui->bioEdit != nullptr) {
        ui->bioEdit->setPlainText(QString::fromStdString(m_author->getBiography()));
    }
}

void AuthorWindow::showWorkDialog(Item *itemPtr) {
    if (itemPtr == nullptr) {
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Редактирование работы"));
    auto *lay = new QVBoxLayout(&dlg);

    auto *info = new QLabel(formatWorkInfo(itemPtr), &dlg);
    info->setWordWrap(true);
    lay->addWidget(info);

    lay->addWidget(new QLabel(QStringLiteral("Название:"), &dlg));
    auto *titleEdit = new QLineEdit(QString::fromStdString(itemPtr->getTitle()), &dlg);
    lay->addWidget(titleEdit);

    lay->addWidget(new QLabel(QStringLiteral("Тематика:"), &dlg));
    auto *fieldEdit = new QLineEdit(QString::fromStdString(itemPtr->getGenre()), &dlg);
    lay->addWidget(fieldEdit);

    lay->addWidget(new QLabel(QStringLiteral("Год:"), &dlg));
    auto *yearEdit = new QLineEdit(QString::number(itemPtr->getYear()), &dlg);
    lay->addWidget(yearEdit);

    const bool isBook = (dynamic_cast<const Book *>(itemPtr) != nullptr);
    auto *art = dynamic_cast<Article *>(itemPtr);

    const QString countLabelText = isBook
                                       ? QStringLiteral("Количество страниц:")
                                       : QStringLiteral("Количество томов:");
    const int countValue = (art != nullptr) ? art->getVolumes() : itemPtr->getPages();

    lay->addWidget(new QLabel(countLabelText, &dlg));
    auto *countEdit = new QLineEdit(QString::number(countValue), &dlg);
    lay->addWidget(countEdit);

    lay->addWidget(new QLabel(QStringLiteral("Стоимость (BYN):"), &dlg));
    const QString initialPrice = (itemPtr->getCustomPrice() >= 0.0)
                                     ? formatByn(itemPtr->getCustomPrice())
                                     : QString();
    auto *priceEdit = new QLineEdit(initialPrice, &dlg);
    priceEdit->setPlaceholderText(QStringLiteral("Стоимость"));
    lay->addWidget(priceEdit);

    lay->addWidget(new QLabel(QStringLiteral("Прикреплённые файлы:"), &dlg));
    auto *filesList = new QListWidget(&dlg);

    const auto reloadFiles = [itemPtr, filesList]() {
        filesList->clear();
        for (const AttachedFile &f : itemPtr->getAttachments()) {
            auto *it = new QListWidgetItem(
                QStringLiteral("%1 (%2)").arg(
                    QString::fromStdString(f.fileName),
                    AttachmentManager::formatSize(f.sizeBytes)
                    ),
                filesList
                );
            it->setData(Qt::UserRole, QString::fromStdString(f.filePath));
        }
    };
    reloadFiles();
    lay->addWidget(filesList);

    auto *fileBtnsRow = new QHBoxLayout();
    auto *btnAddFile = new QPushButton(QStringLiteral("Добавить файл"), &dlg);
    auto *btnOpenFile = new QPushButton(QStringLiteral("Открыть"), &dlg);
    auto *btnDelFile = new QPushButton(QStringLiteral("Удалить файл"), &dlg);
    fileBtnsRow->addWidget(btnAddFile);
    fileBtnsRow->addWidget(btnOpenFile);
    fileBtnsRow->addWidget(btnDelFile);
    fileBtnsRow->addStretch();
    lay->addLayout(fileBtnsRow);

    connect(btnAddFile, &QPushButton::clicked, &dlg, [&]() {
        const QString path = QFileDialog::getOpenFileName(&dlg, QStringLiteral("Выберите файл (до 10 МБ)"));
        if (path.isEmpty()) {
            return;
        }
        try {
            AttachmentManager::validateFile(path, static_cast<int>(itemPtr->getAttachments().size()));
            const Attachment att = AttachmentManager::copyToStorage(path);
            attachToItem(m_publisher, itemPtr->getId(), att);
            if (m_author != nullptr) {
                persistWork(*m_author, *itemPtr);
            }
            reloadFiles();
        } catch (const PublishingSystemException &ex) {
            QMessageBox::warning(&dlg, QStringLiteral("Вложение"), QString::fromStdString(ex.what()));
        }
    });

    connect(btnOpenFile, &QPushButton::clicked, &dlg, [&dlg, filesList]() {
        const QListWidgetItem *cur = filesList->currentItem();
        if (cur == nullptr) {
            return;
        }
        try {
            AttachmentManager::openFile(cur->data(Qt::UserRole).toString());
        } catch (const PublishingSystemException &ex) {
            QMessageBox::warning(&dlg, QStringLiteral("Файл"), QString::fromStdString(ex.what()));
        }
    });

    connect(btnDelFile, &QPushButton::clicked, &dlg, [&]() {
        const int r = filesList->currentRow();
        if (r < 0) {
            return;
        }
        const auto &files = itemPtr->getAttachments();
        if (static_cast<std::size_t>(r) < files.size()) {
            try {
                QFile::remove(QString::fromStdString(files[static_cast<std::size_t>(r)].filePath));
                m_publisher.removeItemFile(itemPtr->getId(), static_cast<std::size_t>(r));
                if (m_author != nullptr) {
                    persistWork(*m_author, *itemPtr);
                }
                reloadFiles();
            } catch (const PublishingSystemException &ex) {
                QMessageBox::warning(&dlg, QStringLiteral("Вложение"), QString::fromStdString(ex.what()));
            }
        }
    });

    auto *row = new QHBoxLayout();
    auto *btnSaveWork = new QPushButton(QStringLiteral("Сохранить изменения"), &dlg);
    auto *btnDelWork = new QPushButton(QStringLiteral("Удалить работу"), &dlg);
    row->addWidget(btnSaveWork);
    row->addWidget(btnDelWork);
    row->addStretch();
    lay->addLayout(row);

    connect(btnSaveWork, &QPushButton::clicked, &dlg, [&]() {
        const QString newTitle = titleEdit->text().trimmed();
        if (newTitle.isEmpty()) {
            QMessageBox::warning(&dlg, QStringLiteral("Редактирование"), QStringLiteral("Название не может быть пустым."));
            return;
        }

        const QString trimmedPrice = priceEdit->text().trimmed();
        double parsedPrice = 0.0;
        if (!trimmedPrice.isEmpty() && !parseBynPrice(trimmedPrice, parsedPrice)) {
            QMessageBox::warning(
                &dlg,
                QStringLiteral("Стоимость"),
                QStringLiteral("Введите корректную стоимость в BYN (неотрицательное число).")
                );
            return;
        }

        const QString newField = fieldEdit->text().trimmed();
        if (!newField.isEmpty()) {
            itemPtr->setGenre(newField.toStdString());
        }

        bool okYear = false;
        const int newYear = yearEdit->text().toInt(&okYear);
        if (okYear && newYear > 0) {
            itemPtr->setYear(newYear);
        }

        bool okCount = false;
        const int newCount = countEdit->text().toInt(&okCount);
        if (okCount && newCount > 0) {
            if (auto *book = dynamic_cast<Book *>(itemPtr)) {
                book->setPages(newCount);
            } else if (art != nullptr) {
                art->setVolumes(newCount);
            } else {
                itemPtr->setPages(newCount);
            }
        }

        if (trimmedPrice.isEmpty()) {
            itemPtr->clearCustomPrice();
        } else {
            itemPtr->setCustomPrice(parsedPrice);
        }

        itemPtr->setTitle(newTitle.toStdString());

        if (m_author != nullptr) {
            persistWork(*m_author, *itemPtr);
        }

        const QString filter = (ui != nullptr && ui->searchEdit != nullptr) ? ui->searchEdit->text() : QString();
        refreshWorks(filter);
        QMessageBox::information(&dlg, QStringLiteral("Сохранено"), QStringLiteral("Изменения работы сохранены."));
        dlg.accept();
    });

    connect(btnDelWork, &QPushButton::clicked, &dlg, [this, &dlg, itemPtr]() {
        if (!confirmAction(&dlg, QStringLiteral("Удаление работы"), QStringLiteral("Вы уверены? Это действие нельзя отменить."))) {
            return;
        }
        try {
            const int workId = itemPtr->getId();
            m_publisher.removeItemById(workId);
            if (m_author != nullptr) {
                m_author->removeWork(itemPtr);
            }
            const QString filter = (ui != nullptr && ui->searchEdit != nullptr) ? ui->searchEdit->text() : QString();
            refreshWorks(filter);
            QMessageBox::information(&dlg, QStringLiteral("Удаление"), QStringLiteral("Работа удалена."));
            dlg.accept();
        } catch (const PublishingSystemException &) {
            QMessageBox::warning(&dlg, QStringLiteral("Ошибка"), QStringLiteral("Ошибка при удалении работы."));
        }
    });

    dlg.exec();
}
