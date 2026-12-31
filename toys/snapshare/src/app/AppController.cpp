#include "AppController.h"
#include "PhotoWatcher.h"
#include "SnapShareConstants.h"

#include <QDateTime>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>

namespace {
constexpr const char *SYSTEMD_SERVICE = "org.freedesktop.systemd1";
constexpr const char *SYSTEMD_PATH = "/org/freedesktop/systemd1";
constexpr const char *SYSTEMD_MANAGER_IFACE = "org.freedesktop.systemd1.Manager";

QDBusMessage createSystemdCall(const QString &method)
{
    return QDBusMessage::createMethodCall(
        QString::fromLatin1(SYSTEMD_SERVICE),
        QString::fromLatin1(SYSTEMD_PATH),
        QString::fromLatin1(SYSTEMD_MANAGER_IFACE),
        method
    );
}

QDBusMessage createDaemonCall(const QString &method)
{
    return QDBusMessage::createMethodCall(
        QString::fromLatin1(SnapShare::DBUS_SERVICE),
        QString::fromLatin1(SnapShare::DBUS_PATH),
        QString::fromLatin1(SnapShare::DBUS_INTERFACE),
        method
    );
}
} // namespace

AppController::AppController(QObject *parent)
    : QObject(parent)
    , m_watchedDirs(QStringList{ PhotoWatcher::defaultCameraDirectory() })
    , m_statusMessage(QStringLiteral("Checking daemon..."))
{
    m_serviceWatcher = new QDBusServiceWatcher(
        QString::fromLatin1(SnapShare::DBUS_SERVICE),
        QDBusConnection::sessionBus(),
        QDBusServiceWatcher::WatchForRegistration | QDBusServiceWatcher::WatchForUnregistration,
        this
    );
    connect(m_serviceWatcher, &QDBusServiceWatcher::serviceRegistered, this, [this]() {
        if (!m_active) {
            m_dirty = true;
            return;
        }
        refresh();
    });
    connect(m_serviceWatcher, &QDBusServiceWatcher::serviceUnregistered, this, [this]() {
        m_daemonRunning = false;
        m_overlayVisible = false;
        m_watchedDirs = QStringList{ PhotoWatcher::defaultCameraDirectory() };
        m_statusMessage = QStringLiteral("Daemon stopped");
        if (!m_active) {
            m_dirty = true;
            return;
        }
        emit stateChanged();
    });

    connectDaemonSignals();
    QTimer::singleShot(0, this, &AppController::refresh);
}

bool AppController::active() const { return m_active; }

void AppController::setActive(bool active)
{
    if (m_active == active) {
        return;
    }
    m_active = active;
    emit activeChanged();
    if (m_active && m_dirty) {
        m_dirty = false;
        refresh();
    }
}

bool AppController::daemonRunning() const { return m_daemonRunning; }
bool AppController::serviceEnabled() const { return m_serviceEnabled; }
QString AppController::mode() const { return m_mode; }
bool AppController::watchScreenshots() const { return m_watchScreenshots; }
QString AppController::lastPhotoPath() const { return m_lastPhotoPath; }
QString AppController::lastMimeType() const { return m_lastMimeType; }
bool AppController::overlayVisible() const { return m_overlayVisible; }
int AppController::shareCount() const { return m_shareCount; }
QStringList AppController::watchedDirs() const { return m_watchedDirs; }
QString AppController::statusMessage() const { return m_statusMessage; }

void AppController::refresh()
{
    m_dirty = false;
    queryUnitFileState();
    queryDaemonStatus();
}

void AppController::startDaemon()
{
    QDBusMessage msg = createSystemdCall(QStringLiteral("StartUnit"));
    msg << QString::fromLatin1(SnapShare::SYSTEMD_UNIT) << QStringLiteral("replace");

    QDBusPendingCall pending = QDBusConnection::sessionBus().asyncCall(msg);
    auto *watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<void> reply = *w;
        if (reply.isError()) {
            const QString err = reply.error().message().trimmed();
            m_statusMessage = err.isEmpty() ? QStringLiteral("Failed to start systemd service") : err;
            emit stateChanged();
        } else {
            queryDaemonStatus();
        }
        w->deleteLater();
    });
}

