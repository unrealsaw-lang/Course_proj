#include "EbookImporter.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <format>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

#include <QChar>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QProcess>
#include <QRegularExpression>
#include <QString>
#include <QStringConverter>
#include <QTemporaryDir>
#include <QXmlStreamReader>

#if defined(HAVE_QUAZIP)
#include <quazip/JlCompress.h>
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

#include "AttachmentService.h"
#include "Author.h"
#include "Book.h"
#include "InvalidDataException.h"
#include "Item.h"
#include "NotFoundException.h"
#include "Publisher.h"

namespace {

constexpr int kMinNonEmptyPageChars = 25;
constexpr double kCharsPerAuthorSheet = 40000.0;
constexpr double kCharsPerPage = 1800.0;
constexpr double kApproxCharsPerWord = 6.0;
constexpr double kWordsPerMinute = 200.0;
constexpr int kMinPages = 1;
constexpr int kMaxPages = 99999;
constexpr int kMaxTitleLen = 80;
constexpr int kMaxAnnotationLen = 240;
constexpr int kTarTimeoutMs = 15000;

std::string normalizeNewlines(std::string_view input) {
    QString q = QString::fromUtf8(input.data(), static_cast<int>(input.size()));
    q.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    q.replace(QChar('\r'), QChar('\n'));
    return q.toStdString();
}

std::string ocrTextGuardToString(char *rawOut) {
    using FreeDeleter = decltype([](char *ptr) { std::free(ptr); });
    const std::unique_ptr<char[], FreeDeleter> holder(rawOut);
    if (!holder) {
        return {};
    }
    return std::string(holder.get());
}

bool isZipArchiveBytes(const QByteArray &raw) noexcept {
    return raw.size() >= 4
           && raw.at(0) == 'P'
           && raw.at(1) == 'K'
           && (raw.at(2) == 0x03 || raw.at(2) == 0x05)
           && (raw.at(3) == 0x04 || raw.at(3) == 0x06);
}

bool looksLikeBinaryOrGarbage(const QString &text) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty()) {
        return false;
    }
    if (trimmed.startsWith(QStringLiteral("PK"))
        || trimmed.contains(QStringLiteral("[Content_Types].xml"))) {
        return true;
    }
    int badCount = 0;
    for (const QChar ch : trimmed) {
        if (ch == QChar::ReplacementCharacter
            || (ch.unicode() < 0x20
                && ch != QChar('\n')
                && ch != QChar('\r')
                && ch != QChar('\t'))) {
            ++badCount;
        }
    }
    return (badCount * 100 / trimmed.size()) > 5;
}

QString normalizeZipEntryPath(QString path) {
    path = QDir::cleanPath(path.replace(QChar('\\'), QChar('/')));
    while (path.startsWith(QStringLiteral("./"))) {
        path.remove(0, 2);
    }
    return path;
}

#if defined(HAVE_QUAZIP)
bool readZipEntry(QuaZip &zip, const QString &entryName, QByteArray &outBytes) {
    const QString target = normalizeZipEntryPath(entryName);
    if (zip.setCurrentFile(target, QuaZip::csInsensitive)) {
        QuaZipFile file(&zip);
        if (file.open(QIODevice::ReadOnly)) {
            outBytes = file.readAll();
            file.close();
            return true;
        }
    }

    // Fallback: поиск по суффиксу/имени без учёта регистра
    const QStringList names = zip.getFileNameList();
    for (const QString &name : names) {
        if (normalizeZipEntryPath(name).compare(target, Qt::CaseInsensitive) == 0) {
            if (!zip.setCurrentFile(name)) {
                continue;
            }
            QuaZipFile file(&zip);
            if (file.open(QIODevice::ReadOnly)) {
                outBytes = file.readAll();
                file.close();
                return true;
            }
        }
    }
    return false;
}
#endif

