#pragma once

#include <functional>

#include <QList>
#include <QMainWindow>
#include <QMap>
#include <QString>

#include "Attachment.h"
#include "Order.h"
#include "Publisher.h"
#include "UiService.h"

namespace Ui {
class AdminWindow;
}

class Admin;
class Item;
class Person;
class QPushButton;
class QWidget;

class AdminWindow : public QMainWindow {
    Q_OBJECT

public:
    enum class AdminTabIndex : int {
        Orders = 0,
        Catalog = 1,
        Users = 2,
        Profile = 3
    };

    explicit AdminWindow(Publisher &publisher, Admin *admin, QWidget *parent = nullptr);
    ~AdminWindow() override;

private:
    Ui::AdminWindow *ui = nullptr;
    Publisher &m_publisher;
    Admin *m_admin = nullptr;
    UiService m_uiService;

    QMap<int, QList<bool>> m_stageStates;
    QMap<int, Order *> m_rowToOrder;
    QMap<int, Item *> m_rowToCatalogItem;
    QMap<int, int> m_orderIdToNum;
    int m_nextOrderNum = 1;

    void prepareProfileCells();
    void applyRolePermissions();
    void bindSignals();
    void switchPage(int pageIndex);
    void bindNavTab(QPushButton *btn, AdminTabIndex tab, const std::function<void()> &refreshFn);

    void refreshOrders();
    void refreshCatalog(const QString &filter = QString());
    void refreshUsers();
    void refreshProfile();

    void onOrderSelectionChanged();
    void loadStagesForOrder(Order *ord);
    void saveStagesForSelectedOrder();
    void refreshAttachmentsForOrder(Order *ord);
    void openSelectedOrderAttachment();
    void completeSelectedOrder();
    void cancelOrderById(int orderId);

    void deleteCatalogItem(int itemId);
    void showAddMagazineDialog();
    void showMonthlyReportDialog();
    void toggleUserStatus(int personId);
    void showAddAdminDialog();
    void removeSubAdmin(int adminId);

    void beginProfileEdit();
    void saveProfileChanges();
    void showAccountDialog();
    void deleteCurrentAdminAccount();

    void showOrderDialog(Order *ord);
    void showItemDialog(Item *itemPtr);

    int registerOrderNum(Order *ord);
    Order *selectedOrder() const;
};
