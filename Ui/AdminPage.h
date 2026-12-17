#pragma once

#include <QList>
#include <QMainWindow>
#include <QMap>
#include <QString>

#include "Attachment.h"
#include "Order.h"
#include "Publisher.h"

namespace Ui {
class AdminWindow;
}

class Admin;
class Item;
class Person;
class QWidget;

class AdminWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit AdminWindow(Publisher &publisher, Admin *admin, QWidget *parent = nullptr);
    ~AdminWindow() override;

private:
    Ui::AdminWindow *ui = nullptr;
    Publisher &m_publisher;
    Admin *m_admin = nullptr;

    int m_nextOrderNum = 1;
    QMap<int, int> m_orderNumMap;
    QMap<int, Order *> m_numToOrderMap;

    int m_nextPersonNum = 1;
    QMap<int, int> m_personNumMap;
    QMap<int, QList<bool>> m_stageStates;

    void prepareProfileCells();
    void applyRolePermissions();
    void bindSignals();
    void switchPage(int pageIndex);

    void refreshOrders();
    void refreshCatalog(const QString &filter = QString());
    void refreshUsers();
    void refreshProfile();

    void loadStages();
    void saveStages(int orderId);
    void openSelectedOrderAttachment();
    void completeSelectedOrder();
    void cancelOrderById(int orderId);

    void deleteCatalogItem(int itemId);
    void updateCatalogItemPrice(int itemId, double price);
    void showAddMagazineDialog();
    void showMonthlyReportDialog();
    void toggleUserStatus(int personId);
    void showAddAdminDialog();
    void removeSubAdmin(int adminId);

    void beginProfileEdit();
    void saveProfileChanges();
    void deleteCurrentAdminAccount();

    void showOrderDialog(Order *ord);
    void showItemDialog(Item *itemPtr);
    void showAccountDialog();

    void registerOrderNum(Order *ord);
    int registerPersonNum(Person *p);
    Order *selectedOrder() const;

    static bool confirmAction(QWidget *parent, const QString &title, const QString &text);
    static QString formatDate(const Date &d);
    static QString formatItemInfo(const Item *itemPtr);
    static QString statusLabel(OrderStatus st);
    static QString itemTypeLabel(const Item *itemPtr);
};