QString extractTextFromDocxXml(const QByteArray &xmlBytes) {
    QXmlStreamReader reader(xmlBytes);
    QStringList paragraphs;
    QString currentParagraph;

    while (!reader.atEnd()) {
        const QXmlStreamReader::TokenType token = reader.readNext();
        if (token == QXmlStreamReader::StartElement) {
            const QStringView name = reader.name();
            if (name == QLatin1StringView("t")) {
               currentParagraph += reader.readElementText(QXmlStreamReader::SkipChildElements);
            } else if (name == QLatin1StringView("tab")) {
                currentParagraph += QChar('\t');
            } else if (name == QLatin1StringView("br")) {
                currentParagraph += QChar('\n');
            }
        } else if (token == QXmlStreamReader::EndElement && reader.name() == QLatin1StringView("p")) {
            const QString trimmed = currentParagraph.trimmed();
            if (!trimmed.isEmpty()) {
                paragraphs.append(trimmed);
            }
            currentParagraph.clear();
        }
    }

    if (reader.hasError()) {
        throw InvalidDataException(
            std::format("не удалось распарсить word/document.xml: {}", reader.errorString().toStdString()));
    }
    return paragraphs.join(QStringLiteral("\n\n"));
}

QString extractDocxText(const QString &docxPath) {
#if defined(HAVE_QUAZIP)
    QuaZip zip(docxPath);
    if (zip.open(QuaZip::mdUnzip)) {
        QByteArray xmlBytes;
        if (readZipEntry(zip, QStringLiteral("word/document.xml"), xmlBytes)) {
            zip.close();
            return extractTextFromDocxXml(xmlBytes);
        }
        zip.close();
    }
#endif

    QTemporaryDir tempDir;
    if (!tempDir.isValid()) {
        throw InvalidDataException("не удалось создать временный каталог для разбора DOCX");
    }

    QProcess proc;
    proc.setWorkingDirectory(tempDir.path());
    proc.start(QStringLiteral("tar"),
               {QStringLiteral("-xf"),
                QDir::toNativeSeparators(docxPath),
                QStringLiteral("word/document.xml")});
    if (!proc.waitForFinished(kTarTimeoutMs)
        || proc.exitStatus() != QProcess::NormalExit
        || proc.exitCode() != 0) {
        throw InvalidDataException("не удалось распаковать word/document.xml из DOCX");
    }

    QFile docXml(tempDir.filePath(QStringLiteral("word/document.xml")));
    if (!docXml.open(QIODevice::ReadOnly)) {
        throw InvalidDataException("в DOCX отсутствует word/document.xml");
    }
    const QByteArray xmlBytes = docXml.readAll();
    docXml.close();

    return extractTextFromDocxXml(xmlBytes);
}

QString extractPlainTextFromHtml(const QByteArray &htmlBytes) {
    QXmlStreamReader reader(htmlBytes);
    QStringList blocks;
    QString current;

    const auto flushBlock = [&]() {
        QString cleaned = current;
        cleaned.replace(QRegularExpression(QStringLiteral("[ \\t\\r\\n]+")), QStringLiteral(" "));
        cleaned = cleaned.trimmed();
        if (!cleaned.isEmpty()) {
            blocks.append(cleaned);
        }
        current.clear();
    };

    while (!reader.atEnd()) {
        const QXmlStreamReader::TokenType token = reader.readNext();
        if (token == QXmlStreamReader::Characters && !reader.isCDATA()) {
            current += reader.text();
        } else if (token == QXmlStreamReader::StartElement) {
            const QString name = reader.name().toString().toLower();
            if (name == QLatin1String("script") || name == QLatin1String("style")) {
                reader.skipCurrentElement();
            } else if (name == QLatin1String("br")) {
                current += QChar('\n');
            }
        } else if (token == QXmlStreamReader::EndElement) {
            const QString name = reader.name().toString().toLower();
            if (name == QLatin1String("p")
                || name == QLatin1String("div")
                || name == QLatin1String("li")
                || name == QLatin1String("h1")
                || name == QLatin1String("h2")
                || name == QLatin1String("h3")
                || name == QLatin1String("h4")
                || name == QLatin1String("section")
                || name == QLatin1String("article")) {
                flushBlock();
            }
        }
    }
    flushBlock();

    if (!blocks.isEmpty()) {
        return blocks.join(QStringLiteral("\n\n"));
    }

    // Fallback для нестрогого HTML/XHTML (ошибки сущностей/тегов в EPUB)
    QString fallback = QString::fromUtf8(htmlBytes);
    fallback.remove(QRegularExpression(QStringLiteral("<(script|style)[^>]*>.*?</\\1>"),
                                       QRegularExpression::CaseInsensitiveOption
                                           | QRegularExpression::DotMatchesEverythingOption));
    fallback.replace(QRegularExpression(QStringLiteral("<[^>]+>")), QStringLiteral(" "));
    fallback.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
    fallback.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    fallback.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    fallback.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    fallback.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    fallback.replace(QRegularExpression(QStringLiteral("[ \\t\\r\\n]+")), QStringLiteral(" "));
    return fallback.trimmed();
}

