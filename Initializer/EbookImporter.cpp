#include "EbookImporter.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <format>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QRegularExpression>
#include <QString>
#include <QStringConverter>
#include <QXmlStreamReader>

#include <quazip/quazip.h>
#include <quazip/quazipfile.h>

#include <poppler-qt6.h>

#include <tesseract/baseapi.h>

#include "AttachmentService.h"
#include "Author.h"
#include "Book.h"
#include "InvalidDataException.h"
#include "Item.h"
#include "NotFoundException.h"
#include "Publisher.h"

namespace {

    constexpr int kMinMeaningfulChars = 25;
    constexpr double kCharsPerSheet = 40000.0;
    constexpr double kCharsPerPage = 1800.0;
    constexpr double kCharsPerWord = 6.0;
    constexpr double kWordsPerMinute = 200.0;
    constexpr int kMinPages = 1;
    constexpr int kMaxPages = 99999;
    constexpr int kMaxTitleLen = 80;
    constexpr int kMaxAnnotationLen = 240;

    struct ParsedDocument {
        QString format;
        QString title;
        QString annotation;
        QStringList chapters;
        QStringList pages;
    };

    std::string normalizeNewlines(std::string_view input) {
        QString s = QString::fromUtf8(input.data(), static_cast<int>(input.size()));
        s.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        s.replace(QChar('\r'), QChar('\n'));
        return s.toStdString();
    }

    QString normalizeZipPath(QString path) {
        path = QDir::cleanPath(path.replace(QChar('\\'), QChar('/')));
        while (path.startsWith(QStringLiteral("./"))) {
            path.remove(0, 2);
        }
        return path;
    }

    bool readZipEntry(const QString &archivePath, const QString &entryName, QByteArray &out) {
        QuaZip zip(archivePath);
        if (!zip.open(QuaZip::mdUnzip)) { return false; }
        const QString target = normalizeZipPath(entryName);
        if (!zip.setCurrentFile(target, QuaZip::csInsensitive)) {
            for (const QString &name : zip.getFileNameList()) {
                if (normalizeZipPath(name).compare(target, Qt::CaseInsensitive) == 0) {
                    zip.setCurrentFile(name);
                    break;
                }
            }
        }
        QuaZipFile file(&zip);
        if (!file.open(QIODevice::ReadOnly)) {
            zip.close();
            return false;
        }
        out = file.readAll();
        file.close();
        zip.close();
        return true;
    }

    QStringList listZipEntries(const QString &archivePath) {
        QuaZip zip(archivePath);
        if (!zip.open(QuaZip::mdUnzip)) { return {}; }
        QStringList names = zip.getFileNameList();
        zip.close();
        return names;
    }

    std::vector<std::string> extractPdfPages(const QString &filePath) {
        std::unique_ptr<Poppler::Document> doc = Poppler::Document::load(filePath);
        if (!doc || doc->isLocked()) { throw InvalidDataException("не удалось открыть PDF"); }
        std::vector<std::string> pages;
        pages.reserve(static_cast<std::size_t>(doc->numPages()));
        for (int i = 0; i < doc->numPages(); ++i) {
            auto page = doc->page(i);
            pages.push_back(page ? normalizeNewlines(page->text(QRectF()).toStdString()) : std::string());
        }
        return pages;
    }

    std::string ocrImage(const QImage &image, std::string_view language, int dpi) {
        if (image.isNull()) { throw InvalidDataException("пустое изображение для OCR"); }
        const QImage rgb = image.convertToFormat(QImage::Format_RGB888);
        tesseract::TessBaseAPI api;
        const std::string lang(language.empty() ? std::string_view("rus+eng") : language);
        if (api.Init(nullptr, lang.c_str()) != 0) { throw InvalidDataException("не удалось инициализировать Tesseract"); }
        api.SetImage(rgb.bits(), rgb.width(), rgb.height(), 3, static_cast<int>(rgb.bytesPerLine()));
        if (dpi > 0) { api.SetSourceResolution(dpi); }
        char *raw = api.GetUTF8Text();
        const std::string text = raw ? normalizeNewlines(raw) : std::string();
        std::free(raw);
        api.End();
        return text;
    }

