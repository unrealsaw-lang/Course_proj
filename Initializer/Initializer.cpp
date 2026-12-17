#include "Initializer.h"

#include <algorithm>
#include <cmath>
#include <sstream>
#include <vector>

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QString>
#include <QStringConverter>
#include <QStringList>
#include <QTextDocument>
#include <private/qzipreader_p.h>

#include "Admin.h"
#include "Article.h"
#include "Author.h"
#include "Book.h"
#include "Client.h"
#include "CustomItem.h"
#include "IdGenerator.h"
#include "InvalidDataException.h"
#include "Magazine.h"
#include "NotFoundException.h"
#include "Order.h"
#include "Publisher.h"
#include "UserStorage.h"
#include "WorkStorage.h"

namespace {

constexpr int kMaxTitleLen = 80;
constexpr int kMinAnnotationLen = 25;
constexpr int kMaxAnnotationLen = 240;
constexpr int kProcessStartTimeoutMs = 3000;
constexpr int kProcessFinishTimeoutMs = 30000;
constexpr int kMinDraftPages = 16;
constexpr int kMinReadingMinutes = 1;
constexpr int kDefaultDraftYear = 2026;
constexpr int kInitialClientBalance = 5000;
constexpr double kCharsPerAuthorSheet = 40000.0;
constexpr double kCharsPerPage = 1800.0;
constexpr double kApproxCharsPerWord = 6.0;
constexpr double kWordsPerMinute = 200.0;

std::string trimLine(const std::string &line) {
    return QString::fromStdString(line).trimmed().toStdString();
}

std::string extractDocxText(const QString &qpath, std::string &statusNote) {
    QZipReader zip(qpath);
    if (!zip.isReadable()) {
        statusNote = "DOCX пока недоступен";
        return {};
    }

    const QByteArray docXml = zip.fileData(QStringLiteral("word/document.xml"));
    if (docXml.isEmpty()) {
        statusNote = "DOCX: в архиве отсутствует word/document.xml";
        return {};
    }
    zip.close();

    QTextDocument doc;
    doc.setHtml(QString::fromUtf8(docXml));
    statusNote = "DOCX";
    return doc.toPlainText().toStdString();
}

std::string runToolOutput(const QString &program,
                          const QStringList &args,
                          int timeoutMs = kProcessFinishTimeoutMs) {
    QProcess proc;
    proc.start(program, args);
    if (!proc.waitForStarted(kProcessStartTimeoutMs)) {
        return {};
    }
    if (!proc.waitForFinished(timeoutMs)) {
        proc.kill();
        return {};
    }
    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        return {};
    }
    return proc.readAllStandardOutput().toStdString();
}

std::string extractPdfText(const QString &qpath, std::string &statusNote) {
    if (!QStandardPaths::findExecutable(QStringLiteral("pdftotext")).isEmpty()) {
        const std::string out = runToolOutput(
            QStringLiteral("pdftotext"),
            {QStringLiteral("-enc"), QStringLiteral("UTF-8"), QStringLiteral("-layout"), qpath, QStringLiteral("-")}
            );
        if (!out.empty()) {
            statusNote = "PDF (pdftotext)";
            return out;
        }
    }

    if (!QStandardPaths::findExecutable(QStringLiteral("mutool")).isEmpty()) {
        const std::string out = runToolOutput(
            QStringLiteral("mutool"),
            {QStringLiteral("draw"), QStringLiteral("-F"), QStringLiteral("txt"), QStringLiteral("-o"), QStringLiteral("-"), qpath}
            );
        if (!out.empty()) {
            statusNote = "PDF (mutool)";
            return out;
        }
    }

    statusNote = "PDF пока недоступен";
    return {};
}

std::string extractRtfText(const QByteArray &raw) {
    QTextDocument doc;
    doc.setHtml(QString::fromUtf8(raw));
    QString plain = doc.toPlainText();
    plain.replace(QRegularExpression(QStringLiteral(R"(\{\\[^}]*\})")), QString());
    plain.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    plain.replace(QChar('\r'), QChar('\n'));
    return plain.toStdString();
}

QString decodePlainText(const QByteArray &raw, std::string &statusNote) {
    const auto encoding = QStringConverter::encodingForData(raw);
    if (encoding.has_value()) {
        QStringDecoder decoder(encoding.value());
        const QString decoded = decoder.decode(raw);
        if (!decoder.hasError()) {
            statusNote = QStringConverter::nameForEncoding(encoding.value());
            return decoded;
        }
    }

    const QString utf8Text = QString::fromUtf8(raw);
    if (!utf8Text.contains(QChar::ReplacementCharacter)) {
        statusNote = "UTF-8";
        return utf8Text;
    }

    statusNote = "local 8-bit";
    return QString::fromLocal8Bit(raw);
}

