#ifdef QT_QML_DEBUG
#include <QtQuick>
#endif

#include <sailfishapp.h>

#include <QCoreApplication>
#include <QGuiApplication>
#include <QQmlContext>
#include <QQuickView>
#include <QTimer>
#include <memory>

#include "AppVersion.h"
#include "ServiceModel.h"
#include "SystemdUserManager.h"

int main(int argc, char *argv[])
{
    QCoreApplication::setOrganizationName(QStringLiteral("harbour-sailtoys"));
    QCoreApplication::setApplicationName(QStringLiteral("harbour-sailtoys"));
    QCoreApplication::setApplicationVersion(QStringLiteral(APP_VERSION));

    qmlRegisterUncreatableType<ServiceModel>(
        "harbour.sailtoys", 1, 0, "ServiceModel",
        QStringLiteral("Owned by SystemdUserManager"));
    qmlRegisterUncreatableType<SystemdUserManager>(
        "harbour.sailtoys", 1, 0, "SystemdUserManager",
        QStringLiteral("Singleton context property"));

    std::unique_ptr<QGuiApplication> app(SailfishApp::application(argc, argv));

    SystemdUserManager manager;
    std::unique_ptr<QQuickView> view(SailfishApp::createView());

    view->rootContext()->setContextProperty(QStringLiteral("systemdManager"), &manager);
    view->setSource(SailfishApp::pathToMainQml());
    view->show();

    QTimer::singleShot(0, &manager, &SystemdUserManager::refresh);

    return app->exec();
}
