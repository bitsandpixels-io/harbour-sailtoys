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
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTimer>

namespace {
constexpr const char *SYSTEMD_SERVICE = "org.freedesktop.systemd1";
constexpr const char *SYSTEMD_PATH = "/org/freedesktop/systemd1";
constexpr const char *SYSTEMD_MANAGER_IFACE = "org.freedesktop.systemd1.Manager";
const QLatin1String kSettingsOrg("org.bitsandpixels");
const QLatin1String kSettingsApp("harbour-sailtoys-snapshare");
const QLatin1String kWatchedDirsKey("watchedDirs");
const QLatin1String kModeKey("mode");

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

QStringList normalizeDirs(const QStringList &rawDirs)
{
    QStringList out;
    for (const QString &raw : rawDirs) {
        const QString clean = QDir::cleanPath(raw.trimmed());
        if (!clean.isEmpty() && !out.contains(clean)) {
            out.append(clean);
        }
    }
    return out;
}
} // namespace

AppController::AppController(QObject *parent)
    : QObject(parent)
{
    loadLocalSettings();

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
        loadLocalSettings();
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
bool AppController::overlayVisible() const { return m_overlayVisible; }
QStringList AppController::watchedDirs() const { return m_watchedDirs; }
QString AppController::defaultCameraDir() const { return PhotoWatcher::defaultCameraDirectory(); }
QString AppController::defaultScreenshotsDir() const { return PhotoWatcher::defaultScreenshotsDirectory(); }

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
        if (!reply.isError()) {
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
        if (!reply.isError()) {
            queryDaemonStatus();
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
    const QString normalized = mode.trimmed().toLower();
    if (normalized != QLatin1String(SnapShare::MODE_OVERLAY)
        && normalized != QLatin1String(SnapShare::MODE_NOTIFICATION)
        && normalized != QLatin1String(SnapShare::MODE_BOTH)) {
        return;
    }
    if (m_mode != normalized) {
        m_mode = normalized;
        if (!m_daemonRunning) {
            saveLocalSettings();
        }
        emit stateChanged();
    }
    if (m_daemonRunning) {
        QDBusMessage msg = createDaemonCall(QStringLiteral("setMode"));
        msg << normalized;
        QDBusConnection::sessionBus().asyncCall(msg);
    }
}

void AppController::setWatchedDirs(const QStringList &dirs)
{
    const QStringList normalized = normalizeDirs(dirs);
    if (m_watchedDirs != normalized) {
        m_watchedDirs = normalized;
        if (!m_daemonRunning) {
            saveLocalSettings();
        }
        emit stateChanged();
    }
    if (m_daemonRunning) {
        QDBusMessage msg = createDaemonCall(QStringLiteral("setWatchedDirs"));
        msg << normalized;
        QDBusConnection::sessionBus().asyncCall(msg);
    }
}

void AppController::addWatchedDir(const QString &dir)
{
    const QString clean = QDir::cleanPath(dir.trimmed());
    if (clean.isEmpty()) {
        return;
    }
    QStringList next = m_watchedDirs;
    if (!next.contains(clean)) {
        next.append(clean);
        setWatchedDirs(next);
    }
}

void AppController::removeWatchedDir(const QString &dir)
{
    const QString clean = QDir::cleanPath(dir.trimmed());
    QStringList next = m_watchedDirs;
    if (next.removeAll(clean) > 0) {
        setWatchedDirs(next);
    }
}

void AppController::resetWatchedDirs()
{
    setWatchedDirs(QStringList{ PhotoWatcher::defaultCameraDirectory() });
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
        if (reply.isError() || reply.value().isEmpty()) {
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

void AppController::onWatchedDirsChanged(const QStringList &dirs)
{
    const QStringList normalized = normalizeDirs(dirs);
    if (m_watchedDirs != normalized) {
        m_watchedDirs = normalized;
        if (!m_active) {
            m_dirty = true;
            return;
        }
        emit stateChanged();
    }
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

void AppController::connectDaemonSignals()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    const QString service = QString::fromLatin1(SnapShare::DBUS_SERVICE);
    const QString path = QString::fromLatin1(SnapShare::DBUS_PATH);
    const QString iface = QString::fromLatin1(SnapShare::DBUS_INTERFACE);

    bus.connect(service, path, iface, QStringLiteral("modeChanged"),
                this, SLOT(onModeChanged(QString)));
    bus.connect(service, path, iface, QStringLiteral("watchedDirsChanged"),
                this, SLOT(onWatchedDirsChanged(QStringList)));
    bus.connect(service, path, iface, QStringLiteral("overlayVisibleChanged"),
                this, SLOT(onOverlayVisibleChanged(bool)));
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
                m_overlayVisible = obj.value(QStringLiteral("overlayVisible")).toBool(false);

                QStringList dirs;
                const QJsonArray arr = obj.value(QStringLiteral("watchedDirs")).toArray();
                for (const QJsonValue &v : arr) {
                    dirs.append(v.toString());
                }
                m_watchedDirs = normalizeDirs(dirs);
                emit stateChanged();
                w->deleteLater();
                return;
            }
        }

        m_daemonRunning = false;
        m_overlayVisible = false;
        loadLocalSettings();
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

void AppController::loadLocalSettings()
{
    QSettings settings(kSettingsOrg, kSettingsApp);
    if (settings.contains(kWatchedDirsKey)) {
        m_watchedDirs = normalizeDirs(settings.value(kWatchedDirsKey).toStringList());
    } else {
        m_watchedDirs = QStringList{ PhotoWatcher::defaultCameraDirectory() };
    }

    const QString savedMode = settings.value(kModeKey).toString().trimmed().toLower();
    if (savedMode == QLatin1String(SnapShare::MODE_OVERLAY)
        || savedMode == QLatin1String(SnapShare::MODE_NOTIFICATION)
        || savedMode == QLatin1String(SnapShare::MODE_BOTH)) {
        m_mode = savedMode;
    }
}

void AppController::saveLocalSettings() const
{
    QSettings settings(kSettingsOrg, kSettingsApp);
    settings.setValue(kWatchedDirsKey, m_watchedDirs);
    settings.setValue(kModeKey, m_mode);
}

void AppController::simulatePhotoOfflineFallback()
{
    const QString dir = !m_watchedDirs.isEmpty()
        ? m_watchedDirs.first()
        : PhotoWatcher::defaultCameraDirectory();
    const QString path = QDir(dir).filePath(
        QStringLiteral("SnapShare_%1.png")
            .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss_zzz"))));
    PhotoWatcher::createSamplePhoto(path);
}