    QString decodeText(const QByteArray &raw) {
        if (const auto enc = QStringConverter::encodingForData(raw); enc.has_value()) {
            QStringDecoder decoder(*enc);
            const QString out = decoder.decode(raw);
            if (!decoder.hasError()) { return out; }
        }
        const QString utf8 = QString::fromUtf8(raw);
        return utf8.contains(QChar::ReplacementCharacter) ? QString::fromLocal8Bit(raw) : utf8;
    }

    QString stripHtml(const QByteArray &html) {
        QString text = QString::fromUtf8(html);
        text.remove(QRegularExpression(QStringLiteral("<(script|style)[^>]*>.*?</\\1>"), QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption));
        text.replace(QRegularExpression(QStringLiteral("<[^>]+>")), QStringLiteral(" "));
        text.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
        text.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
        text.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
        text.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
        text.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
        text.replace(QRegularExpression(QStringLiteral("[ \\t\\r\\n]+")), QStringLiteral(" "));
        return text.trimmed();
    }

    QString extractRtfText(const QByteArray &raw) {
        const QString src = QString::fromLatin1(raw);
        QString out;
        int depth = 0;
        for (int i = 0; i < src.size(); ++i) {
            const QChar ch = src.at(i);
            if (ch == QChar('{')) {
                ++depth;
                continue;
            }
            if (ch == QChar('}')) {
                depth = std::max(0, depth - 1);
                continue;
            }
            if (ch == QChar('\\')) {
                if (i + 1 < src.size() && (src.at(i + 1) == QChar('\\') || src.at(i + 1) == QChar('{') || src.at(i + 1) == QChar('}'))) {
                    if (depth <= 1) { out += src.at(i + 1); }
                    ++i;
                    continue;
                }
                while (i + 1 < src.size() && src.at(i + 1).isLetter()) { ++i; }
                if (i + 1 < src.size() && src.at(i + 1) == QChar(' ')) { ++i; }
                continue;
            }
            if (depth <= 1 && ch != QChar('\r') && ch != QChar('\n')) { out += ch; }
        }
        return out.trimmed();
    }

    QString extractDocxText(const QString &path) {
        QByteArray xml;
        if (!readZipEntry(path, QStringLiteral("word/document.xml"), xml)) { throw InvalidDataException("не удалось прочитать DOCX"); }
        QXmlStreamReader reader(xml);
        QStringList paragraphs;
        QString current;
        while (!reader.atEnd()) {
            const auto tok = reader.readNext();
            if (tok == QXmlStreamReader::StartElement && reader.name() == QLatin1StringView("t")) {
                current += reader.readElementText(QXmlStreamReader::SkipChildElements);
            }
            else if (tok == QXmlStreamReader::EndElement && reader.name() == QLatin1StringView("p")) {
                if (!current.trimmed().isEmpty()) { paragraphs.append(current.trimmed()); }
                current.clear();
            }
        }
        return paragraphs.join(QStringLiteral("\n\n"));
    }

