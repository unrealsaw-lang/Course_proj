#include "Initializer/EbookImporter.h"

#include <algorithm>
#include <memory>

#include <QCoreApplication>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextDocument>
#include <QXmlStreamReader>

#if defined(HAVE_QUAZIP)
#include <quazip/quazip.h>
#include <quazip/quazipfile.h>
#endif

#if defined(HAVE_POPPLER_QT6)
#include <poppler-qt6.h>
#elif defined(HAVE_POPPLER_CPP)
#include <poppler/cpp/poppler-document.h>
#include <poppler/cpp/poppler-page.h>
#endif

#if defined(HAVE_TESSERACT)
#include <tesseract/baseapi.h>
#endif

#include "Article.h"
#include "Author.h"
#include "Book.h"
#include "Item.h"
#include "PublishingSystemException.h"
#include "Publisher.h"

namespace {

constexpr int kSecondsPerPage = 90;
constexpr int kAnnotationPagesLimit = 3;
constexpr qint64 kSafeChunkBytes = 9LL * 1024 * 1024 + 512LL * 1024;

QString normalizeLineBreaks(QString text) {
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QChar('\r'), QChar('\n'));
    return text;
}

QString cleanPageText(QString raw) {
    raw = normalizeLineBreaks(raw);
    QStringList outLines;
    const QStringList lines = raw.split(QChar('\n'));
    for (const QString &line : lines) {
        QString cleaned = line;
        cleaned.replace(QRegularExpression(QStringLiteral("[ \\t\\x0B\\f]+")), QStringLiteral(" "));
        cleaned = cleaned.trimmed();
        if (!cleaned.isEmpty()) {
            outLines << cleaned;
        }
    }
    return outLines.join(QStringLiteral("\n"));
}

bool isPlaceholderPageText(const QString &text) {
    const QString t = text.trimmed();
    if (t.isEmpty()) {
        return true;
    }
    if (t.contains(QString::fromUtf8(u8"без текстового слоя"), Qt::CaseInsensitive)
        || t.contains(QString::fromUtf8(u8"текст на фото не распознан"), Qt::CaseInsensitive)
        || t.contains(QString::fromUtf8(u8"не содержит текста"), Qt::CaseInsensitive)
        || t.contains(QString::fromUtf8(u8"не содержит страниц"), Qt::CaseInsensitive)) {
        return true;
    }
    return false;
}

QStringList splitIntoPagesByMarkers(const QString &text, int fallbackCharsPerPage = 2200) {
    QString normalized = normalizeLineBreaks(text);
    normalized.replace(QChar('\f'), QStringLiteral("\n<<<PAGE_BREAK>>>\n"));

    const QStringList rawPages = normalized.split(QStringLiteral("<<<PAGE_BREAK>>>"));
    QStringList result;

    for (const QString &part : rawPages) {
        const QString cleanedPart = cleanPageText(part);
        if (cleanedPart.isEmpty()) {
            continue;
        }
        if (cleanedPart.size() <= fallbackCharsPerPage) {
            result << cleanedPart;
            continue;
        }

        int pos = 0;
        while (pos < cleanedPart.size()) {
            int end = std::min(pos + fallbackCharsPerPage, static_cast<int>(cleanedPart.size()));
            if (end < cleanedPart.size()) {
                const int lastNewline = cleanedPart.lastIndexOf(QChar('\n'), end);
                if (lastNewline > pos + fallbackCharsPerPage / 2) {
                    end = lastNewline;
                } else {
                    const int lastSpace = cleanedPart.lastIndexOf(QChar(' '), end);
                    if (lastSpace > pos + fallbackCharsPerPage / 2) {
                        end = lastSpace;
                    }
                }
            }
            const QString slice = cleanedPart.mid(pos, end - pos).trimmed();
            if (!slice.isEmpty()) {
                result << slice;
            }
            pos = end;
            while (pos < cleanedPart.size()
                   && (cleanedPart[pos] == QChar('\n') || cleanedPart[pos] == QChar(' '))) {
                ++pos;
            }
        }
    }

    if (result.isEmpty()) {
        const QString fallback = cleanPageText(text);
        result << (fallback.isEmpty() ? QString::fromUtf8(u8"Текст не извлечён.") : fallback);
    }
    return result;
}

