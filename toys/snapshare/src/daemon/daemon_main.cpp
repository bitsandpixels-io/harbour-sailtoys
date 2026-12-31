#include "OverlayController.h"
#include "PhotoWatcher.h"
#include "SnapShareConstants.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QDebug>
#include <QGuiApplication>
#include <csignal>

namespace {
void handleUnixSignal(int)
{
    QGuiApplication::quit();
}
} // namespace

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("org.bitsandpixels"));
    app.setApplicationName(QStringLiteral("harbour-sailtoys-snapshare-daemon"));
    app.setQuitOnLastWindowClosed(false);

    std::signal(SIGINT, handleUnixSignal);
    std::signal(SIGTERM, handleUnixSignal);

    PhotoWatcher watcher;
    OverlayController controller(&watcher);
    if (!controller.init()) {
        qWarning() << "SnapShare daemon failed to initialize";
        return 1;
    }

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.registerService(QString::fromLatin1(SnapShare::DBUS_SERVICE))) {
        qWarning() << "Failed to register D-Bus service" << SnapShare::DBUS_SERVICE
                   << bus.lastError().message();
        return 1;
    }
    if (!bus.registerObject(QString::fromLatin1(SnapShare::DBUS_PATH),
                            &controller,
                            QDBusConnection::ExportAllSlots
                                | QDBusConnection::ExportAllSignals
                                | QDBusConnection::ExportAllProperties)) {
        qWarning() << "Failed to register D-Bus object" << SnapShare::DBUS_PATH;
        return 1;
    }
    if (!bus.registerObject(QStringLiteral("/share/snapshare"),
                            controller.shareReceiver(),
                            QDBusConnection::ExportAllSlots)) {
        qWarning() << "Failed to register Sailfish.Share receiver at /share/snapshare";
        return 1;
    }

    qInfo() << "harbour-sailtoys-snapshare-daemon watching:" << watcher.watchedDirectories();
    return app.exec();
}