struct EpubContent {
    QString title;
    QString annotation;
    QStringList chapters;
    QStringList pages;
};

EpubContent extractEpubContent(const QString &epubPath) {
#if !defined(HAVE_QUAZIP)
    (void)epubPath;
    throw InvalidDataException("импорт EPUB недоступен: в сборке не подключён QuaZip");
#else
    QuaZip zip(epubPath);
    if (!zip.open(QuaZip::mdUnzip)) {
        throw InvalidDataException("не удалось открыть EPUB-архив");
    }

    QByteArray containerBytes;
    QString opfPath = QStringLiteral("content.opf");
    if (readZipEntry(zip, QStringLiteral("META-INF/container.xml"), containerBytes)) {
        QXmlStreamReader reader(containerBytes);
        while (!reader.atEnd()) {
            if (reader.readNext() == QXmlStreamReader::StartElement
                && reader.name() == QLatin1StringView("rootfile")) {
                const QString fullPath = reader.attributes().value(QStringLiteral("full-path")).toString();
                if (!fullPath.isEmpty()) {
                    opfPath = normalizeZipEntryPath(fullPath);
                    break;
                }
            }
        }
    }

    QByteArray opfBytes;
    if (!readZipEntry(zip, opfPath, opfBytes)) {
        for (const QString &entry : zip.getFileNameList()) {
            if (entry.endsWith(QStringLiteral(".opf"), Qt::CaseInsensitive)) {
                opfPath = normalizeZipEntryPath(entry);
                readZipEntry(zip, opfPath, opfBytes);
                break;
            }
        }
    }

    const QString opfDir = opfPath.contains(QChar('/'))
                               ? opfPath.left(opfPath.lastIndexOf(QChar('/')) + 1)
                               : QString();

    QHash<QString, QString> manifestHrefById;
    QStringList spineIds;
    QString title;
    QString description;

    if (!opfBytes.isEmpty()) {
        QXmlStreamReader reader(opfBytes);
        while (!reader.atEnd()) {
            const QXmlStreamReader::TokenType token = reader.readNext();
            if (token == QXmlStreamReader::StartElement) {
                const QString name = reader.name().toString().toLower();
                if (name == QLatin1String("title") && title.isEmpty()) {
                    title = reader.readElementText(QXmlStreamReader::SkipChildElements).trimmed();
                } else if (name == QLatin1String("description") && description.isEmpty()) {
                    description = reader.readElementText(QXmlStreamReader::SkipChildElements).trimmed();
                } else if (name == QLatin1String("item")) {
                    const QString id = reader.attributes().value(QStringLiteral("id")).toString();
                    const QString href = reader.attributes().value(QStringLiteral("href")).toString();
                    if (!id.isEmpty() && !href.isEmpty()) {
                        manifestHrefById.insert(id, normalizeZipEntryPath(opfDir + href));
                    }
                } else if (name == QLatin1String("itemref")) {
                    const QString idref = reader.attributes().value(QStringLiteral("idref")).toString();
                    if (!idref.isEmpty()) {
                        spineIds.append(idref);
                    }
                }
            }
        }
    }

    QStringList orderedPaths;
    for (const QString &id : spineIds) {
        const QString href = manifestHrefById.value(id);
        if (!href.isEmpty() && !orderedPaths.contains(href)) {
            orderedPaths.append(href);
        }
    }

    if (orderedPaths.isEmpty()) {
        QStringList entries = zip.getFileNameList();
        entries.sort(Qt::CaseInsensitive);
        for (const QString &entry : entries) {
            const QString lower = entry.toLower();
            if (lower.endsWith(QStringLiteral(".xhtml"))
                || lower.endsWith(QStringLiteral(".html"))
                || lower.endsWith(QStringLiteral(".htm"))) {
                orderedPaths.append(normalizeZipEntryPath(entry));
            }
        }
    }

    EpubContent result;
    result.title = title;
    result.annotation = description;

    for (const QString &entryPath : orderedPaths) {
        QByteArray htmlBytes;
        if (!readZipEntry(zip, entryPath, htmlBytes)) {
            continue;
        }
        const QString text = extractPlainTextFromHtml(htmlBytes).trimmed();
        if (text.isEmpty() || looksLikeBinaryOrGarbage(text)) {
            continue;
        }
        result.pages.append(text);

        const QString firstLine = text.split(QChar('\n'), Qt::SkipEmptyParts).value(0).trimmed();
        if (!firstLine.isEmpty()) {
            result.chapters.append(firstLine.left(kMaxTitleLen));
        }
    }

    zip.close();

    if (result.pages.isEmpty()) {
        throw InvalidDataException("не удалось извлечь текст из EPUB");
    }
    return result;
#endif
}

