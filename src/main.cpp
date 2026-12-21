#include "ui/main_window.h"
#include <QApplication>

int main(int argc, char** argv)
{
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);

    QApplication app(argc, argv);
    app.setOrganizationName("MatrixCalc");
    app.setApplicationName("MatrixCalc");
    app.setStyle("Fusion");

    MainWindow window;
    window.show();
    return app.exec();
}
