#include "FileManager.h"

#include <algorithm>
#include <fstream>
#include <map>
#include <vector>
#include <format>

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QFontMetrics>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QRect>
#include <QStringList>
#include <QMargins>

#include "Article.h"
#include "Book.h"
#include "CustomItem.h"
#include "InvalidDataException.h"
#include "Item.h"
#include "Magazine.h"
#include "Order.h"
#include "Publisher.h"

static const char *FilePath = "D:/Course_proj_qt/PublishingSystem/data";

namespace {

struct SalesRow {
    QString title;
    QString typeName;
    int quantity = 0;
    double totalSum = 0.0;
};

QString resolveItemType(const Item *itemPtr) {
    if (dynamic_cast<const Book *>(itemPtr) != nullptr) {
        return QStringLiteral("Книга");
    }
    if (dynamic_cast<const Magazine *>(itemPtr) != nullptr) {
        return QStringLiteral("Журнал");
    }
    if (dynamic_cast<const Article *>(itemPtr) != nullptr) {
        return QStringLiteral("Статья");
    }
    if (dynamic_cast<const CustomItem *>(itemPtr) != nullptr) {
        return QStringLiteral("Инд. заказ");
    }
    return QStringLiteral("Издание");
}

QString monthNameRu(int month) {
    static const QStringList kMonths{
        QStringLiteral("Январь"), QStringLiteral("Февраль"), QStringLiteral("Март"),
        QStringLiteral("Апрель"), QStringLiteral("Май"), QStringLiteral("Июнь"),
        QStringLiteral("Июль"), QStringLiteral("Август"), QStringLiteral("Сентябрь"),
        QStringLiteral("Октябрь"), QStringLiteral("Ноябрь"), QStringLiteral("Декабрь")
    };
    if (month >= 1 && month <= 12) {
        return kMonths[month - 1];
    }
    return QString::number(month);
}

QString resolveReportOutputPath(const QString &requestedPath) {
    const QString cleanPath = QDir::fromNativeSeparators(requestedPath.trimmed());
    const QFileInfo info(cleanPath);
    if (info.isRelative() && !cleanPath.contains(QChar('/'))) {
        return QDir(QString::fromLatin1(FilePath)).filePath(info.fileName());
    }
    return cleanPath;
}

} // namespace

void FileManager::logInfo(const std::string &category, const std::string &message) {
    appendLogLine("INFO", category, message);
}

std::string FileManager::s_logFilePath =
    (QDir(QString::fromLatin1(FilePath)).filePath(QStringLiteral("journal.log"))).toStdString();

void FileManager::ensureDataDirExists() {
    QDir dir(QString::fromLatin1(FilePath));
    if (!dir.exists()) {
        dir.mkpath(QStringLiteral("."));
    }
}

QString FileManager::getDataDirPath() {
    ensureDataDirExists();
    return QDir::toNativeSeparators(QDir(QString::fromLatin1(FilePath)).absolutePath());
}

void FileManager::setLogFilePath(const std::string &path) {
    if (!path.empty()) {
        s_logFilePath = path;
    }
}

std::string FileManager::getLogFilePath() {
    ensureDataDirExists();
    return s_logFilePath;
}

void FileManager::appendLogLine(const std::string &level,
                                const std::string &category,
                                const std::string &message) {
    ensureDataDirExists();
    std::ofstream out(s_logFilePath, std::ios::app);
    if (!out.is_open()) {
        return;
    }
    const std::string timestamp =
        QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")).toStdString();
    out << "[" << timestamp << "] [" << level << "] [" << category << "] " << message << "\n";
}

void FileManager::logLifecycle(const std::string &eventText) {
    appendLogLine("SYSTEM", "LIFECYCLE", eventText);
}

