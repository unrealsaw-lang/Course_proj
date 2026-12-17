#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include <QImage>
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
    static constexpr int kDefaultDpi = 300;

    EbookImporter() = default;
    explicit EbookImporter(std::string language, int dpi = kDefaultDpi);

    void setLanguage(std::string language);
    void setDpi(int dpi) noexcept;

    std::vector<std::string> parsePdfPages(const std::string &filePath);
    std::string extractTextFromPdf(const std::string &filePath);

    std::string runTesseractOnImage(const QImage &image) const;
    std::string recognizeImageFile(const std::string &imagePath) const;
    std::vector<std::string> recognizeImageFiles(const std::vector<std::string> &imagePaths) const;

    static std::vector<std::string> splitIntoPagesByMarkers(std::string_view text);
    static bool hasMeaningfulText(std::string_view text) noexcept;
    static int estimatePagesFromCharCount(std::size_t charCount) noexcept;
    static double estimateAuthorSheetsFromCharCount(std::size_t charCount) noexcept;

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

private:
    std::string m_language = "rus+eng";
    int m_dpi = kDefaultDpi;
};
