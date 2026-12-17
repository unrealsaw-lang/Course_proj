#pragma once

#include <string>

class Publisher;

struct ManuscriptDraft {
    std::string title;
    std::string authorName;
    std::string annotation;
    int estimatedPages = 16;
    int readingMinutes = 1;
    double authorSheets = 0.0;
    double recommendedPrice = 0.0;
};

class Initializer {
public:
    explicit Initializer(Publisher &pub);

    void initData();

    static std::string readFileText(const std::string &filePath, std::string &statusNote);
    static ManuscriptDraft parseManuscript(const std::string &rawText,
                                           const std::string &fallbackTitle = {});

private:
    Publisher &publisher;
};
