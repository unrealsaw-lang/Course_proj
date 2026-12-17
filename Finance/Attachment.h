#pragma once

#include <QString>
#include <string>

struct AttachedFile {
    std::string fileName;
    std::string filePath;
    long long sizeBytes = 0;
};

struct Attachment {
    QString id;
    QString originalName;
    QString storedPath;
    qint64 sizeBytes = 0;
};

class AttachmentManager {
public:
    static constexpr int MAX_FILES = 5;
    static constexpr qint64 MAX_FILE_BYTES = 10LL * 1024 * 1024;

    static void validateFile(const QString &filePath, int currentCount);
    static Attachment copyToStorage(const QString &sourcePath,
                                    const QString &storageRoot = QStringLiteral("./attachments"));
    static void openFile(const QString &storedPath);
    static QString formatSize(qint64 bytes);
};