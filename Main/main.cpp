#include <QApplication>

#include "Initializer.h"
#include "Publisher.h"
#include "Ui/LoginPage.h"

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);

    Publisher publisher("Издательский дом", "Минск", "Беларусь");
     Initializer initializer(publisher);
    initializer.initData();

     login loginWindow(publisher);
    loginWindow.show();
     return app.exec();
}
