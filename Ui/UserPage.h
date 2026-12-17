#pragma once

#include <QDate>
#include <QList>
#include <QMainWindow>
#include <QMap>
#include <QString>

#include "Attachment.h"
#include "Client.h"
#include "Order.h"
#include "Person.h"
#include "Publisher.h"

namespace Ui {
class MainWindow;
}

class Item;
class QPushButton;
class QWidget;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(Publisher &publisher, Client *client, QWidget *parent = nullptr);
    ~MainWindow() override;

private:
    Ui::MainWindow *ui = nullptr;
    Publisher &m_publisher;
    Person *m_currentUser = nullptr;

    QList<QPushButton *> m_navTabs;
    QList<Attachment> m_pendingAttachments;
    QDate m_selectedDeadline = QDate::currentDate().addDays(7);

    int m_nextOrderNumber = 1;
    QMap<int, int> m_orderIdToNumber;
    QMap<int, Order *> m_numberToOrder;
    QMap<int, Item *> m_rowToItem;

    void prepareProfileCells();
    void bindSignals();
    void switchTab(int index, QWidget *page);
    void updateTabStates(int activeIndex);

    void showOrderDialog();
    void placeCatalogOrder(Item *itemPtr, int quantity, QWidget *parentWidget = nullptr);
    void cancelOrderById(int orderId);
    void showItemDialog(Item *itemPtr, int initialQuantity = 1);
    void showOrderDialogInfo(Order *orderPtr);
    void showAccountDialog();

    void refreshBalance();
    void depositToBalance();
    void withdrawBalance();
    void refreshCatalog(const QString &filter = QString());
    void refreshProfile();
    void beginProfileEdit();
    void saveProfileChanges();
    void deleteCurrentAccount();
    void refreshOrders();

    void registerOrderNumber(Order *orderPtr);
    int selectedOrderNumber() const;

    static bool confirmAction(QWidget *parent, const QString &title, const QString &text);
    static QString formatItemInfo(const Item *itemPtr);
    static QString formatDate(const Date &d);
    static QString statusLabel(OrderStatus st);
    static QString itemTypeLabel(const Item *itemPtr);
};
