#pragma once

#include <QList>
#include <QMainWindow>
#include <QString>

#include "Attachment.h"
#include "Author.h"
#include "EbookImporter.h"
#include "Publisher.h"
#include "UiService.h"

namespace Ui { class AuthorWindow; }

class Item;
class QWidget;

class AuthorWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit AuthorWindow(Publisher &publisher, Author *author, QWidget *parent = nullptr);
    ~AuthorWindow() override;

private:
    Ui::AuthorWindow *ui;
    Publisher &m_publisher;
    Author *m_author;
    EbookImporter m_importer;
    UiService m_uiService;
    QList<Attachment> m_pendingAttachments;

    void prepareProfileCells();
    void bindSignals();
    void switchPage(int pageIndex);

    void showPublishDialog();
    void showWorkDialog(Item *itemPtr);
    void showAccountDialog();

    void refreshWorks(const QString &filter = QString());
    void refreshProfile();
    void beginProfileEdit();
    void saveProfileChanges();
    void deleteCurrentAuthorAccount();

    static bool confirmAction(QWidget *parent, const QString &title, const QString &text);
    static QString formatWorkInfo(const Item *itemPtr);

    QString currentSearchFilter() const;
    void openLoginAndClose();
};
