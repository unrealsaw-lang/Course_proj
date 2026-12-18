#include "Storage.h"

#include <cstddef>

#include <QDir>

#include "FileManager.h"

std::string Storage::resolveDataFilePath(std::string_view fileName) {
    const QString dirPath = FileManager::getDataDirPath();
    QDir dir(dirPath);
    if (!dir.exists()) {
        (void)dir.mkpath(QStringLiteral("."));
    }
    return dir.filePath(QString::fromUtf8(fileName.data(), static_cast<int>(fileName.size()))).toStdString();
}

void Storage::logStorageError(std::string_view tag, std::string_view message) {
    FileManager::logInfo(std::string(tag), std::format("[ERROR] {}", message));
}

QJsonArray Storage::attachmentsToJson(const std::vector<AttachedFile> &files) {
    QJsonArray arr;
    for (const AttachedFile &f : files) {
        QJsonObject obj;
        obj[QStringLiteral("fileName")] = QString::fromStdString(f.fileName);
        obj[QStringLiteral("filePath")] = QString::fromStdString(f.filePath);
        obj[QStringLiteral("sizeBytes")] = static_cast<qint64>(f.sizeBytes);
        arr.append(obj);
    }
    return arr;
}

std::vector<AttachedFile> Storage::attachmentsFromJson(const QJsonObject &obj) {
    std::vector<AttachedFile> result;
    const QJsonArray arr = obj.value(QStringLiteral("attachments")).toArray();
    result.reserve(static_cast<std::size_t>(arr.size()));
    for (const QJsonValue &val : arr) {
        if (!val.isObject()) {
            continue;
        }
        const QJsonObject fObj = val.toObject();
        const std::string fileName = fObj.value(QStringLiteral("fileName")).toString().toStdString();
        const std::string filePath = fObj.value(QStringLiteral("filePath")).toString().toStdString();
        const long long sizeBytes = static_cast<long long>(fObj.value(QStringLiteral("sizeBytes")).toDouble(0.0));
        if (!fileName.empty() && !filePath.empty() && sizeBytes > 0) {
            result.push_back(AttachedFile{fileName, filePath, sizeBytes});
        }
    }
    return result;
}
