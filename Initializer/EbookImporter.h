#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

#include "Attachment.h"

class Author;
class Book;
class Item;
class Publisher;

struct EbookData {
    QString suggestedType = QStringLiteral("Книга");
    QString formatLabel;
    QString title;
    QString field = QStringLiteral("Общее");
    QString annotation;

    QStringList pages;
    QStringList chapters;
    QVector<bool> chapterReady;

    int pageCount = 1;
    int sheetCount = 1;
    int estimatedPages = 1;
    int countValue = 100;
    int readingMinutes = 2;
    double estimatedCostByn = 0.0;

    QVector<Attachment> preparedAttachments;
};

class EbookImporter {
public:
    EbookImporter() = default;

    EbookData importFromFile(const QString &filePath,
                             const QString &fallbackTitle = QString(),
                             int existingAttachmentsCount = 0,
                             double pricePerPageByn = 0.20,
                             const Publisher *publisher = nullptr) const;

    EbookData importFromImages(const QStringList &imagePaths,
                               const QString &fallbackTitle = QString(),
                               int existingAttachmentsCount = 0,
                               double pricePerPageByn = 0.20,
                               const Publisher *publisher = nullptr) const;

    void applyToBook(Book *book, const EbookData &data) const;
    void attachWork(Item *item, Author *author, Publisher &publisher, const EbookData *data = nullptr) const;
};