QString fileTitleFallback(const QString &filePath, const QString &fallbackTitle) {
    const QString baseName = QFileInfo(filePath)
    .completeBaseName()
        .replace(QRegularExpression(QStringLiteral("[_-]+")), QStringLiteral(" "))
        .trimmed();
    if (!baseName.isEmpty() && !isPlaceholderPageText(baseName)) {
        return baseName;
    }
    if (!fallbackTitle.trimmed().isEmpty() && !isPlaceholderPageText(fallbackTitle)) {
        return fallbackTitle.trimmed();
    }
    return QString::fromUtf8(u8"Без названия");
}

QString extractSmartTitle(const QStringList &pages, const QString &filePath, const QString &fallbackTitle) {
    QStringList usablePages;
    for (int i = 0; i < std::min(5, static_cast<int>(pages.size())); ++i) {
        if (!isPlaceholderPageText(pages[i])) {
            usablePages << pages[i];
        }
        if (usablePages.size() >= 3) {
            break;
        }
    }

    if (usablePages.isEmpty()) {
        return fileTitleFallback(filePath, fallbackTitle);
    }

    const QString topText = usablePages.join(QStringLiteral("\n"));

    const QRegularExpression quotedRe(QString::fromUtf8(u8"(?:«([^»]{2,110})»|\"([^\"]{2,110})\")"));
    QRegularExpressionMatchIterator it = quotedRe.globalMatch(topText);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        const QString candidate = (m.captured(1).isEmpty() ? m.captured(2) : m.captured(1)).trimmed();
        if (!candidate.isEmpty() && !isPlaceholderPageText(candidate)) {
            return candidate;
        }
    }

    const QRegularExpression skipRe(
        QString::fromUtf8(u8"^(глава|chapter|содержание|оглавление|удк|isbn|автор|издательство|страница)\\b"),
        QRegularExpression::CaseInsensitiveOption
        );
    const QStringList lines = topText.split(QChar('\n'));
    for (const QString &rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.size() < 2 || line.size() > 110) {
            continue;
        }
        if (isPlaceholderPageText(line) || skipRe.match(line).hasMatch()) {
            continue;
        }
        return line;
    }

    return fileTitleFallback(filePath, fallbackTitle);
}

QString buildAnnotationFromFirstPages(const QStringList &pages, int maxPages = kAnnotationPagesLimit) {
    const int limit = std::min(maxPages, static_cast<int>(pages.size()));
    QStringList blocks;
    for (int i = 0; i < limit; ++i) {
        const QString p = pages[i].trimmed();
        if (!p.isEmpty()) {
            blocks << QString::fromUtf8(u8"Страница %1:\n%2").arg(i + 1).arg(p);
        }
    }
    return blocks.join(QStringLiteral("\n\n"));
}

QStringList extractChapters(const QStringList &pages) {
    QStringList chapters;
    const QRegularExpression chapRe(
        QString::fromUtf8(u8"^(глава\\s+\\d+[^\\n]*|chapter\\s+\\d+[^\\n]*|часть\\s+\\d+[^\\n]*)"),
        QRegularExpression::CaseInsensitiveOption
        );
    for (const QString &page : pages) {
        for (const QString &line : page.split(QChar('\n'))) {
            const QString t = line.trimmed();
            if (chapRe.match(t).hasMatch()) {
                chapters << t.left(100);
            }
        }
    }
    if (chapters.isEmpty()) {
        chapters << QString::fromUtf8(u8"Основной текст");
    }
    return chapters;
}

#if defined(HAVE_QUAZIP)
QByteArray readZipEntryBytes(QuaZip &zip, const QString &entryName) {
    if (!zip.setCurrentFile(entryName)) {
        return {};
    }
    QuaZipFile file(&zip);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    const QByteArray data = file.readAll();
    file.close();
    return data;
}
#endif

