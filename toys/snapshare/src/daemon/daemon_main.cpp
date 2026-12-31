#include "OverlayController.h"
#include "PhotoWatcher.h"
#include "SnapShareConstants.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QDebug>
#include <QGuiApplication>
#include <QSocketNotifier>
#include <cerrno>
#include <csignal>
#include <sys/socket.h>
#include <unistd.h>

namespace {
volatile sig_atomic_t g_sigWriteFd = -1;

void handleUnixSignal(int)
{
    const int savedErrno = errno;
    const int fd = static_cast<int>(g_sigWriteFd);
    if (fd >= 0) {
        const char sigByte = 1;
        const ssize_t ignored = ::write(fd, &sigByte, sizeof(sigByte));
        Q_UNUSED(ignored);
    }
    errno = savedErrno;
}

struct SignalPipeGuard {
    int fds[2] = { -1, -1 };
    QSocketNotifier *notifier = nullptr;

    ~SignalPipeGuard()
    {
        std::signal(SIGINT, SIG_DFL);
        std::signal(SIGTERM, SIG_DFL);
        g_sigWriteFd = -1;
        if (notifier) {
            notifier->setEnabled(false);
        }
        if (fds[0] >= 0) {
            ::close(fds[0]);
            fds[0] = -1;
        }
        if (fds[1] >= 0) {
            ::close(fds[1]);
            fds[1] = -1;
        }
    }
};
} // namespace

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("org.bitsandpixels"));
    app.setApplicationName(QStringLiteral("harbour-sailtoys-snapshare-daemon"));
    app.setQuitOnLastWindowClosed(false);

    SignalPipeGuard sigGuard;
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, sigGuard.fds) == 0) {
        g_sigWriteFd = static_cast<sig_atomic_t>(sigGuard.fds[0]);
        sigGuard.notifier = new QSocketNotifier(sigGuard.fds[1], QSocketNotifier::Read, &app);
        QObject::connect(sigGuard.notifier, &QSocketNotifier::activated, &app, [&sigGuard]() {
            sigGuard.notifier->setEnabled(false);
            char buf[16];
            while (::read(sigGuard.fds[1], buf, sizeof(buf)) > 0) {
            }
            QGuiApplication::quit();
        });
        std::signal(SIGINT, handleUnixSignal);
        std::signal(SIGTERM, handleUnixSignal);
    }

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
