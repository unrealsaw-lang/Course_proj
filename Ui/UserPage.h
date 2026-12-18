#pragma once

#include <QList>
#include <QMainWindow>
#include <QMap>
#include <QString>

#include "Ui/UiService.h"

class Client;
class Item;
class Order;
class Person;
class Publisher;
class QPushButton;

namespace Ui {
class MainWindow;
}

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(Publisher &publisher, Client *client, QWidget *parent = nullptr);
    ~MainWindow() override;

private:
    void prepareProfileCells();
    void updateTabStates(int activeIndex);
    void switchTab(int index, QWidget *page);
    void bindSignals();

    void cancelOrderById(int orderId);
    void depositToBalance();
    void withdrawBalance();
    void beginProfileEdit();
    void saveProfileChanges();
    void deleteCurrentAccount();

    void showOrderDialog();
    void placeCatalogOrder(Item *itemPtr, int quantity, QWidget *parentWidget = nullptr);
    void showItemDialog(Item *itemPtr, int initialQuantity);
    void showAccountDialog();
    void showOrderDialogInfo(Order *orderPtr);

    void refreshBalance();
    void refreshCatalog(const QString &filter = QString());
    void refreshProfile();
    void refreshOrders();

    [[nodiscard]] Order *orderFromRow(int row) const;
    [[nodiscard]] Order *selectedOrder() const;
    [[nodiscard]] Order *findOrderById(int orderId) const;

    Ui::MainWindow *ui = nullptr;
    Publisher &m_publisher;
    Person *m_currentUser = nullptr;
    UiService m_uiService;

    QList<QPushButton *> m_navTabs;
    QMap<int, Item *> m_rowToItem;
};
