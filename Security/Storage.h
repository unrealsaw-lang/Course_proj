#pragma once

#include <algorithm>
#include <format>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QString>

#include "Attachment.h"

class Storage {
public:
    virtual ~Storage() = default;

    static std::string resolveDataFilePath(std::string_view fileName);
    static void logStorageError(std::string_view tag, std::string_view message);

    static QJsonArray attachmentsToJson(const std::vector<AttachedFile> &files);
    static std::vector<AttachedFile> attachmentsFromJson(const QJsonObject &obj);

    template <typename T, typename FromJsonFn>
    static std::vector<T> loadJsonArray(std::string_view filePath,
                                        std::string_view tag,
                                        std::string_view openErrMsg,
                                        std::string_view parseErrMsg,
                                        FromJsonFn &&fromJson,
                                        const std::function<bool(const T &)> &isValid) {
        std::vector<T> result;
        const QString path = QString::fromUtf8(filePath.data(), static_cast<int>(filePath.size()));
        QFile file(path);
        if (!file.exists()) {
            return result;
        }
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            logStorageError(tag, std::format("{} {}", openErrMsg, path.toStdString()));
            return result;
        }

        const QByteArray raw = file.readAll();
        file.close();
        if (raw.trimmed().isEmpty()) {
            return result;
        }

        QJsonParseError parseError{};
        const QJsonDocument doc = QJsonDocument::fromJson(raw, &parseError);
        if (parseError.error != QJsonParseError::NoError || !doc.isArray()) {
            logStorageError(tag, std::format("{} {}", parseErrMsg, parseError.errorString().toStdString()));
            return result;
        }

        const QJsonArray arr = doc.array();
        result.reserve(static_cast<std::size_t>(arr.size()));
        for (const QJsonValue &val : arr) {
            if (!val.isObject()) {
                continue;
            }
            T item = fromJson(val.toObject());
            if (!isValid || isValid(item)) {
                result.push_back(std::move(item));
            }
        }
        return result;
    }

    template <typename T, typename ToJsonFn>
    static bool writeJsonArray(std::string_view filePath,
                               const std::vector<T> &items,
                               ToJsonFn &&toJson,
                               std::string_view tag,
                               std::string_view openErrMsg,
                               std::string_view commitErrMsg,
                               bool logErrors = true) {
        QJsonArray arr;
        for (const T &item : items) {
            arr.append(toJson(item));
        }

        const QString path = QString::fromUtf8(filePath.data(), static_cast<int>(filePath.size()));
        QSaveFile saveFile(path);
        if (!saveFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
            if (logErrors) {
                logStorageError(tag, openErrMsg);
            }
            return false;
        }
        saveFile.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
        if (!saveFile.commit()) {
            if (logErrors) {
                logStorageError(tag, commitErrMsg);
            }
            return false;
        }
        return true;
    }

    template <typename T, typename MatchFn, typename MergeFn>
    static void upsertByKey(std::vector<T> &list,
                            const T &record,
                            MatchFn &&matchKey,
                            MergeFn &&mergeExisting) {
        const auto it = std::ranges::find_if(list, matchKey);
        if (it != list.end()) {
            *it = mergeExisting(*it, record);
            return;
        }
        list.push_back(record);
    }

    template <typename PersonPtr>
    static std::string loginOfPerson(const PersonPtr *personPtr) {
        if (personPtr != nullptr && personPtr->getAuth() != nullptr) {
            return personPtr->getAuth()->getLogin();
        }
        return {};
    }

protected:
    Storage() = default;
};