#if !defined(HAVE_POPPLER_QT6) && !defined(HAVE_POPPLER_CPP)
[[noreturn]] std::vector<std::string> parsePdfPagesImpl(const QString &filePath) {
    (void)filePath;
    throw InvalidDataException(
        "импорт PDF без OCR недоступен: в сборке не подключена библиотека Poppler "
        "(определите HAVE_POPPLER_QT6 или HAVE_POPPLER_CPP и слинкуйте библиотеку)");
}
#else
std::vector<std::string> parsePdfPagesImpl(const QString &filePath) {
    std::vector<std::string> pages;
#if defined(HAVE_POPPLER_QT6)
    std::unique_ptr<Poppler::Document> doc = Poppler::Document::load(filePath);
    if (!doc || doc->isLocked()) {
        throw InvalidDataException("не удалось открыть PDF-документ через Poppler Qt6 (возможно, файл защищён)");
    }
    const int pageCount = doc->numPages();
    pages.reserve(static_cast<std::size_t>(std::max(0, pageCount)));
    for (int i = 0; i < pageCount; ++i) {
        std::unique_ptr<Poppler::Page> page = doc->page(i);
        if (!page) {
            pages.emplace_back();
            continue;
        }
        pages.push_back(normalizeNewlines(page->text(QRectF()).toStdString()));
    }
#elif defined(HAVE_POPPLER_CPP)
    std::unique_ptr<poppler::document> doc(poppler::document::load_from_file(filePath.toStdString()));
    if (!doc || doc->is_locked()) {
        throw InvalidDataException("не удалось открыть PDF-документ через Poppler C++ (возможно, файл защищён)");
    }
    const int pageCount = doc->pages();
    pages.reserve(static_cast<std::size_t>(std::max(0, pageCount)));
    for (int i = 0; i < pageCount; ++i) {
        std::unique_ptr<poppler::page> page(doc->create_page(i));
        if (!page) {
            pages.emplace_back();
            continue;
        }
        const poppler::byte_array utf8 = page->text().to_utf8();
        const std::string raw(utf8.begin(), utf8.end());
        pages.push_back(normalizeNewlines(raw));
    }
#endif
    return pages;
}
#endif

