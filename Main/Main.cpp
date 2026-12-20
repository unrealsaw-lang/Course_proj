#include <QApplication>
#include <QEvent>
#include <QIcon>
#include <QObject>
#include <QWidget>

#include "FileManager.h"
#include "Initializer.h"
#include "Publisher.h"
#include "Ui/LoginPage.h"

int main(int argc, char *argv[]) {
    QApplication::setHighDpiScaleFactorRoundingPolicy(
        Qt::HighDpiScaleFactorRoundingPolicy::PassThrough
        );

    QApplication app(argc, argv);

    FileManager::logLifecycle("Запуск программы");
    app.setWindowIcon(QIcon());

    static Publisher publisher("Гл. издательство", "Минск", "Беларусь");
    Initializer init(publisher);
    init.initData();

    auto *loginWindow = new login(publisher);
    loginWindow->setAttribute(Qt::WA_DeleteOnClose);
    loginWindow->show();

    const int rc = app.exec();
    FileManager::logLifecycle("Завершение программы");
    return rc;
}