QStringList parseDocxPages(const QString &filePath) {
#if !defined(HAVE_QUAZIP)
    throw PublishingSystemException("Поддержка DOCX требует включённого QuaZip (HAVE_QUAZIP).");
#else
    QuaZip zip(filePath);
    if (!zip.open(QuaZip::mdUnzip)) {
        throw PublishingSystemException("Не удалось открыть DOCX как ZIP-архив: " + filePath.toStdString());
    }

    const QByteArray xmlBytes = readZipEntryBytes(zip, QStringLiteral("word/document.xml"));
    zip.close();
    if (xmlBytes.isEmpty()) {
        throw PublishingSystemException("В DOCX отсутствует word/document.xml.");
    }

    QXmlStreamReader reader(xmlBytes);
    QString currentPage;
    QString currentPara;
    QStringList pages;

    const auto flushPara = [&]() {
        const QString p = currentPara.trimmed();
        if (!p.isEmpty()) {
            if (!currentPage.isEmpty()) {
                currentPage += QChar('\n');
            }
            currentPage += p;
        }
        currentPara.clear();
    };

    const auto flushPage = [&]() {
        flushPara();
        const QString pg = cleanPageText(currentPage);
        if (!pg.isEmpty()) {
            pages << pg;
        }
        currentPage.clear();
    };

    while (!reader.atEnd()) {
        const QXmlStreamReader::TokenType tok = reader.readNext();
        if (tok == QXmlStreamReader::Characters && !reader.isWhitespace()) {
            currentPara += reader.text().toString();
        } else if (tok == QXmlStreamReader::StartElement) {
            const QString name = reader.name().toString();
            if (name == QStringLiteral("tab")) {
                currentPara += QChar('\t');
            } else if (name == QStringLiteral("br")) {
                if (reader.attributes().value(QStringLiteral("type")).toString() == QStringLiteral("page")) {
                    flushPage();
                } else {
                    currentPara += QChar('\n');
                }
            } else if (name == QStringLiteral("lastRenderedPageBreak")) {
                flushPage();
            }
        } else if (tok == QXmlStreamReader::EndElement && reader.name() == QStringLiteral("p")) {
            flushPara();
        }
    }

    flushPage();
    if (reader.hasError()) {
        throw PublishingSystemException("Ошибка XML при разборе DOCX: " + reader.errorString().toStdString());
    }
    if (pages.isEmpty()) {
        pages << QString::fromUtf8(u8"DOCX не содержит текста.");
    }
    return pages;
#endif
}

QString htmlToPlain(const QString &html) {
    QTextDocument doc;
    doc.setHtml(html);
    return doc.toPlainText();
}

QStringList parseEpubPages(const QString &filePath) {
#if !defined(HAVE_QUAZIP)
    throw PublishingSystemException("Поддержка EPUB требует включённого QuaZip (HAVE_QUAZIP).");
#else
    QuaZip zip(filePath);
    if (!zip.open(QuaZip::mdUnzip)) {
        throw PublishingSystemException("Не удалось открыть EPUB как ZIP-архив: " + filePath.toStdString());
    }

    QString opfPath;
    const QByteArray containerBytes = readZipEntryBytes(zip, QStringLiteral("META-INF/container.xml"));
    if (!containerBytes.isEmpty()) {
        QXmlStreamReader r(containerBytes);
        while (!r.atEnd()) {
            if (r.readNext() == QXmlStreamReader::StartElement && r.name() == QStringLiteral("rootfile")) {
                opfPath = r.attributes().value(QStringLiteral("full-path")).toString();
                break;
            }
        }
    }

    QStringList docEntries;
    if (!opfPath.isEmpty()) {
        const QByteArray opfBytes = readZipEntryBytes(zip, opfPath);
        if (!opfBytes.isEmpty()) {
            const QString opfDir = QFileInfo(opfPath).path();
            QHash<QString, QString> manifest;
            QStringList spine;

            QXmlStreamReader r(opfBytes);
            while (!r.atEnd()) {
                if (r.readNext() == QXmlStreamReader::StartElement) {
                    if (r.name() == QStringLiteral("item")) {
                        const QString id = r.attributes().value(QStringLiteral("id")).toString();
                        const QString href = r.attributes().value(QStringLiteral("href")).toString();
                        if (!id.isEmpty() && !href.isEmpty()) {
                            const QString rel = (opfDir == QStringLiteral(".")) ? href : (opfDir + QChar('/') + href);
                            manifest.insert(id, QDir::cleanPath(rel));
                        }
                    } else if (r.name() == QStringLiteral("itemref")) {
                        const QString idref = r.attributes().value(QStringLiteral("idref")).toString();
                        if (!idref.isEmpty()) {
                            spine << idref;
                        }
                    }
                }
            }

            for (const QString &id : spine) {
                if (manifest.contains(id)) {
                    docEntries << manifest.value(id);
                }
            }
        }
    }

    if (docEntries.isEmpty()) {
        for (const QString &entry : zip.getFileNameList()) {
            const QString lower = entry.toLower();
            if (lower.endsWith(QStringLiteral(".xhtml"))
                || lower.endsWith(QStringLiteral(".html"))
                || lower.endsWith(QStringLiteral(".htm"))) {
                docEntries << entry;
            }
        }
    }

    QStringList pages;
    for (const QString &entry : docEntries) {
        const QByteArray raw = readZipEntryBytes(zip, entry);
        if (raw.isEmpty()) {
            continue;
        }
        const QString plain = htmlToPlain(QString::fromUtf8(raw));
        for (const QString &sp : splitIntoPagesByMarkers(plain)) {
            pages << sp;
        }
    }
    zip.close();

    if (pages.isEmpty()) {
        pages << QString::fromUtf8(u8"EPUB не содержит текста.");
    }
    return pages;
#endif
}