std::vector<std::string> collectNonEmptyLines(const std::string &rawText) {
    std::vector<std::string> lines;
    std::istringstream iss(rawText);
    std::string line;
    while (std::getline(iss, line)) {
        const std::string trimmed = trimLine(line);
        if (!trimmed.empty()) {
            lines.push_back(trimmed);
        }
    }
    return lines;
}

void fillDraftTitleAndAuthor(ManuscriptDraft &draft,
                             const std::vector<std::string> &lines,
                             const std::string &fallbackTitle,
                             std::size_t &bodyStart) {
    if (fallbackTitle.empty()) {
        draft.title = !lines.empty() ? lines.front().substr(0, kMaxTitleLen) : "Рукопись без названия";
        if (!lines.empty()) {
            bodyStart = 1;
        }
    } else {
        draft.title = fallbackTitle;
    }

    if (bodyStart >= lines.size()) {
        return;
    }

    const QString candidate = QString::fromStdString(lines[bodyStart]).trimmed();
    const QString lower = candidate.toLower();
    if (lower.startsWith(QStringLiteral("автор:")) || lower.startsWith(QStringLiteral("author:"))) {
        const int colonPos = candidate.indexOf(QChar(':'));
        if (colonPos >= 0) {
            draft.authorName = candidate.mid(colonPos + 1).trimmed().toStdString();
        }
        bodyStart += 1;
    }
}

void fillDraftAnnotation(ManuscriptDraft &draft,
                         const std::vector<std::string> &lines,
                         std::size_t bodyStart) {
    for (std::size_t i = bodyStart; i < lines.size(); ++i) {
        if (lines[i].size() >= kMinAnnotationLen) {
            draft.annotation = lines[i].substr(0, kMaxAnnotationLen);
            break;
        }
    }
}

void fillDraftMetrics(ManuscriptDraft &draft, std::size_t totalChars) {
    draft.authorSheets = static_cast<double>(totalChars) / kCharsPerAuthorSheet;
    const int pagesFromChars = static_cast<int>(
        std::ceil(static_cast<double>(totalChars) / kCharsPerPage)
        );
    draft.estimatedPages = std::max(kMinDraftPages, pagesFromChars);

    const double approxWords = static_cast<double>(totalChars) / kApproxCharsPerWord;
    draft.readingMinutes = std::max(
        kMinReadingMinutes,
        static_cast<int>(std::llround(approxWords / kWordsPerMinute))
        );

    Book tempBook(draft.title, "Рукопись", draft.estimatedPages, kDefaultDraftYear, nullptr, nullptr);
    draft.recommendedPrice = tempBook.calculatePrice();
}

} // namespace

Initializer::Initializer(Publisher &pub)
    : publisher(pub) {}