void FileManager::logException(const std::string &context, const std::string &errorMessage) {
    appendLogLine("EXCEPTION", context, errorMessage);
}
int FileManager::generateMonthlySalesPdfReport(const Publisher &publisher,
                                               int year,
                                               int month,
                                               const QString &pdfFilePath,
                                               double &outTotalRevenue) {
    if (pdfFilePath.trimmed().isEmpty()) {
        throw InvalidDataException("путь для сохранения PDF-отчёта не задан");
    }
    if (month < 1 || month > 12 || year <= 0) {
        throw InvalidDataException("некорректный период отчёта");
    }

    ensureDataDirExists();
    const QString resolvedPdfPath = resolveReportOutputPath(pdfFilePath);
    const QFileInfo pdfInfo(resolvedPdfPath);
    if (!pdfInfo.dir().exists()) {
        QDir().mkpath(pdfInfo.dir().absolutePath());
    }

    struct Key {
        QString title;
        QString typeName;
        bool operator<(const Key &other) const {
            if (title != other.title) {
                return title < other.title;
            }
            return typeName < other.typeName;
        }
    };

    std::map<Key, SalesRow> grouped;
    outTotalRevenue = 0.0;

    for (const Order *ord : publisher.getOrders()) {
        if (ord == nullptr) {
            continue;
        }
        const OrderStatus st = ord->getStatus();
        if (st != OrderStatus::Paid && st != OrderStatus::Done) {
            continue;
        }
        const Date d = ord->getOrderDate();
        if (d.year != year || d.month != month) {
            continue;
        }

        const Item *it = ord->getItem();
        const QString title = (it != nullptr)
                                  ? QString::fromStdString(it->getTitle())
                                  : QStringLiteral("Удалённое издание");
        const QString typeName = resolveItemType(it);
        const double amount = static_cast<double>(ord->getPayment());

        Key key{title, typeName};
        SalesRow &entry = grouped[key];
        entry.title = title;
        entry.typeName = typeName;
        entry.quantity += 1;
        entry.totalSum += amount;
        outTotalRevenue += amount;
    }

    std::vector<SalesRow> rows;
    rows.reserve(grouped.size());
    for (const auto &kv : grouped) {
        rows.push_back(kv.second);
    }

    QPdfWriter writer(resolvedPdfPath);
    writer.setPageSize(QPageSize(QPageSize::A4));
    writer.setResolution(300);

    QPageLayout layout = writer.pageLayout();
    layout.setUnits(QPageLayout::Millimeter);
    layout.setMargins(QMarginsF(15.0, 15.0, 15.0, 15.0));
    writer.setPageLayout(layout);

    QPainter painter(&writer);
    if (!painter.isActive()) {
        throw InvalidDataException("не удалось создать PDF-файл для записи отчёта");
    }

    const int pageW = writer.width();
    const int pageH = writer.height();
    int y = 0;

    QFont titleFont(QStringLiteral("Segoe UI"), 15, QFont::Bold);
    QFont subFont(QStringLiteral("Segoe UI"), 9);
    QFont headerFont(QStringLiteral("Segoe UI"), 9, QFont::Bold);
    QFont rowFont(QStringLiteral("Segoe UI"), 9);
    QFont totalFont(QStringLiteral("Segoe UI"), 10, QFont::Bold);

    painter.setPen(Qt::black);
    painter.setFont(titleFont);
    painter.drawText(QRect(0, y, pageW, 140),
                     Qt::AlignLeft | Qt::AlignVCenter,
                     QStringLiteral("ОТЧЁТ О ПРОДАЖАХ ИЗДАНИЙ"));
    y += 150;

    painter.setFont(subFont);
    const QString periodText = QStringLiteral("Период: %1 %2 г.   |   Сформирован: %3")
                                   .arg(monthNameRu(month))
                                   .arg(year)
                                   .arg(QDateTime::currentDateTime().toString(QStringLiteral("dd.MM.yyyy HH:mm")));
    painter.drawText(QRect(0, y, pageW, 100),
                     Qt::AlignLeft | Qt::AlignVCenter,
                     periodText);
    y += 120;

    painter.setPen(QPen(Qt::black, 4));
    painter.drawLine(0, y, pageW, y);
    y += 50;

    const int col0 = static_cast<int>(pageW * 0.08);
    const int col1 = static_cast<int>(pageW * 0.44);
    const int col2 = static_cast<int>(pageW * 0.16);
    const int col3 = static_cast<int>(pageW * 0.14);
    const int col4 = pageW - (col0 + col1 + col2 + col3);
    const int rowH = 125;
    const int pad = 24;

    auto drawRow = [&](int topY,
                       const QString &c0,
                       const QString &c1,
                       const QString &c2,
                       const QString &c3,
                       const QString &c4,
                       const QFont &font,
                       const QColor &bg,
                       bool boldBorder = false) {
        painter.setFont(font);
        painter.fillRect(0, topY, pageW, rowH, bg);

        painter.setPen(QPen(Qt::black, boldBorder ? 4 : 2));
        painter.drawRect(0, topY, col0, rowH);
        painter.drawRect(col0, topY, col1, rowH);
        painter.drawRect(col0 + col1, topY, col2, rowH);
        painter.drawRect(col0 + col1 + col2, topY, col3, rowH);
        painter.drawRect(col0 + col1 + col2 + col3, topY, col4, rowH);

        painter.setPen(Qt::black);
        painter.drawText(QRect(pad, topY, col0 - 2 * pad, rowH),
                         Qt::AlignCenter | Qt::AlignVCenter, c0);
        painter.drawText(QRect(col0 + pad, topY, col1 - 2 * pad, rowH),
                         Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, c1);
        painter.drawText(QRect(col0 + col1 + pad, topY, col2 - 2 * pad, rowH),
                         Qt::AlignCenter | Qt::AlignVCenter, c2);
        painter.drawText(QRect(col0 + col1 + col2 + pad, topY, col3 - 2 * pad, rowH),
                         Qt::AlignRight | Qt::AlignVCenter, c3);
        painter.drawText(QRect(col0 + col1 + col2 + col3 + pad, topY, col4 - 2 * pad, rowH),
                         Qt::AlignRight | Qt::AlignVCenter, c4);
    };

    const QColor whiteBg(255, 255, 255);
    const QColor lightGrayBg(242, 242, 242);

    drawRow(y,
            QStringLiteral("№"),
            QStringLiteral("Наименование"),
            QStringLiteral("Тип"),
            QStringLiteral("Кол-во"),
            QStringLiteral("Сумма, BYN"),
            headerFont,
            lightGrayBg,
            true);
    y += rowH;

    int totalQty = 0;
    if (rows.empty()) {
        drawRow(y,
                QStringLiteral("-"),
                QStringLiteral("Продаж за выбранный период нет"),
                QStringLiteral("-"),
                QStringLiteral("0"),
                QStringLiteral("0.00"),
                rowFont,
                whiteBg,
                false);
        y += rowH;
    } else {
        for (std::size_t i = 0; i < rows.size(); ++i) {
            if (y + rowH * 2 > pageH) {
                writer.newPage();
                y = 0;
                drawRow(y,
                        QStringLiteral("№"),
                        QStringLiteral("Наименование"),
                        QStringLiteral("Тип"),
                        QStringLiteral("Кол-во"),
                        QStringLiteral("Сумма, BYN"),
                        headerFont,
                        lightGrayBg,
                        true);
                y += rowH;
            }
            const SalesRow &r = rows[i];
            totalQty += r.quantity;
            drawRow(y,
                    QString::number(i + 1),
                    r.title,
                    r.typeName,
                    QString::number(r.quantity),
                    QString::number(r.totalSum, 'f', 2),
                    rowFont,
                    whiteBg,
                    false);
            y += rowH;
        }
    }

    drawRow(y,
            QString(),
            QStringLiteral("ИТОГО"),
            QString(),
            QString::number(totalQty),
            QString::number(outTotalRevenue, 'f', 2),
            totalFont,
            lightGrayBg,
            true);

    painter.end();

    logInfo("ACCOUNTING",
            "Сформирован PDF-отчёт за " + std::to_string(month) + "." + std::to_string(year)
                + ", позиций: " + std::to_string(rows.size())
                + ", выручка: " + QString::number(outTotalRevenue, 'f', 2).toStdString() + " BYN"
                + ", файл: " + pdfInfo.absoluteFilePath().toStdString());

    return static_cast<int>(rows.size());
}