QStringList parsePdfPages(const QString &filePath) {
#if defined(HAVE_POPPLER_QT6)
    std::unique_ptr<Poppler::Document> doc = Poppler::Document::load(filePath);
    if (!doc || doc->isLocked()) {
        throw PublishingSystemException("Не удалось открыть PDF через Poppler: " + filePath.toStdString());
    }
    QStringList pages;
    const int numPages = doc->numPages();
    for (int i = 0; i < numPages; ++i) {
        std::unique_ptr<Poppler::Page> page(doc->page(i));
        if (!page) {
            continue;
        }
        const QString txt = cleanPageText(page->text(QRectF()));
        pages << (txt.isEmpty() ? QString::fromUtf8(u8"[Страница %1 без текстового слоя]").arg(i + 1) : txt);
    }
    if (pages.isEmpty()) {
        pages << QString::fromUtf8(u8"PDF не содержит страниц.");
    }
    return pages;
#elif defined(HAVE_POPPLER_CPP)
    std::unique_ptr<poppler::document> doc(poppler::document::load_from_file(filePath.toStdString()));
    if (!doc || doc->is_locked()) {
        throw PublishingSystemException("Не удалось открыть PDF через poppler-cpp: " + filePath.toStdString());
    }
    QStringList pages;
    const int numPages = doc->pages();
    for (int i = 0; i < numPages; ++i) {
        std::unique_ptr<poppler::page> page(doc->create_page(i));
        if (!page) {
            continue;
        }
        const poppler::byte_array utf8 = page->text().to_utf8();
        const QString txt = cleanPageText(QString::fromUtf8(utf8.data(), static_cast<int>(utf8.size())));
        pages << (txt.isEmpty() ? QString::fromUtf8(u8"[Страница %1 без текстового слоя]").arg(i + 1) : txt);
    }
    if (pages.isEmpty()) {
        pages << QString::fromUtf8(u8"PDF не содержит страниц.");
    }
    return pages;
#else
    throw PublishingSystemException("Поддержка PDF требует подключённого Poppler (HAVE_POPPLER_QT6 / HAVE_POPPLER_CPP).");
#endif
}

QStringList parsePlainTextPages(const QString &filePath) {
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) {
        throw PublishingSystemException("Не удалось открыть текстовый файл.");
    }
    return splitIntoPagesByMarkers(QString::fromUtf8(f.readAll()));
}