void Initializer::initData() {
    IdGenerator::generate(publisher);

    UserStorage userStorage;
    userStorage.loadUsers(publisher);

    Admin *chiefAdmin = nullptr;
    for (Admin *existingAdmin : publisher.getAdmins()) {
        if (existingAdmin != nullptr && existingAdmin->isChief()) {
            chiefAdmin = existingAdmin;
            break;
        }
    }

    if (chiefAdmin == nullptr) {
        const std::string chiefLogin = "admin";
        const std::string chiefPassword = "1234";

        if (publisher.isLoginTaken(chiefLogin)) {
            chiefAdmin = dynamic_cast<Admin *>(publisher.findPersonByLogin(chiefLogin, chiefPassword));
            if (chiefAdmin != nullptr) {
                chiefAdmin->setAdminRole(Admin::AdminRole::Chief);
            }
        }

        if (chiefAdmin == nullptr) {
            chiefAdmin = new Admin(
                "Алексей", "Смирнов", "Сергеевич",
                "admin@pub.by", "+375291112233",
                Admin::AdminRole::Chief
                );
            chiefAdmin->setAuth(chiefLogin, chiefPassword);
            IdGenerator::generate(chiefAdmin);
            publisher.registerAdmin(chiefAdmin);
        }

        StoredUser chiefRecord;
        chiefRecord.role = Publisher::AccountRole::Admin;
        chiefRecord.adminRole = Admin::AdminRole::Chief;
        chiefRecord.login = chiefLogin;
        chiefRecord.password = chiefPassword;
        chiefRecord.displayName = chiefAdmin->getName();
        chiefRecord.firstName = chiefAdmin->getFirstName();
        chiefRecord.lastName = chiefAdmin->getLastName();
        userStorage.saveUser(chiefRecord);
    }

    Client *client = nullptr;
    if (!publisher.isLoginTaken("user")) {
        client = new Client("Иван", "Иванов", "Иванович",
                            "ivan@mail.by", "+375294445566", "Минск", kInitialClientBalance);
        client->setAuth("user", "1234");
        IdGenerator::generate(client);
        publisher.registerClient(client);
    } else {
        client = dynamic_cast<Client *>(publisher.findPersonByLogin("user", "1234"));
    }

    Author *author = nullptr;
    if (!publisher.isLoginTaken("author")) {
        author = new Author("Пётр", "Петров", "Петрович",
                            "petr@mail.by", "+375297778899",
                            "Автор художественной и технической литературы");
        author->setAuth("author", "1234");
        IdGenerator::generate(author);
        publisher.registerAuthor(author);
    } else {
        author = dynamic_cast<Author *>(publisher.findPersonByLogin("author", "1234"));
    }

    auto publishItem = [&](Item *itemPtr, bool attachToAuthor) {
        IdGenerator::generate(itemPtr);
        if (attachToAuthor && author != nullptr) {
            author->addWork(itemPtr);
        }
        publisher.publish(itemPtr);
    };

    auto *demoBook = new Book("Основы C++", "Программирование", 320, 2026, author, &publisher);
    publishItem(demoBook, true);

    auto *demoArt = new Article("Виджеты Qt на практике", "Разработка ПО", 24, 2026, author, 1);
    publishItem(demoArt, true);

    auto *demoMag = new Magazine("Технический вестник", "Разработка ПО", 64, 2026, 12, &publisher);
    publishItem(demoMag, false);

    auto *demoCustom = new CustomItem("Информационная брошюра питомника растений", "Индивидуальный", 16, 2026, true, true, "Глянцевая обложка", PageFormat::A5);
    publishItem(demoCustom, false);

    publishItem(new Book("Преступление и наказание", "Худ. лит./Классика", 672, 1866, author, &publisher), true);
    publishItem(new Book("451° по Фаренгейту", "Худ. лит./Фантастика", 256, 1953, author, &publisher), true);
    publishItem(new Book("Пикник на обочине", "Худ. лит./Фантастика", 224, 1972, author, &publisher), true);
    publishItem(new Article("Теория кино", "Кинематограф", 48, 2024, author, 7), true);
    publishItem(new Magazine("1000 сканвордов", "Досуг", 50, 2025, 4, &publisher), false);
    publishItem(new Magazine("Иностранная литература", "Худ. лит. / Журнал", 256, 2025, 7, &publisher), false);

    WorkStorage workStorage;
    workStorage.loadWorks(publisher);

    if (client != nullptr) {
        publisher.createClientOrder(client, demoBook->getId(), {2026, 12, 15}, {2026, 11, 25});
        publisher.createClientOrder(client, demoMag->getId(), {2026, 12, 20}, {2026, 11, 26});
        publisher.createClientOrder(client, demoCustom->getId(), {2026, 12, 25}, {2026, 11, 27});
    }
}

std::string Initializer::readFileText(const std::string &filePath, std::string &statusNote) {
    statusNote.clear();
    if (filePath.empty()) {
        throw InvalidDataException("file path is empty");
    }

    const QString qpath = QString::fromStdString(filePath);
    QFile file(qpath);
    if (!file.exists()) {
        throw NotFoundException("file not found: " + filePath);
    }
    if (!file.open(QIODevice::ReadOnly)) {
        statusNote = "Не удалось открыть файл: " + file.errorString().toStdString();
        return {};
    }

    const QByteArray raw = file.readAll();
    file.close();
    if (raw.isEmpty()) {
        statusNote = "Файл пуст";
        return {};
    }

    const QString lower = qpath.toLower();
    if (lower.endsWith(QStringLiteral(".docx"))) {
        return extractDocxText(qpath, statusNote);
    }
    if (lower.endsWith(QStringLiteral(".doc"))) {
        statusNote = ".doc не поддерживается. Сохраните файл как .docx.";
        return {};
    }
    if (lower.endsWith(QStringLiteral(".pdf"))) {
        return extractPdfText(qpath, statusNote);
    }
    if (lower.endsWith(QStringLiteral(".rtf"))) {
        statusNote = "RTF";
        return extractRtfText(raw);
    }

    std::string encNote;
    QString text = decodePlainText(raw, encNote);
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QChar('\r'), QChar('\n'));
    statusNote = "TXT (" + encNote + ")";
    return text.toStdString();
}

ManuscriptDraft Initializer::parseManuscript(const std::string &rawText,
                                             const std::string &fallbackTitle) {
    ManuscriptDraft draft;
    const std::vector<std::string> lines = collectNonEmptyLines(rawText);

    std::size_t bodyStart = 0;
    fillDraftTitleAndAuthor(draft, lines, fallbackTitle, bodyStart);
    fillDraftAnnotation(draft, lines, bodyStart);
    fillDraftMetrics(draft, rawText.size());
    return draft;
}