#if !defined(HAVE_TESSERACT)
[[noreturn]] std::string runTesseractOnImageImpl(const QImage &image,
                                                 std::string_view language,
                                                 int dpi) {
    (void)image;
    (void)language;
    (void)dpi;
    throw InvalidDataException(
        "OCR (распознавание текста с изображений/сканов) недоступен: в сборке не подключён Tesseract "
        "(определите HAVE_TESSERACT и слинкуйте libtesseract + leptonica)");
}
#else
std::string runTesseractOnImageImpl(const QImage &image,
                                    std::string_view language,
                                    int dpi) {
    if (image.isNull()) {
        throw InvalidDataException("передано пустое изображение для OCR");
    }

    QImage rgb = image.convertToFormat(QImage::Format_RGB888);
    if (rgb.isNull()) {
        throw InvalidDataException("не удалось преобразовать изображение в RGB888 для OCR");
    }

    tesseract::TessBaseAPI api;
    const std::string langStr(language.empty() ? std::string_view("rus+eng") : language);
    if (api.Init(nullptr, langStr.c_str()) != 0) {
        throw InvalidDataException(std::format("не удалось инициализировать Tesseract для языка '{}'", langStr));
    }

    api.SetImage(rgb.bits(), rgb.width(), rgb.height(), 3, static_cast<int>(rgb.bytesPerLine()));
    if (dpi > 0) {
        api.SetSourceResolution(dpi);
    }

    std::string recognized = normalizeNewlines(ocrTextGuardToString(api.GetUTF8Text()));
    api.End();
    return recognized;
}
#endif

QString decodeTextBuffer(const QByteArray &raw) {
    if (const auto encoding = QStringConverter::encodingForData(raw); encoding.has_value()) {
        QStringDecoder decoder(*encoding);
        const QString decoded = decoder.decode(raw);
        if (!decoder.hasError()) {
            return decoded;
        }
    }
    const QString utf8Text = QString::fromUtf8(raw);
    if (!utf8Text.contains(QChar::ReplacementCharacter)) {
        return utf8Text;
    }
    return QString::fromLocal8Bit(raw);
}