void AppController::stopDaemon()
{
    QDBusMessage msg = createSystemdCall(QStringLiteral("StopUnit"));
    msg << QString::fromLatin1(SnapShare::SYSTEMD_UNIT) << QStringLiteral("replace");

    QDBusPendingCall pending = QDBusConnection::sessionBus().asyncCall(msg);
    auto *watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<void> reply = *w;
        if (reply.isError()) {
            const QString err = reply.error().message().trimmed();
            m_statusMessage = err.isEmpty() ? QStringLiteral("Failed to stop systemd service") : err;
            emit stateChanged();
        }
        w->deleteLater();
    });
}

void AppController::setServiceEnabled(bool enabled)
{
    QDBusMessage msg = createSystemdCall(
        enabled ? QStringLiteral("EnableUnitFiles") : QStringLiteral("DisableUnitFiles"));
    msg << QStringList{ QString::fromLatin1(SnapShare::SYSTEMD_UNIT) } << false;
    if (enabled) {
        msg << true;
    }

    QDBusPendingCall pending = QDBusConnection::sessionBus().asyncCall(msg);
    auto *watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, enabled](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<void> reply = *w;
        if (reply.isError()) {
            const QString err = reply.error().message().trimmed();
            if (!err.isEmpty()) {
                m_statusMessage = err;
                emit stateChanged();
            }
            queryUnitFileState();
        } else {
            m_serviceEnabled = enabled;
            emit stateChanged();
            reloadSystemdAndQueryUnitState();
        }
        w->deleteLater();
    });
}

void AppController::setMode(const QString &mode)
{
    QDBusMessage msg = createDaemonCall(QStringLiteral("setMode"));
    msg << mode;
    QDBusConnection::sessionBus().asyncCall(msg);
}

void AppController::setWatchScreenshots(bool enabled)
{
    QDBusMessage msg = createDaemonCall(QStringLiteral("setWatchScreenshots"));
    msg << enabled;
    QDBusConnection::sessionBus().asyncCall(msg);
}

void AppController::simulateNewPhoto()
{
    if (!m_daemonRunning) {
        simulatePhotoOfflineFallback();
        return;
    }

    QDBusPendingCall pending = QDBusConnection::sessionBus().asyncCall(
        createDaemonCall(QStringLiteral("simulatePhoto")));
    auto *watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<QString> reply = *w;
        if (!reply.isError() && !reply.value().isEmpty()) {
            m_statusMessage = QStringLiteral("Captured %1").arg(QFileInfo(reply.value()).fileName());
            emit stateChanged();
        } else {
            simulatePhotoOfflineFallback();
        }
        w->deleteLater();
    });
}

void AppController::dismissOverlay()
{
    QDBusConnection::sessionBus().asyncCall(createDaemonCall(QStringLiteral("dismiss")));
}

void AppController::onModeChanged(const QString &mode)
{
    if (m_mode != mode) {
        m_mode = mode;
        if (!m_active) {
            m_dirty = true;
            return;
        }
        emit stateChanged();
    }
}

void AppController::onWatchScreenshotsChanged(bool enabled)
{
    m_watchScreenshots = enabled;
    QStringList dirs;
    dirs << PhotoWatcher::defaultCameraDirectory();
    if (enabled) {
        dirs << PhotoWatcher::defaultScreenshotsDirectory();
    }
    m_watchedDirs = dirs;
    if (!m_active) {
        m_dirty = true;
        return;
    }
    emit stateChanged();
}

void AppController::onLastPhotoChanged(const QString &filePath, const QString &mimeType)
{
    m_lastPhotoPath = filePath;
    m_lastMimeType = mimeType;
    if (!m_active) {
        m_dirty = true;
        return;
    }
    emit stateChanged();
}

void AppController::onOverlayVisibleChanged(bool visible)
{
    if (m_overlayVisible != visible) {
        m_overlayVisible = visible;
        if (!m_active) {
            m_dirty = true;
            return;
        }
        emit stateChanged();
    }
}

void AppController::onShareCountChanged(int count)
{
    if (m_shareCount != count) {
        m_shareCount = count;
        if (!m_active) {
            m_dirty = true;
            return;
        }
        emit stateChanged();
    }
}