QString runTesseractOnImage(const QString &imagePath) {
#if !defined(HAVE_TESSERACT)
    throw PublishingSystemException("Распознавание фото требует подключённого Tesseract (HAVE_TESSERACT).");
#else
    QImage img(imagePath);
    if (img.isNull()) {
        throw PublishingSystemException("Не удалось загрузить изображение: " + imagePath.toStdString());
    }

    QImage gray = img.convertToFormat(QImage::Format_Grayscale8);

    const QString tessDir = QStringLiteral(R"(D:\Tesseract\tessdata)");
    qputenv("TESSDATA_PREFIX", tessDir.toUtf8());
    const QByteArray tessDirUtf8 = tessDir.toUtf8();
    const char *dataPath = tessDirUtf8.constData();
    tesseract::TessBaseAPI api;
    if (api.Init(dataPath, "rus+eng") != 0 && api.Init(dataPath, "eng") != 0) {
        throw PublishingSystemException("Не удалось инициализировать Tesseract OCR");
    }
    api.SetPageSegMode(tesseract::PSM_AUTO);
    api.SetImage(
        gray.bits(),
        gray.width(),
        gray.height(),
        1,
        static_cast<int>(gray.bytesPerLine())
        );

    char *outText = api.GetUTF8Text();
    const QString recognized = cleanPageText(QString::fromUtf8(outText != nullptr ? outText : ""));
    delete[] outText;
    api.End();

    return recognized;
#endif
}

QString buildPdfFromPages(const QStringList &pages, const QString &title, const QString &targetPdfPath) {
    QDir().mkpath(QFileInfo(targetPdfPath).absolutePath());

    QPdfWriter writer(targetPdfPath);
    writer.setPageSize(QPageSize(QPageSize::A4));
    writer.setResolution(150);

    QTextDocument doc;
    QString html = QString::fromUtf8(
                       u8"<html><body style='font-family: Arial, sans-serif; font-size: 11pt; line-height: 1.45;'>"
                       u8"<h2>%1</h2>"
                       )
                       .arg(title.toHtmlEscaped());

    for (int i = 0; i < pages.size(); ++i) {
        if (i > 0) {
            html += QStringLiteral("<div style='page-break-before: always;'></div>");
        }
        html += QString::fromUtf8(u8"<h3>Страница %1</h3>").arg(i + 1);
        for (const QString &line : pages[i].split(QChar('\n'))) {
            html += QStringLiteral("<p>%1</p>").arg(line.toHtmlEscaped());
        }
    }
    html += QStringLiteral("</body></html>");

    doc.setHtml(html);
    doc.print(&writer);

    if (!QFile::exists(targetPdfPath)) {
        throw PublishingSystemException("Не удалось создать PDF-файл из оцифрованного текста.");
    }
    return targetPdfPath;
}