EbookData buildEbookDataFromPages(const QStringList &rawPages,
                                  const QString &sourcePath,
                                  const QString &fallbackTitle,
                                  const QString &formatLabel,
                                  int existingAttachmentsCount,
                                  double pricePerPageByn,
                                  const QString &preferredTitle = QString(),
                                  const QString &preferredAnnotation = QString(),
                                  const QStringList &preferredChapters = QStringList()) {
    EbookData data;
    data.formatLabel = formatLabel;
    data.chapters = preferredChapters;

    QString combinedText;
    for (const QString &p : rawPages) {
        QString norm = p;
        norm.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        norm.replace(QChar('\r'), QChar('\n'));
        if (!norm.trimmed().isEmpty() && !looksLikeBinaryOrGarbage(norm)) {
            data.pages.append(norm);
            if (!combinedText.isEmpty()) {
                combinedText += QStringLiteral("\n\n");
            }
            combinedText += norm;
        }
    }
    if (data.pages.isEmpty()) {
        data.pages.append(QString());
    }

    const QStringList lines = combinedText.split(QChar('\n'), Qt::SkipEmptyParts);
    const QString fileBaseName = QFileInfo(sourcePath).completeBaseName();
    if (!fallbackTitle.trimmed().isEmpty() && !looksLikeBinaryOrGarbage(fallbackTitle)) {
        data.title = fallbackTitle.trimmed();
    } else if (!preferredTitle.trimmed().isEmpty() && !looksLikeBinaryOrGarbage(preferredTitle)) {
        data.title = preferredTitle.trimmed().left(kMaxTitleLen);
    } else if (!lines.isEmpty() && !looksLikeBinaryOrGarbage(lines.front())) {
        data.title = lines.front().trimmed().left(kMaxTitleLen);
    } else if (!fileBaseName.isEmpty()) {
        data.title = fileBaseName.left(kMaxTitleLen);
    } else {
        data.title = QStringLiteral("Без названия");
    }

    if (!preferredAnnotation.trimmed().isEmpty() && !looksLikeBinaryOrGarbage(preferredAnnotation)) {
        data.annotation = preferredAnnotation.trimmed().left(kMaxAnnotationLen);
    } else {
        for (const QString &line : lines) {
            const QString trimmed = line.trimmed();
            if (trimmed.size() >= kMinNonEmptyPageChars && !looksLikeBinaryOrGarbage(trimmed)) {
                data.annotation = trimmed.left(kMaxAnnotationLen);
                break;
            }
        }
    }

    const std::size_t charCount = static_cast<std::size_t>(combinedText.toUtf8().size());
    data.estimatedPages = EbookImporter::estimatePagesFromCharCount(charCount);
    data.pageCount = (!rawPages.isEmpty() && rawPages.size() > 1)
                         ? std::clamp(static_cast<int>(rawPages.size()), kMinPages, kMaxPages)
                         : data.estimatedPages;
    data.countValue = data.pageCount;

    const double sheetsDouble = EbookImporter::estimateAuthorSheetsFromCharCount(charCount);
    data.sheetCount = std::max(1, static_cast<int>(std::ceil(sheetsDouble)));

    const double approxWords = static_cast<double>(charCount) / kApproxCharsPerWord;
    data.readingMinutes = std::max(1, static_cast<int>(std::llround(approxWords / kWordsPerMinute)));

    const double rate = (pricePerPageByn > 0.0) ? pricePerPageByn : 0.20;
    data.estimatedCostByn = std::round(static_cast<double>(data.pageCount) * rate * 100.0) / 100.0;

    if (!sourcePath.isEmpty()) {
        try {
            AttachmentManager::validateFile(sourcePath, existingAttachmentsCount);
            data.preparedAttachments.append(AttachmentManager::copyToStorage(sourcePath));
        } catch (const PublishingSystemException &) {
            // Не прерываем импорт текста при достижении лимита вложений
        }
    }

    return data;
}

} // namespace

EbookImporter::EbookImporter(std::string language, int dpi)
    : m_language(std::move(language))
    , m_dpi(dpi > 0 ? dpi : kDefaultDpi) {}

void EbookImporter::setLanguage(std::string language) {
    if (!language.empty()) {
        m_language = std::move(language);
    }
}

void EbookImporter::setDpi(int dpi) noexcept {
    if (dpi > 0) {
        m_dpi = dpi;
    }
}

std::vector<std::string> EbookImporter::parsePdfPages(const std::string &filePath) {
    if (filePath.empty()) {
        throw InvalidDataException("путь к PDF-файлу пуст");
    }
    const QFileInfo info(QString::fromStdString(filePath));
    if (!info.exists() || !info.isFile()) {
        throw NotFoundException(std::format("PDF-файл не найден: {}", filePath));
    }
    return parsePdfPagesImpl(info.absoluteFilePath());
}

std::string EbookImporter::extractTextFromPdf(const std::string &filePath) {
    const std::vector<std::string> pages = parsePdfPages(filePath);
    std::string combined;
    for (std::size_t i = 0; i < pages.size(); ++i) {
        if (!pages[i].empty()) {
            if (!combined.empty()) {
                combined += "\n\n";
            }
            combined += pages[i];
        }
    }
    return combined;
}

std::string EbookImporter::runTesseractOnImage(const QImage &image) const {
    return runTesseractOnImageImpl(image, m_language, m_dpi);
}