    ParsedDocument parseEpub(const QString &path) {
        QByteArray container;
        QString opfPath = QStringLiteral("content.opf");
        if (readZipEntry(path, QStringLiteral("META-INF/container.xml"), container)) {
            QXmlStreamReader r(container);
            while (!r.atEnd()) {
                if (r.readNext() == QXmlStreamReader::StartElement && r.name() == QLatin1StringView("rootfile")) {
                    const QString full = r.attributes().value(QStringLiteral("full-path")).toString();
                    if (!full.isEmpty()) {
                        opfPath = normalizeZipPath(full);
                        break;
                    }
                }
            }
        }

        QByteArray opf;
        ParsedDocument doc;
        doc.format = QStringLiteral("EPUB");
        QStringList htmlPaths;
        if (readZipEntry(path, opfPath, opf)) {
            const QString dir = opfPath.contains(QChar('/')) ? opfPath.left(opfPath.lastIndexOf(QChar('/')) + 1) : QString();
            QHash<QString, QString> hrefById;
            QStringList spine;
            QXmlStreamReader r(opf);
            while (!r.atEnd()) {
                if (r.readNext() != QXmlStreamReader::StartElement) { continue; }
                const QString name = r.name().toString().toLower();
                if (name == QLatin1String("title") && doc.title.isEmpty()) {
                    doc.title = r.readElementText(QXmlStreamReader::SkipChildElements).trimmed();
                }
                else if (name == QLatin1String("description") && doc.annotation.isEmpty()) {
                    doc.annotation = r.readElementText(QXmlStreamReader::SkipChildElements).trimmed();
                }
                else if (name == QLatin1String("item")) {
                    hrefById.insert(r.attributes().value(QStringLiteral("id")).toString(),
                                    normalizeZipPath(dir + r.attributes().value(QStringLiteral("href")).toString()));
                }
                else if (name == QLatin1String("itemref")) {
                    spine.append(r.attributes().value(QStringLiteral("idref")).toString());
                }
            }
            for (const QString &id : spine) {
                const QString href = hrefById.value(id);
                if (!href.isEmpty() && !htmlPaths.contains(href)) { htmlPaths.append(href); }
            }
        }

        if (htmlPaths.isEmpty()) {
            for (const QString &entry : listZipEntries(path)) {
                const QString low = entry.toLower();
                if (low.endsWith(QStringLiteral(".xhtml")) || low.endsWith(QStringLiteral(".html"))) { htmlPaths.append(normalizeZipPath(entry)); }
            }
        }

        for (const QString &entry : htmlPaths) {
            QByteArray html;
            if (!readZipEntry(path, entry, html)) { continue; }
            const QString text = stripHtml(html);
            if (!text.isEmpty()) {
                doc.pages.append(text);
                doc.chapters.append(text.split(QChar('\n'), Qt::SkipEmptyParts).value(0).trimmed().left(kMaxTitleLen));
            }
        }
        if (doc.pages.isEmpty()) { throw InvalidDataException("не удалось извлечь текст из EPUB"); }
        return doc;
    }

    ParsedDocument parseFileByFormat(const QString &absPath) {
        const QString ext = QFileInfo(absPath).suffix().toLower();
        ParsedDocument doc;

        if (ext == QLatin1String("pdf")) {
            doc.format = QStringLiteral("PDF");
            for (const std::string &p : extractPdfPages(absPath)) {
                doc.pages.append(QString::fromStdString(p));
            }
            return doc;
        }
        if (ext == QLatin1String("epub")) {  return parseEpub(absPath); }
        if (ext == QLatin1String("docx")) {
            doc.format = QStringLiteral("DOCX");
            for (const std::string &p : EbookImporter::splitIntoPagesByMarkers(extractDocxText(absPath).toStdString())) {
                doc.pages.append(QString::fromStdString(p));
            }
            return doc;
        }

        QFile f(absPath);
        if (!f.open(QIODevice::ReadOnly)) { throw InvalidDataException("не удалось открыть файл"); }
        const QByteArray raw = f.readAll();
        f.close();

        const QString text = (ext == QLatin1String("rtf")) ? extractRtfText(raw) : decodeText(raw);
        doc.format = ext.isEmpty() ? QStringLiteral("TXT") : ext.toUpper();
        for (const std::string &p : EbookImporter::splitIntoPagesByMarkers(text.toStdString())) {
            doc.pages.append(QString::fromStdString(p));
        }
        if (doc.pages.isEmpty()) { doc.pages.append(text); }
        return doc;
    }

