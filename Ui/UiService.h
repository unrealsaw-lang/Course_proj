#pragma once

#include <vector>

#include <QString>
#include <QWidget>

#include "Attachment.h"
#include "Item.h"
#include "Order.h"

class QListWidget;
class Publisher;

class UiService {
public:
    explicit UiService(Publisher &publisher) noexcept;
    virtual ~UiService() = default;

    Publisher &publisher() noexcept { return m_publisher; }
    const Publisher &publisher() const noexcept { return m_publisher; }

    virtual bool confirmAction(QWidget *parent, const QString &title, const QString &text) const;
    virtual void showError(QWidget *parent, const QString &title, const QString &message) const;
    virtual void showInfo(QWidget *parent, const QString &title, const QString &message) const;

    virtual QString formatDate(const Date &d) const;
    virtual QString itemTypeLabel(const Item *itemPtr) const;
    virtual QString orderStatusLabel(OrderStatus status) const;
    virtual QString formatItemSummary(const Item *itemPtr, bool includePrice = true) const;

    void populateAttachmentsList(QListWidget *listWidget,
                                 const std::vector<AttachedFile> &files,
                                 const QString &emptyPlaceholder = QString()) const;
    void openAttachmentFromList(QWidget *parent, QListWidget *listWidget) const;
    void switchToLoginWindow(QWidget *currentWindow) const;

private:
    Publisher &m_publisher;
};
