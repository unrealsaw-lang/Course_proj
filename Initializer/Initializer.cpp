#include "Initializer.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <format>
#include <memory>
#include <ranges>
#include <sstream>
#include <string_view>
#include <utility>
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

#include <quazip/quazip.h>
#include <quazip/quazipfile.h>

#include "OrderStorage.h"
#include "Admin.h"
#include "Article.h"
#include "Author.h"
#include "Book.h"
#include "Client.h"
#include "CustomItem.h"
#include "FileManager.h"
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
    constexpr int kMinBookPages = 49;
    constexpr double kCharsPerAuthorSheet = 40000.0;
    constexpr double kCharsPerPage = 1800.0;
    constexpr double kApproxCharsPerWord = 6.0;
    constexpr double kWordsPerMinute = 200.0;

    struct SeedAccount {
        std::string role;
        std::string login;
        std::string secret;
        std::string name;
        std::string firstName;
        std::string lastName;
        std::string extra;
    };

    std::string trimLine(std::string_view line) {
        return QString::fromUtf8(line.data(), static_cast<int>(line.size())).trimmed().toStdString();
    }

    QString seedConfigPath() {
        return QDir(FileManager::getDataDirPath()).filePath(QStringLiteral("seed_accounts.cfg"));
    }

    std::vector<SeedAccount> loadSeedAccounts() {
        std::vector<SeedAccount> accounts;
        QFile file(seedConfigPath());
        if (!file.exists() || !file.open(QIODevice::ReadOnly | QIODevice::Text)) { return accounts; }

        while (!file.atEnd()) {
            const QString line = QString::fromUtf8(file.readLine()).trimmed();
            if (line.isEmpty() || line.startsWith(QChar('#'))) { continue; }
            const QStringList parts = line.split(QChar('|'));
            if (parts.size() >= 6) {
                accounts.push_back(SeedAccount{
                    parts[0].trimmed().toStdString(),
                    parts[1].trimmed().toStdString(),
                    parts[2].trimmed().toStdString(),
                    parts[3].trimmed().toStdString(),
                    parts[4].trimmed().toStdString(),
                    parts[5].trimmed().toStdString(),
                    parts.size() > 6 ? parts[6].trimmed().toStdString() : std::string{}
                });
            }
        }
        return accounts;
    }

    std::string resolveEnvOrFallback(const char *envName, std::string_view fallback) {
        if (const char *val = std::getenv(envName); val != nullptr && *val != '\0') { return std::string(val); }
        return std::string(fallback);
    }

    std::string extractDocxText(const QString &qpath, std::string &statusNote) {
        QuaZip zip(qpath);
        if (!zip.open(QuaZip::mdUnzip)) {
            statusNote = "DOCX пока недоступен";
            return {};
        }

        if (!zip.setCurrentFile(QStringLiteral("word/document.xml"))) {
            zip.close();
            statusNote = "DOCX: в архиве отсутствует word/document.xml";
            return {};
        }

        QuaZipFile entry(&zip);
        if (!entry.open(QIODevice::ReadOnly)) {
            zip.close();
            statusNote = "DOCX: не удалось прочитать word/document.xml";
            return {};
        }

        const QByteArray docXml = entry.readAll();
        entry.close();
        zip.close();

        if (docXml.isEmpty()) {
            statusNote = "DOCX: в архиве отсутствует word/document.xml";
            return {};
        }

        QTextDocument doc;
        doc.setHtml(QString::fromUtf8(docXml));
        statusNote = "DOCX";
        return doc.toPlainText().toStdString();
    }

    std::string runToolOutput(const QString &program, const QStringList &args, int timeoutMs = kProcessFinishTimeoutMs) {
        QProcess proc;
        proc.start(program, args);
        if (!proc.waitForStarted(kProcessStartTimeoutMs)) { return {}; }
        if (!proc.waitForFinished(timeoutMs)) {
            proc.kill();
            return {};
        }
        if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) { return {}; }
        return proc.readAllStandardOutput().toStdString();
    }

    std::string extractPdfText(const QString &qpath, std::string &statusNote) {
        if (!QStandardPaths::findExecutable(QStringLiteral("pdftotext")).isEmpty()) {
            if (const auto out = runToolOutput(
                    QStringLiteral("pdftotext"),
                    {QStringLiteral("-enc"), QStringLiteral("UTF-8"), QStringLiteral("-layout"), qpath, QStringLiteral("-")});
                !out.empty()) {
                statusNote = "PDF (pdftotext)";
                return out;
            }
        }

        if (!QStandardPaths::findExecutable(QStringLiteral("mutool")).isEmpty()) {
            if (const auto out = runToolOutput(
                    QStringLiteral("mutool"),
                    {QStringLiteral("draw"), QStringLiteral("-F"), QStringLiteral("txt"), QStringLiteral("-o"), QStringLiteral("-"), qpath});
                !out.empty()) {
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
        if (const auto encoding = QStringConverter::encodingForData(raw); encoding.has_value()) {
            QStringDecoder decoder(*encoding);
            if (const QString decoded = decoder.decode(raw); !decoder.hasError()) {
                if (const char *encName = QStringConverter::nameForEncoding(*encoding); encName != nullptr) {
                    statusNote = encName;
                }
                return decoded;
            }
        }

        if (const QString utf8Text = QString::fromUtf8(raw); !utf8Text.contains(QChar::ReplacementCharacter)) {
            statusNote = "UTF-8";
            return utf8Text;
        }

        statusNote = "local 8-bit";
        return QString::fromLocal8Bit(raw);
    }

    std::vector<std::string> collectNonEmptyLines(std::string_view rawText) {
        std::vector<std::string> lines;
        std::istringstream iss{std::string(rawText)};
        std::string line;
        while (std::getline(iss, line)) {
            if (const auto trimmed = trimLine(line); !trimmed.empty()) {
                lines.push_back(trimmed);
            }
        }
        return lines;
    }

    void fillDraftTitleAndAuthor(ManuscriptDraft &draft, const std::vector<std::string> &lines, std::string_view fallbackTitle, std::size_t &bodyStart) {
        if (fallbackTitle.empty()) {
            draft.title = !lines.empty() ? lines.front().substr(0, kMaxTitleLen) : "Рукопись без названия";
            if (!lines.empty()) { bodyStart = 1; }
        }
        else { draft.title = std::string(fallbackTitle); }

        if (bodyStart >= lines.size()) { return; }

        const QString candidate = QString::fromStdString(lines[bodyStart]).trimmed();
        const QString lower = candidate.toLower();
        if (lower.startsWith(QStringLiteral("автор:")) || lower.startsWith(QStringLiteral("author:"))) {
            if (const int colonPos = candidate.indexOf(QChar(':')); colonPos >= 0) { draft.authorName = candidate.mid(colonPos + 1).trimmed().toStdString(); }
            bodyStart += 1;
        }
    }

    void fillDraftAnnotation(ManuscriptDraft &draft, const std::vector<std::string> &lines, std::size_t bodyStart) {
        const auto it = std::find_if(
            lines.begin() + static_cast<std::ptrdiff_t>(bodyStart),
            lines.end(),
            [](const std::string &line) { return line.size() >= kMinAnnotationLen; });
        if (it != lines.end()) { draft.annotation = it->substr(0, kMaxAnnotationLen); }
    }

    void fillDraftMetrics(ManuscriptDraft &draft, std::size_t totalChars) {
        const auto charsDouble = static_cast<double>(totalChars);
        draft.authorSheets = charsDouble / kCharsPerAuthorSheet;
        const int pagesFromChars = static_cast<int>(std::ceil(charsDouble / kCharsPerPage));
        draft.estimatedPages = std::max(kMinDraftPages, pagesFromChars);

        const double approxWords = charsDouble / kApproxCharsPerWord;
        draft.readingMinutes = std::max(
            kMinReadingMinutes,
            static_cast<int>(std::llround(approxWords / kWordsPerMinute)));

        const Book tempBook(draft.title, "Рукопись", draft.estimatedPages, kDefaultDraftYear, nullptr, nullptr);
        draft.recommendedPrice = tempBook.calculatePrice();
    }

    Admin *ensureChiefAdmin(Publisher &publisher, UserStorage &userStorage, const std::vector<SeedAccount> &seeds) {
        const auto &admins = publisher.getAdmins();
        const auto existingIt = std::ranges::find_if(admins, [](const Admin *a) { return a != nullptr && a->isChief(); });
        if (existingIt != admins.end()) { return *existingIt; }

        const auto seedIt = std::ranges::find_if(seeds, [](const SeedAccount &s) { return s.role == "admin" && !s.login.empty() && !s.secret.empty(); });

        const std::string chiefLogin = (seedIt != seeds.end()) ? seedIt->login : resolveEnvOrFallback("PUB_CHIEF_LOGIN", "chief_admin");
        const std::string chiefSecret = (seedIt != seeds.end()) ? seedIt->secret : resolveEnvOrFallback("PUB_CHIEF_PASS", "change_me_on_first_run");

        auto adminPtr = std::make_unique<Admin>(
            seedIt != seeds.end() && !seedIt->name.empty() ? seedIt->name : "Алексей",
            seedIt != seeds.end() && !seedIt->firstName.empty() ? seedIt->firstName : "Смирнов",
            seedIt != seeds.end() && !seedIt->lastName.empty() ? seedIt->lastName : "Сергеевич",
            "admin@pub.by",
            "+375291112233",
            Admin::AdminRole::Chief);
        adminPtr->setAuth(chiefLogin, chiefSecret);
        IdGenerator::generate(adminPtr.get());

        Admin *rawAdmin = adminPtr.get();
        publisher.registerAdmin(adminPtr.release());

        StoredUser chiefRecord;
        chiefRecord.role = Publisher::AccountRole::Admin;
        chiefRecord.adminRole = Admin::AdminRole::Chief;
        chiefRecord.login = chiefLogin;
        chiefRecord.password = chiefSecret;
        chiefRecord.displayName = rawAdmin->getName();
        chiefRecord.firstName = rawAdmin->getFirstName();
        chiefRecord.lastName = rawAdmin->getLastName();
        userStorage.saveUser(chiefRecord);
        return rawAdmin;
    }

    Client *ensureDemoClient(Publisher &publisher, const std::vector<SeedAccount> &seeds) {
        const auto seedIt = std::ranges::find_if(seeds, [](const SeedAccount &s) { return s.role == "client" && !s.login.empty() && !s.secret.empty(); });
        if (seedIt == seeds.end()) { return nullptr; }
        if (publisher.isLoginTaken(seedIt->login)) { return dynamic_cast<Client *>(publisher.findPersonByLogin(seedIt->login, seedIt->secret)); }

        auto clientPtr = std::make_unique<Client>(
            seedIt->name,
            seedIt->firstName,
            seedIt->lastName,
            "ivan@mail.by",
            "+375294445566",
            seedIt->extra.empty() ? "Минск" : seedIt->extra,
            kInitialClientBalance);
        clientPtr->setAuth(seedIt->login, seedIt->secret);
        IdGenerator::generate(clientPtr.get());

        Client *rawClient = clientPtr.get();
        publisher.registerClient(clientPtr.release());
        return rawClient;
    }

    Author *ensureDemoAuthor(Publisher &publisher, const std::vector<SeedAccount> &seeds) {
        const auto seedIt = std::ranges::find_if(seeds, [](const SeedAccount &s) { return s.role == "author" && !s.login.empty() && !s.secret.empty(); });
        if (seedIt == seeds.end()) { return nullptr; }
        if (publisher.isLoginTaken(seedIt->login)) { return dynamic_cast<Author *>(publisher.findPersonByLogin(seedIt->login, seedIt->secret)); }

        auto authorPtr = std::make_unique<Author>(
            seedIt->name,
            seedIt->firstName,
            seedIt->lastName,
            "petr@mail.by",
            "+375297778899",
            seedIt->extra.empty() ? "Автор художественной и технической литературы" : seedIt->extra);
        authorPtr->setAuth(seedIt->login, seedIt->secret);
        IdGenerator::generate(authorPtr.get());

        Author *rawAuthor = authorPtr.get();
        publisher.registerAuthor(authorPtr.release());
        return rawAuthor;
    }

    template <typename ItemT>
    ItemT *publishOwnedItem(Publisher &publisher, std::unique_ptr<ItemT> itemPtr, Author *author) {
        IdGenerator::generate(itemPtr.get());
        ItemT *raw = itemPtr.get();
        publisher.publish(itemPtr.release());
        if (author != nullptr) { author->addWork(raw); }
        return raw;
    }

}

Initializer::Initializer(Publisher &pub)
    : publisher(pub) {}

void Initializer::initData() {
    using enum PageFormat;

    IdGenerator::generate(publisher);
    UserStorage userStorage;
    userStorage.loadUsers(publisher);

    const std::vector<SeedAccount> seeds = loadSeedAccounts();
    ensureChiefAdmin(publisher, userStorage, seeds);
    Client *client = ensureDemoClient(publisher, seeds);
    Author *author = ensureDemoAuthor(publisher, seeds);

    auto *demoBook = publishOwnedItem(
        publisher,
        std::make_unique<Book>("Основы C++", "Программирование", 320, 2026, author, &publisher),
        author);
    publishOwnedItem(
        publisher,
        std::make_unique<Article>("Виджеты Qt на практике", "Разработка ПО", 24, 2026, author, 1),
        author);
    auto *demoMag = publishOwnedItem<Magazine>(
        publisher,
        std::make_unique<Magazine>("Технический вестник", "Разработка ПО", 64, 2026, 12, &publisher),
        nullptr);
    auto *demoCustom = publishOwnedItem<CustomItem>(
        publisher,
        std::make_unique<CustomItem>(
            "Информационная брошюра питомника растений", "Индивидуальный", 16, 2026, true, true, "Глянцевая обложка", A5),
        nullptr);

    publishOwnedItem(
        publisher,
        std::make_unique<Book>("Преступление и наказание", "Худ. лит./Классика", 672, 1866, author, &publisher),
        author);
    publishOwnedItem(
        publisher,
        std::make_unique<Book>("451° по Фаренгейту", "Худ. лит./Фантастика", 256, 1953, author, &publisher),
        author);
    publishOwnedItem(
        publisher,
        std::make_unique<Book>("Пикник на обочине", "Худ. лит./Фантастика", 224, 1972, author, &publisher),
        author);
    publishOwnedItem(
        publisher,
        std::make_unique<Article>("Теория кино", "Кинематограф", 48, 2024, author, 7),
        author);
    publishOwnedItem<Magazine>(
        publisher,
        std::make_unique<Magazine>("1000 сканвордов", "Досуг", 50, 2025, 4, &publisher),
        nullptr);
    publishOwnedItem<Magazine>(
        publisher,
        std::make_unique<Magazine>("Иностранная литература", "Худ. лит. / Журнал", 256, 2025, 7, &publisher),
        nullptr);

    WorkStorage workStorage;
    workStorage.loadWorks(publisher);

    OrderStorage orderStorage;
    const bool hadSavedOrders = !orderStorage.loadAllOrders().empty();
    orderStorage.loadOrders(publisher);

    if (!hadSavedOrders && client != nullptr) {
        publisher.createClientOrder(client, demoBook->getId(), {2026, 12, 15}, {2026, 11, 25});
        publisher.createClientOrder(client, demoMag->getId(), {2026, 12, 20}, {2026, 11, 26});
        publisher.createClientOrder(client, demoCustom->getId(), {2026, 12, 25}, {2026, 11, 27});
        orderStorage.syncFromPublisher(publisher);
    }
}

std::string Initializer::readFileText(const std::string &filePath, std::string &statusNote) {
    statusNote.clear();
    if (filePath.empty()) { throw InvalidDataException("file path is empty"); }

    const QString qpath = QString::fromStdString(filePath);
    QFile file(qpath);
    if (!file.exists()) { throw NotFoundException(std::format("file not found: {}", filePath)); }
    if (!file.open(QIODevice::ReadOnly)) {
        statusNote = std::format("Не удалось открыть файл: {}", file.errorString().toStdString());
        return {};
    }

    const QByteArray raw = file.readAll();
    file.close();
    if (raw.isEmpty()) {
        statusNote = "Файл пуст";
        return {};
    }

    const QString lower = qpath.toLower();
    if (lower.endsWith(QStringLiteral(".docx"))) { return extractDocxText(qpath, statusNote); }
    if (lower.endsWith(QStringLiteral(".doc"))) {
        statusNote = ".doc не поддерживается. Сохраните файл как .docx.";
        return {};
    }
    if (lower.endsWith(QStringLiteral(".pdf"))) { return extractPdfText(qpath, statusNote); }
    if (lower.endsWith(QStringLiteral(".rtf"))) {
        statusNote = "RTF";
        return extractRtfText(raw);
    }

    std::string encNote;
    QString text = decodePlainText(raw, encNote);
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QChar('\r'), QChar('\n'));
    statusNote = std::format("TXT ({})", encNote);
    return text.toStdString();
}

ManuscriptDraft Initializer::parseManuscript(const std::string &rawText, const std::string &fallbackTitle) {
    ManuscriptDraft draft;
    const std::vector<std::string> lines = collectNonEmptyLines(rawText);

    std::size_t bodyStart = 0;
    fillDraftTitleAndAuthor(draft, lines, fallbackTitle, bodyStart);
    fillDraftAnnotation(draft, lines, bodyStart);
    fillDraftMetrics(draft, rawText.size());
    return draft;
}