    EbookData buildEbookData(const ParsedDocument &doc, const QString &sourcePath, const QString &fallbackTitle, int existingAttachments, double pricePerPage) {
        EbookData data;
        data.formatLabel = doc.format;
        data.chapters = doc.chapters;

        QString combined;
        for (QString p : doc.pages) {
            p.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
            if (!p.trimmed().isEmpty()) {
                data.pages.append(p);
                if (!combined.isEmpty()) { combined += QStringLiteral("\n\n"); }
                combined += p;
            }
        }
        if (data.pages.isEmpty()) { data.pages.append(QString()); }

        const QString baseName = QFileInfo(sourcePath).completeBaseName();
        const QString firstLine = combined.split(QChar('\n'), Qt::SkipEmptyParts).value(0).trimmed();
        if (!fallbackTitle.trimmed().isEmpty()) {
            data.title = fallbackTitle.trimmed();
        }
        else if (!doc.title.trimmed().isEmpty()) {
            data.title = doc.title.trimmed().left(kMaxTitleLen);
        }
        else if (!firstLine.isEmpty()) {
            data.title = firstLine.left(kMaxTitleLen);
        }
        else {
            data.title = baseName.isEmpty() ? QStringLiteral("Без названия") : baseName.left(kMaxTitleLen);
        }

        data.annotation = !doc.annotation.trimmed().isEmpty() ? doc.annotation.trimmed().left(kMaxAnnotationLen) : combined.trimmed().left(kMaxAnnotationLen);

        const auto chars = static_cast<std::size_t>(combined.toUtf8().size());
        data.estimatedPages = EbookImporter::estimatePagesFromCharCount(chars);
        data.pageCount = (doc.pages.size() > 1) ? std::clamp(static_cast<int>(doc.pages.size()), kMinPages, kMaxPages) : data.estimatedPages;
        data.countValue = data.pageCount;
        data.sheetCount = std::max(1, static_cast<int>(std::ceil(EbookImporter::estimateAuthorSheetsFromCharCount(chars))));
        data.readingMinutes = std::max(1, static_cast<int>(std::llround((chars / kCharsPerWord) / kWordsPerMinute)));

        const double rate = (pricePerPage > 0.0) ? pricePerPage : 0.20;
        data.estimatedCostByn = std::round(static_cast<double>(data.pageCount) * rate * 100.0) / 100.0;

        if (!sourcePath.isEmpty()) {
            try {
                AttachmentManager::validateFile(sourcePath, existingAttachments);
                data.preparedAttachments.append(AttachmentManager::copyToStorage(sourcePath));
            } catch (const PublishingSystemException &) {
            }
        }
        return data;
    }

}

EbookImporter::EbookImporter(std::string language, int dpi)
    : m_language(std::move(language))
    , m_dpi(dpi > 0 ? dpi : kDefaultDpi) {}

void EbookImporter::setLanguage(std::string language) {
    if (!language.empty()) { m_language = std::move(language); }
}

void EbookImporter::setDpi(int dpi) noexcept {
    if (dpi > 0) { m_dpi = dpi; }
}

std::vector<std::string> EbookImporter::parsePdfPages(const std::string &filePath) {
    const QFileInfo info(QString::fromStdString(filePath));
    if (filePath.empty()) { throw InvalidDataException("путь к PDF пуст"); }
    if (!info.exists() || !info.isFile()) { throw NotFoundException(std::format("PDF не найден: {}", filePath)); }
    return extractPdfPages(info.absoluteFilePath());
}

std::string EbookImporter::extractTextFromPdf(const std::string &filePath) {
    std::string out;
    for (const auto &page : parsePdfPages(filePath)) {
        if (!page.empty()) {
            if (!out.empty()) { out += "\n\n"; }
            out += page;
        }
    }
    return out;
}

std::string EbookImporter::runTesseractOnImage(const QImage &image) const {
    return ocrImage(image, m_language, m_dpi);
}

std::string EbookImporter::recognizeImageFile(const std::string &imagePath) const {
    const QFileInfo info(QString::fromStdString(imagePath));
    if (imagePath.empty()) { throw InvalidDataException("путь к изображению пуст"); }
    if (!info.exists() || !info.isFile()) { throw NotFoundException(std::format("изображение не найдено: {}", imagePath)); }
    QImage img(info.absoluteFilePath());
    if (img.isNull()) { throw InvalidDataException(std::format("не удалось загрузить изображение: {}", imagePath)); }
    return runTesseractOnImage(img);
}

std::vector<std::string> EbookImporter::recognizeImageFiles(const std::vector<std::string> &imagePaths) const {
    std::vector<std::string> out;
    out.reserve(imagePaths.size());
    for (const auto &path : imagePaths) {
        out.push_back(recognizeImageFile(path));
    }
    return out;
}