void AppController::connectDaemonSignals()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    const QString service = QString::fromLatin1(SnapShare::DBUS_SERVICE);
    const QString path = QString::fromLatin1(SnapShare::DBUS_PATH);
    const QString iface = QString::fromLatin1(SnapShare::DBUS_INTERFACE);

    bus.connect(service, path, iface, QStringLiteral("modeChanged"),
                this, SLOT(onModeChanged(QString)));
    bus.connect(service, path, iface, QStringLiteral("watchScreenshotsChanged"),
                this, SLOT(onWatchScreenshotsChanged(bool)));
    bus.connect(service, path, iface, QStringLiteral("lastPhotoChanged"),
                this, SLOT(onLastPhotoChanged(QString,QString)));
    bus.connect(service, path, iface, QStringLiteral("overlayVisibleChanged"),
                this, SLOT(onOverlayVisibleChanged(bool)));
    bus.connect(service, path, iface, QStringLiteral("shareCountChanged"),
                this, SLOT(onShareCountChanged(int)));
}

void AppController::queryUnitFileState()
{
    QDBusMessage msg = createSystemdCall(QStringLiteral("GetUnitFileState"));
    msg << QString::fromLatin1(SnapShare::SYSTEMD_UNIT);

    QDBusPendingCall pending = QDBusConnection::sessionBus().asyncCall(msg);
    auto *watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<QString> reply = *w;
        const bool nextEnabled = reply.isValid() && (reply.value() == QLatin1String("enabled"));
        if (m_serviceEnabled != nextEnabled) {
            m_serviceEnabled = nextEnabled;
            emit stateChanged();
        }
        w->deleteLater();
    });
}

void AppController::queryDaemonStatus()
{
    QDBusPendingCall pending = QDBusConnection::sessionBus().asyncCall(
        createDaemonCall(QStringLiteral("statusJson")));
    auto *watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<QString> reply = *w;
        if (reply.isValid()) {
            const QJsonDocument doc = QJsonDocument::fromJson(reply.value().toUtf8());
            if (doc.isObject()) {
                const QJsonObject obj = doc.object();
                m_daemonRunning = obj.value(QStringLiteral("running")).toBool(true);
                m_mode = obj.value(QStringLiteral("mode")).toString(m_mode);
                m_watchScreenshots = obj.value(QStringLiteral("watchScreenshots")).toBool(false);
                m_lastPhotoPath = obj.value(QStringLiteral("lastPhotoPath")).toString();
                if (!m_lastPhotoPath.isEmpty()) {
                    m_lastMimeType = obj.value(QStringLiteral("lastMimeType")).toString(
                        PhotoWatcher::detectMimeType(m_lastPhotoPath));
                }
                m_overlayVisible = obj.value(QStringLiteral("overlayVisible")).toBool(false);
                m_shareCount = obj.value(QStringLiteral("shareCount")).toInt(0);

                QStringList dirs;
                const QJsonArray arr = obj.value(QStringLiteral("watchedDirs")).toArray();
                for (const QJsonValue &v : arr) {
                    dirs.append(v.toString());
                }
                m_watchedDirs = dirs;
                m_statusMessage = QStringLiteral("Daemon active on D-Bus");
                emit stateChanged();
                w->deleteLater();
                return;
            }
        }

        m_daemonRunning = false;
        m_overlayVisible = false;
        m_watchedDirs = QStringList{ PhotoWatcher::defaultCameraDirectory() };
        m_statusMessage = QStringLiteral("Daemon stopped");
        emit stateChanged();
        w->deleteLater();
    });
}

void AppController::reloadSystemdAndQueryUnitState()
{
    QDBusPendingCall pending = QDBusConnection::sessionBus().asyncCall(
        createSystemdCall(QStringLiteral("Reload")));
    auto *watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        queryUnitFileState();
        w->deleteLater();
    });
}

void AppController::simulatePhotoOfflineFallback()
{
    const QString path = QDir(PhotoWatcher::defaultCameraDirectory()).filePath(
        QStringLiteral("SnapShare_%1.png")
            .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss_zzz"))));
    if (PhotoWatcher::createSamplePhoto(path)) {
        m_lastPhotoPath = path;
        m_lastMimeType = PhotoWatcher::detectMimeType(path);
        m_statusMessage = QStringLiteral("Saved test photo (daemon offline)");
    } else {
        m_statusMessage = QStringLiteral("Failed to write sample photo");
    }
    emit stateChanged();
}