std::string EbookImporter::recognizeImageFile(const std::string &imagePath) const {
    if (imagePath.empty()) {
        throw InvalidDataException("путь к изображению пуст");
    }
    const QFileInfo info(QString::fromStdString(imagePath));
    if (!info.exists() || !info.isFile()) {
        throw NotFoundException(std::format("файл изображения не найден: {}", imagePath));
    }

    QImage image(info.absoluteFilePath());
    if (image.isNull()) {
        throw InvalidDataException(std::format("не удалось загрузить изображение: {}", imagePath));
    }
    return runTesseractOnImage(image);
}

std::vector<std::string> EbookImporter::recognizeImageFiles(const std::vector<std::string> &imagePaths) const {
    std::vector<std::string> results;
    results.reserve(imagePaths.size());
    for (const std::string &path : imagePaths) {
        results.push_back(recognizeImageFile(path));
    }
    return results;
}

std::vector<std::string> EbookImporter::splitIntoPagesByMarkers(std::string_view text) {
    const std::string normalized = normalizeNewlines(text);
    std::vector<std::string> pages;
    if (normalized.empty()) {
        return pages;
    }

    std::size_t pos = 0;
    while (pos < normalized.size()) {
        const std::size_t ffPos = normalized.find('\f', pos);
        const std::size_t pageBreakPos = normalized.find("\n---PAGE BREAK---\n", pos);
        const std::size_t nextPos = std::min(ffPos, pageBreakPos);

        if (nextPos == std::string::npos) {
            pages.push_back(normalized.substr(pos));
            break;
        }
        pages.push_back(normalized.substr(pos, nextPos - pos));
        pos = (nextPos == ffPos) ? (ffPos + 1) : (pageBreakPos + std::string_view("\n---PAGE BREAK---\n").size());
    }
    return pages;
}

bool EbookImporter::hasMeaningfulText(std::string_view text) noexcept {
    std::size_t nonSpaceCount = 0;
    for (unsigned char ch : text) {
        if (ch > ' ') {
            ++nonSpaceCount;
            if (nonSpaceCount >= kMinNonEmptyPageChars) {
                return true;
            }
        }
    }
    return false;
}

int EbookImporter::estimatePagesFromCharCount(std::size_t charCount) noexcept {
    if (charCount == 0) {
        return kMinPages;
    }
    const double rawPages = std::ceil(static_cast<double>(charCount) / kCharsPerPage);
    return std::clamp(static_cast<int>(rawPages), kMinPages, kMaxPages);
}

double EbookImporter::estimateAuthorSheetsFromCharCount(std::size_t charCount) noexcept {
    if (charCount == 0) {
        return 0.0;
    }
    return static_cast<double>(charCount) / kCharsPerAuthorSheet;
}

