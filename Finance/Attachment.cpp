#include "Attachment.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUrl>
#include <QUuid>

#include "InvalidDataException.h"
#include "NotFoundException.h"

void AttachmentManager::validateFile(const QString &filePath, int currentCount) {
    if (currentCount >= MAX_FILES) {
        throw InvalidDataException("превышен лимит прикреплённых файлов");
    }
    if (filePath.trimmed().isEmpty()) {
        throw InvalidDataException("путь к файлу пуст");
    }

    const QFileInfo info(filePath);
    if (!info.exists() || !info.isFile()) {
        throw NotFoundException("файл не найден: " + filePath.toStdString());
    }
    if (info.size() <= 0) {
        throw InvalidDataException("нельзя прикрепить пустой файл");
    }
    if (info.size() > MAX_FILE_BYTES) {
        throw InvalidDataException("размер файла превышает 10 МБ");
    }
}

Attachment AttachmentManager::copyToStorage(const QString &sourcePath,
                                            const QString &storageRoot) {
    QDir dir(storageRoot);
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        throw InvalidDataException("не удалось создать директорию для вложений");
    }

    const QFileInfo srcInfo(sourcePath);
    const QString uniqueName = QUuid::createUuid().toString(QUuid::WithoutBraces)
                               + QStringLiteral("_")
                               + srcInfo.fileName();
    const QString destPath = dir.filePath(uniqueName);

    if (!QFile::copy(sourcePath, destPath)) {
        throw InvalidDataException("не удалось скопировать файл в хранилище");
    }

    Attachment result;
    result.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    result.originalName = srcInfo.fileName();
    result.storedPath = QFileInfo(destPath).absoluteFilePath();
    result.sizeBytes = srcInfo.size();
    return result;
}

void AttachmentManager::openFile(const QString &storedPath) {
    const QFileInfo info(storedPath);
    if (!info.exists() || !info.isFile()) {
        throw NotFoundException("файл вложения не найден на диске");
    }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(info.absoluteFilePath()))) {
        throw InvalidDataException("не удалось открыть файл стандартным приложением");
    }
}

QString AttachmentManager::formatSize(qint64 bytes) {
    if (bytes < 1024) {
        return QStringLiteral("%1 Б").arg(bytes);
    }
    if (bytes < 1024 * 1024) {
        const double kb = static_cast<double>(bytes) / 1024.0;
        return QStringLiteral("%1 КБ").arg(kb, 0, 'f', 1);
    }
    const double mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
    return QStringLiteral("%1 МБ").arg(mb, 0, 'f', 2);
}