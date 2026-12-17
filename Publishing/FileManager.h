#pragma once

#include <string>
#include <QString>

class Publisher;

class FileManager {
public:
    FileManager() = delete;

    static void ensureDataDirExists();
    static QString getDataDirPath();

    static void setLogFilePath(const std::string &path);
    static std::string getLogFilePath();

    static void logLifecycle(const std::string &eventText);
    static void logInfo(const std::string &category, const std::string &message);
    static void logException(const std::string &context, const std::string &errorMessage);

    static int generateMonthlySalesPdfReport(const Publisher &publisher,
                                             int year,
                                             int month,
                                             const QString &pdfFilePath,
                                             double &outTotalRevenue);

private:
    static void appendLogLine(const std::string &level,
                              const std::string &category,
                              const std::string &message);

    static std::string s_logFilePath;
};