std::vector<std::string> EbookImporter::splitIntoPagesByMarkers(std::string_view text) {
    const std::string norm = normalizeNewlines(text);
    if (norm.empty()) { return {}; }
    constexpr std::string_view kMarker = "\n---PAGE BREAK---\n";
    std::vector<std::string> pages;
    std::size_t pos = 0;
    while (pos < norm.size()) {
        const std::size_t ff = norm.find('\f', pos);
        const std::size_t br = norm.find(kMarker, pos);
        const std::size_t next = std::min(ff, br);
        if (next == std::string::npos) {
            pages.push_back(norm.substr(pos));
            break;
        }
        pages.push_back(norm.substr(pos, next - pos));
        pos = (next == ff) ? (ff + 1) : (br + kMarker.size());
    }
    return pages;
}

bool EbookImporter::hasMeaningfulText(std::string_view text) noexcept {
    std::size_t count = 0;
    for (unsigned char ch : text) {
        if (ch > ' ' && ++count >= kMinMeaningfulChars) { return true; }
    }
    return false;
}

int EbookImporter::estimatePagesFromCharCount(std::size_t charCount) noexcept {
    if (charCount == 0) { return kMinPages; }
    return std::clamp(static_cast<int>(std::ceil(static_cast<double>(charCount) / kCharsPerPage)), kMinPages, kMaxPages);
}

double EbookImporter::estimateAuthorSheetsFromCharCount(std::size_t charCount) noexcept {
    return (charCount == 0) ? 0.0 : (static_cast<double>(charCount) / kCharsPerSheet);
}

EbookData EbookImporter::importFromFile(const QString &filePath, const QString &fallbackTitle, int existingAttachmentsCount, double pricePerPageByn, const Publisher *publisher) const {
    (void)publisher;
    if (filePath.trimmed().isEmpty()) { throw InvalidDataException("путь к файлу пуст"); }
    const QFileInfo info(filePath);
    if (!info.exists() || !info.isFile()) { throw NotFoundException(std::format("файл не найден: {}", filePath.toStdString())); }
    const ParsedDocument doc = parseFileByFormat(info.absoluteFilePath());
    return buildEbookData(doc, info.absoluteFilePath(), fallbackTitle, existingAttachmentsCount, pricePerPageByn);
}

EbookData EbookImporter::importFromImages(const QStringList &imagePaths, const QString &fallbackTitle, int existingAttachmentsCount, double pricePerPageByn, const Publisher *publisher) const {
    (void)publisher;
    if (imagePaths.isEmpty()) { throw InvalidDataException("список изображений для OCR пуст"); }
    ParsedDocument doc;
    doc.format = QStringLiteral("OCR");
    for (const QString &path : imagePaths) {
        doc.pages.append(QString::fromStdString(recognizeImageFile(path.toStdString())));
    }
    const QString firstPath = QFileInfo(imagePaths.first()).absoluteFilePath();
    return buildEbookData(doc, firstPath, fallbackTitle, existingAttachmentsCount, pricePerPageByn);
}

void EbookImporter::applyToBook(Book *book, const EbookData &data) const {
    if (book == nullptr) { return; }
    if (!data.title.trimmed().isEmpty()) { book->setTitle(data.title.trimmed().toStdString()); }
    if (!data.field.trimmed().isEmpty()) { book->setGenre(data.field.trimmed().toStdString()); }
    if (data.pageCount > 0) { book->setPages(data.pageCount); }
    if (data.estimatedCostByn > 0.0) { book->setCustomPrice(data.estimatedCostByn); }
}

void EbookImporter::attachWork(Item *item, Author *author, Publisher &publisher, const EbookData *data) const {
    if (item == nullptr) { return; }
    if (author != nullptr) { author->addWork(item); }
    if (data == nullptr) { return; }
    for (const Attachment &att : data->preparedAttachments) {
        publisher.attachItemFile(
            AttachmentRequest{item->getId(), att.originalName.toStdString(), att.storedPath.toStdString(), att.sizeBytes});
    }
}
