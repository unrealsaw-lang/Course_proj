#include "UiService.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <QAbstractItemView>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QPushButton>
#include <QStringList>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>

#include "Article.h"
#include "Book.h"
#include "CustomItem.h"
#include "Magazine.h"
#include "PublishingSystemException.h"
#include "Ui/LoginPage.h"

namespace {
constexpr int kDayMonthWidth = 2;
constexpr int kDecimalBase = 10;
} // namespace

UiService::UiService(Publisher &publisher) noexcept
    : m_publisher(publisher) {}

bool UiService::confirmAction(QWidget *parent, const QString &title, const QString &text) const {
    QMessageBox box(QMessageBox::Question, title, text, QMessageBox::NoButton, parent);
    QPushButton *btnYes = box.addButton(QStringLiteral("Да"), QMessageBox::AcceptRole);
    box.addButton(QStringLiteral("Нет"), QMessageBox::RejectRole);
    box.exec();
    return box.clickedButton() == btnYes;
}

void UiService::showError(QWidget *parent, const QString &title, const QString &message) const {
    QMessageBox::warning(parent, title, message);
}

void UiService::showInfo(QWidget *parent, const QString &title, const QString &message) const {
    QMessageBox::information(parent, title, message);
}

QString UiService::formatDate(const Date &d) const {
    return QStringLiteral("%1.%2.%3")
    .arg(d.day, kDayMonthWidth, kDecimalBase, QChar('0'))
        .arg(d.month, kDayMonthWidth, kDecimalBase, QChar('0'))
        .arg(d.year);
}

QString UiService::itemTypeLabel(const Item *itemPtr) const {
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

QString UiService::orderStatusLabel(OrderStatus status) const {
    switch (status) {
    case OrderStatus::Created:
        return QStringLiteral("Создан");
    case OrderStatus::Paid:
        return QStringLiteral("Оплачен");
    case OrderStatus::Done:
        return QStringLiteral("Выполнен");
    case OrderStatus::Cancelled:
        return QStringLiteral("Отменён");
    default:
        return QStringLiteral("Неизвестно");
    }
}

QString UiService::formatItemSummary(const Item *itemPtr, bool includePrice) const {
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
        lines << QStringLiteral("Число страниц: %1").arg(custom->getPages())
              << QStringLiteral("Цветная печать: %1").arg(custom->isColorPrint() ? QStringLiteral("Да") : QStringLiteral("Нет"))
              << QStringLiteral("Двусторонняя печать: %1").arg(custom->isTwoSided() ? QStringLiteral("Да") : QStringLiteral("Нет"));
        const QString note = QString::fromStdString(custom->getComment());
        if (!note.isEmpty()) {
            lines << QStringLiteral("Примечание: %1").arg(note);
        }
    }

    if (includePrice) {
        lines << QStringLiteral("Стоимость за экземпляр: %1 BYN").arg(QString::number(itemPtr->calculatePrice(), 'f', 2));
    }
    return lines.join(QStringLiteral("\n"));
}

void UiService::populateAttachmentsList(QListWidget *listWidget,
                                        const std::vector<AttachedFile> &files,
                                        const QString &emptyPlaceholder) const {
    if (listWidget == nullptr) {
        return;
    }
    listWidget->clear();
    if (files.empty()) {
        if (!emptyPlaceholder.isEmpty()) {
            listWidget->addItem(emptyPlaceholder);
        }
        return;
    }
    for (const AttachedFile &f : files) {
        auto *it = new QListWidgetItem(
            QStringLiteral("%1 (%2)").arg(
                QString::fromStdString(f.fileName),
                AttachmentManager::formatSize(f.sizeBytes)),
            listWidget);
        it->setData(Qt::UserRole, QString::fromStdString(f.filePath));
    }
}

void UiService::openAttachmentFromList(QWidget *parent, QListWidget *listWidget) const {
    if (listWidget == nullptr) {
        return;
    }
    QListWidgetItem *cur = listWidget->currentItem();
    if (cur == nullptr) {
        return;
    }
    try {
        AttachmentManager::openFile(cur->data(Qt::UserRole).toString());
    } catch (const PublishingSystemException &ex) {
        showError(parent, QStringLiteral("Файл"), QString::fromStdString(ex.what()));
    }
}

void UiService::switchToLoginWindow(QWidget *currentWindow) const {
    auto *loginWin = new login(m_publisher);
    loginWin->show();
    if (currentWindow != nullptr) {
        currentWindow->hide();
        QTimer::singleShot(0, currentWindow, [currentWindow]() { currentWindow->deleteLater(); });
    }
}

void UiService::prepareProfileTable(QTableWidget *table) const {
    if (table == nullptr) {
        return;
    }
    const int rows = std::min(table->rowCount(), kProfileRowsCount);
    for (int r = 0; r < rows; ++r) {
        if (table->item(r, kProfileLabelColumn) == nullptr) {
            table->setItem(r, kProfileLabelColumn, new QTableWidgetItem());
        }
        if (QTableWidgetItem *labelItem = table->item(r, kProfileLabelColumn)) {
            Qt::ItemFlags flags = labelItem->flags();
            flags &= ~Qt::ItemIsEditable;
            labelItem->setFlags(flags);
        }
        if (table->item(r, kProfileValueColumn) == nullptr) {
            table->setItem(r, kProfileValueColumn, new QTableWidgetItem());
        }
    }
}

void UiService::setProfileValue(QTableWidget *table, int row, const QString &text) const {
    if (table == nullptr || row < 0 || row >= table->rowCount()) {
        return;
    }
    if (QTableWidgetItem *item = table->item(row, kProfileValueColumn)) {
        item->setText(text);
    }
}

QString UiService::readProfileValue(const QTableWidget *table, int row) const {
    if (table == nullptr || row < 0 || row >= table->rowCount()) {
        return QString();
    }
    const QTableWidgetItem *item = table->item(row, kProfileValueColumn);
    return (item != nullptr) ? item->text().trimmed() : QString();
}

void UiService::beginProfileTableEdit(QTableWidget *table, const QString &rawPassword) const {
    if (table == nullptr) {
        return;
    }
    setProfileValue(table, kProfilePasswordRow, rawPassword);
    table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    table->setCurrentCell(0, kProfileValueColumn);
    if (QTableWidgetItem *firstItem = table->item(0, kProfileValueColumn)) {
        table->editItem(firstItem);
    }
}

void UiService::finishProfileTableEdit(QTableWidget *table) const {
    if (table == nullptr) {
        return;
    }
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    setProfileValue(table, kProfilePasswordRow, passwordMask());
}

bool UiService::parseBynPrice(const QString &rawText, double &outPrice) {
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

QString UiService::formatByn(double amount) {
    return QString::number(amount, 'f', kPriceDecimals);
}

int UiService::sanitizePageCount(int rawCount, int fallback) {
    return (rawCount > 0) ? rawCount : std::max(1, fallback);
}
