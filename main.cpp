#include <QApplication>
#include <QFont>
#include <QIcon>

#include "managerwindow.h"

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("CGAMultiManager"));
    app.setOrganizationName(QStringLiteral("CGA"));

    QFont f = app.font();
#ifdef Q_OS_WIN
    f.setFamily(QStringLiteral("Microsoft YaHei"));
#endif
    f.setPointSize(9);
    app.setFont(f);

    ManagerWindow w;
    w.show();

    return app.exec();
}