QVector<Attachment> prepareAttachmentsWithLimitSplit(const QString &sourcePath,
                                                     int pageCount,
                                                     int existingAttachmentsCount,
                                                     const Publisher *publisher) {
    const int maxAttach = (publisher != nullptr) ? Publisher::MAX_ATTACHMENTS : 5;
    const qint64 maxBytes = (publisher != nullptr) ? Publisher::MAX_ATTACHMENT_BYTES : (10LL * 1024 * 1024);

    const int availableSlots = maxAttach - existingAttachmentsCount;
    if (availableSlots <= 0) {
        throw PublishingSystemException("Достигнут лимит прикреплённых файлов (максимум 5).");
    }

    QFile srcFile(sourcePath);
    if (!srcFile.exists() || !srcFile.open(QIODevice::ReadOnly)) {
        throw PublishingSystemException("Не удалось открыть файл для прикрепления: " + sourcePath.toStdString());
    }

    const qint64 totalSize = srcFile.size();
    const qint64 safeChunkSize = std::min<qint64>(kSafeChunkBytes, maxBytes - 512LL * 1024);

    if (totalSize <= safeChunkSize) {
        QVector<Attachment> out;
        out.append(AttachmentManager::copyToStorage(sourcePath));
        return out;
    }

    const int neededParts = static_cast<int>((totalSize + safeChunkSize - 1) / safeChunkSize);
    if (neededParts > availableSlots) {
        throw PublishingSystemException(
            "Файл слишком большой (" + std::to_string(totalSize) +
            " байт): нужно частей " + std::to_string(neededParts) +
            ", доступно слотов вложений: " + std::to_string(availableSlots) + "."
            );
    }

    const int safePages = std::max(1, pageCount);
    const qint64 avgBytesPerPage = std::max<qint64>(1, totalSize / safePages);

    QTemporaryDir tmpDir;
    if (!tmpDir.isValid()) {
        throw PublishingSystemException("Не удалось создать временную папку для разбиения файла.");
    }

    const QByteArray allBytes = srcFile.readAll();
    const QFileInfo fi(sourcePath);
    const QString baseName = fi.completeBaseName();
    const QString ext = fi.suffix().isEmpty() ? QString() : (QChar('.') + fi.suffix());

    QVector<Attachment> out;
    qint64 offset = 0;
    int partIndex = 1;

    while (offset < allBytes.size()) {
        const int remainingParts = neededParts - partIndex + 1;
        qint64 chunkLen = safeChunkSize;

        if (safePages >= neededParts) {
            const qint64 pagesInChunk = std::max<qint64>(1, safePages / neededParts);
            const qint64 byPages = pagesInChunk * avgBytesPerPage;
            if (byPages > 0 && byPages < chunkLen) {
                chunkLen = byPages;
            }
        }

        if (remainingParts == 1) {
            chunkLen = allBytes.size() - offset;
        } else {
            chunkLen = std::min<qint64>(chunkLen, allBytes.size() - offset);
        }

        const QString partName = QStringLiteral("%1_part%2_of_%3%4")
                                     .arg(baseName)
                                     .arg(partIndex)
                                     .arg(neededParts)
                                     .arg(ext);
        const QString partPath = tmpDir.path() + QChar('/') + partName;

        QFile partFile(partPath);
        if (!partFile.open(QIODevice::WriteOnly)) {
            throw PublishingSystemException("Не удалось записать часть файла при разбиении.");
        }
        partFile.write(allBytes.mid(static_cast<int>(offset), static_cast<int>(chunkLen)));
        partFile.close();

        Attachment stored = AttachmentManager::copyToStorage(partPath);
        stored.originalName = partName;
        out.append(stored);

        offset += chunkLen;
        ++partIndex;
    }

    return out;
}

EbookData finalizeParsedData(const QString &sourcePath,
                             const QString &formatLabel,
                             const QStringList &pages,
                             const QString &fallbackTitle,
                             int existingAttachmentsCount,
                             double pricePerPageByn,
                             const Publisher *publisher) {
    EbookData data;
    data.formatLabel = formatLabel;
    data.pages = pages;
    data.pageCount = std::max(1, static_cast<int>(pages.size()));
    data.estimatedPages = data.pageCount;
    data.countValue = data.pageCount;

    data.sheetCount = std::max(1, (data.pageCount + 1) / 2);

    const long long totalSeconds = static_cast<long long>(data.pageCount) * kSecondsPerPage;
    data.readingMinutes = static_cast<int>((totalSeconds + 59LL) / 60LL);

    const double ratePerPage = (pricePerPageByn > 0.0) ? pricePerPageByn : 0.20;
    const bool isBook = (data.pageCount >= 20);
    const double bindingCost = isBook ? 6.0 : 1.5;
    const double rawCost = bindingCost + static_cast<double>(data.pageCount) * ratePerPage;
    data.estimatedCostByn = std::round(rawCost * 100.0) / 100.0;

    data.title = extractSmartTitle(pages, sourcePath, fallbackTitle);
    data.annotation = buildAnnotationFromFirstPages(pages, kAnnotationPagesLimit);

    data.chapters = extractChapters(pages);
    data.chapterReady = QVector<bool>(data.chapters.size(), false);
    if (!data.chapterReady.isEmpty()) {
        data.chapterReady[0] = true;
    }

    data.suggestedType = (data.pageCount >= 20)
                             ? QString::fromUtf8(u8"Книга")
                             : QString::fromUtf8(u8"Статья");

    data.preparedAttachments = prepareAttachmentsWithLimitSplit(
        sourcePath,
        data.pageCount,
        existingAttachmentsCount,
        publisher
        );

    return data;
}

} // namespace