EbookData EbookImporter::importFromFile(const QString &filePath,
                                        const QString &fallbackTitle,
                                        int existingAttachmentsCount,
                                        double pricePerPageByn,
                                        const Publisher *publisher) const {
    (void)publisher;
    if (filePath.trimmed().isEmpty()) {
        throw InvalidDataException("путь к файлу пуст");
    }

    const QFileInfo info(filePath);
    if (!info.exists() || !info.isFile()) {
        throw NotFoundException(std::format("файл не найден: {}", filePath.toStdString()));
    }

    const QString absPath = info.absoluteFilePath();
    const QString lower = absPath.toLower();

    QStringList rawPages;
    QString formatLabel;
    QString preferredTitle;
    QString preferredAnnotation;
    QStringList preferredChapters;

    if (lower.endsWith(QStringLiteral(".pdf"))) {
        const std::vector<std::string> pdfPages = parsePdfPagesImpl(absPath);
        for (const std::string &p : pdfPages) {
            rawPages.append(QString::fromStdString(p));
        }
        formatLabel = QStringLiteral("PDF");
    } else if (lower.endsWith(QStringLiteral(".docx"))) {
        const QString text = extractDocxText(absPath);
        const std::vector<std::string> splitPages = splitIntoPagesByMarkers(text.toStdString());
        if (!splitPages.empty()) {
            for (const std::string &p : splitPages) {
                rawPages.append(QString::fromStdString(p));
            }
        } else {
            rawPages.append(text);
        }
        formatLabel = QStringLiteral("DOCX");
    } else if (lower.endsWith(QStringLiteral(".epub"))) {
        const EpubContent epub = extractEpubContent(absPath);
        rawPages = epub.pages;
        preferredTitle = epub.title;
        preferredAnnotation = epub.annotation;
        preferredChapters = epub.chapters;
        formatLabel = QStringLiteral("EPUB");
    } else {
        QFile file(absPath);
        if (!file.open(QIODevice::ReadOnly)) {
            throw InvalidDataException(std::format("не удалось открыть файл: {}", file.errorString().toStdString()));
        }
        const QByteArray raw = file.readAll();
        file.close();

        if (isZipArchiveBytes(raw)) {
            throw InvalidDataException(
                std::format("формат .{} пока не поддерживается для авто-разбора текста", info.suffix().toStdString()));
        }

        const QString decoded = decodeTextBuffer(raw);
        const std::vector<std::string> splitPages = splitIntoPagesByMarkers(decoded.toStdString());
        if (!splitPages.empty()) {
            for (const std::string &p : splitPages) {
                rawPages.append(QString::fromStdString(p));
            }
        } else {
            rawPages.append(decoded);
        }
        formatLabel = info.suffix().isEmpty() ? QStringLiteral("TXT") : info.suffix().toUpper();
    }

    return buildEbookDataFromPages(rawPages,
                                   absPath,
                                   fallbackTitle,
                                   formatLabel,
                                   existingAttachmentsCount,
                                   pricePerPageByn,
                                   preferredTitle,
                                   preferredAnnotation,
                                   preferredChapters);
}

EbookData EbookImporter::importFromImages(const QStringList &imagePaths,
                                          const QString &fallbackTitle,
                                          int existingAttachmentsCount,
                                          double pricePerPageByn,
                                          const Publisher *publisher) const {
    (void)publisher;
    if (imagePaths.isEmpty()) {
        throw InvalidDataException("список изображений для OCR пуст");
    }

    QStringList recognizedPages;
    recognizedPages.reserve(imagePaths.size());
    QString firstValidPath;

    for (const QString &path : imagePaths) {
        const QString text = QString::fromStdString(recognizeImageFile(path.toStdString()));
        recognizedPages.append(text);
        if (firstValidPath.isEmpty()) {
            firstValidPath = QFileInfo(path).absoluteFilePath();
        }
    }

    return buildEbookDataFromPages(recognizedPages, firstValidPath, fallbackTitle,
                                   QStringLiteral("OCR"), existingAttachmentsCount, pricePerPageByn);
}

void EbookImporter::applyToBook(Book *book, const EbookData &data) const {
    if (book == nullptr) {
        return;
    }
    if (!data.title.trimmed().isEmpty()) {
        book->setTitle(data.title.trimmed().toStdString());
    }
    if (!data.field.trimmed().isEmpty()) {
        book->setGenre(data.field.trimmed().toStdString());
    }
    if (data.pageCount > 0) {
        book->setPages(data.pageCount);
    }
    if (data.estimatedCostByn > 0.0) {
        book->setCustomPrice(data.estimatedCostByn);
    }
}

void EbookImporter::attachWork(Item *item, Author *author, Publisher &publisher, const EbookData *data) const {
    if (item == nullptr) {
        return;
    }
    if (author != nullptr) {
        author->addWork(item);
    }
    if (data != nullptr) {
        for (const Attachment &att : data->preparedAttachments) {
            publisher.attachItemFile(AttachmentRequest{
                                                       item->getId(), att.originalName.toStdString(), att.storedPath.toStdString(), att.sizeBytes});
        }
    }
}