EbookData EbookImporter::importFromFile(const QString &filePath,
                                        const QString &fallbackTitle,
                                        int existingAttachmentsCount,
                                        double pricePerPageByn,
                                        const Publisher *publisher) const {
    const QFileInfo fi(filePath);
    if (!fi.exists() || !fi.isFile()) {
        throw PublishingSystemException("Файл не найден: " + filePath.toStdString());
    }

    const QString ext = fi.suffix().toLower();
    if (ext == QStringLiteral("png") || ext == QStringLiteral("jpg") || ext == QStringLiteral("jpeg")
        || ext == QStringLiteral("bmp") || ext == QStringLiteral("tif") || ext == QStringLiteral("tiff")
        || ext == QStringLiteral("webp")) {
        return importFromImages({filePath}, fallbackTitle, existingAttachmentsCount, pricePerPageByn, publisher);
    }

    QStringList pages;
    QString formatLabel = ext.toUpper();

    if (ext == QStringLiteral("pdf")) {
        formatLabel = QStringLiteral("PDF");
        pages = parsePdfPages(filePath);
    } else if (ext == QStringLiteral("docx")) {
        formatLabel = QStringLiteral("DOCX");
        pages = parseDocxPages(filePath);
    } else if (ext == QStringLiteral("epub")) {
        formatLabel = QStringLiteral("EPUB");
        pages = parseEpubPages(filePath);
    } else {
        if (formatLabel.isEmpty()) {
            formatLabel = QStringLiteral("TXT");
        }
        pages = parsePlainTextPages(filePath);
    }

    return finalizeParsedData(
        filePath,
        formatLabel,
        pages,
        fallbackTitle,
        existingAttachmentsCount,
        pricePerPageByn,
        publisher
        );
}

EbookData EbookImporter::importFromImages(const QStringList &imagePaths,
                                          const QString &fallbackTitle,
                                          int existingAttachmentsCount,
                                          double pricePerPageByn,
                                          const Publisher *publisher) const {
    if (imagePaths.isEmpty()) {
        throw PublishingSystemException("Не выбраны изображения для оцифровки");
    }

    QStringList recognizedPages;
    for (const QString &imgPath : imagePaths) {
        const QString pageText = runTesseractOnImage(imgPath);
        recognizedPages << (pageText.isEmpty() ? QString::fromUtf8(u8"Текст на фото не распознан.") : pageText);
    }

    const QString docTitle = extractSmartTitle(recognizedPages, imagePaths.first(), fallbackTitle);

    const QString pdfDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                           + QStringLiteral("/ocr_pdfs");
    QDir().mkpath(pdfDir);

    QString safeBase = docTitle;
    safeBase.replace(QRegularExpression(QString::fromUtf8(u8"[^\\w\\s\\-а-яА-ЯёЁ]")), QString());
    safeBase = safeBase.trimmed().replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral("_"));
    if (safeBase.isEmpty()) {
        safeBase = QStringLiteral("scanned_pages");
    }

    const QString pdfPath = pdfDir + QChar('/') + safeBase + QStringLiteral("_ocr.pdf");
    buildPdfFromPages(recognizedPages, docTitle, pdfPath);

    return finalizeParsedData(
        pdfPath,
        QStringLiteral("Изображение в PDF"),
        recognizedPages,
        docTitle,
        existingAttachmentsCount,
        pricePerPageByn,
        publisher
        );
}

void EbookImporter::applyToBook(Book *book, const EbookData &data) const {
    if (book == nullptr) {
        return;
    }
    if (!data.title.trimmed().isEmpty()) {
        book->setTitle(data.title.toStdString());
    }
    if (!data.field.trimmed().isEmpty()) {
        book->setGenre(data.field.toStdString());
    }
    if (data.estimatedCostByn > 0.0) {
        book->setCustomPrice(data.estimatedCostByn);
    }
}

void EbookImporter::attachWork(Item *item, Author *author, Publisher &publisher, const EbookData *data) const {
    if (item == nullptr) {
        return;
    }
    publisher.publish(item);
    if (data != nullptr) {
        for (const Attachment &att : data->preparedAttachments) {
            publisher.attachItemFile(
                item->getId(),
                att.originalName.toStdString(),
                att.storedPath.toStdString(),
                att.sizeBytes
                );
        }
    }
    if (author != nullptr) {
        author->addWork(item);
    }
}
