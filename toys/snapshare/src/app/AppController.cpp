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
        const QString clean = PhotoWatcher::normalizeDirectoryPath(raw);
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
        if (!m_active) {
            m_dirty = true;
            return;
        }
        setDaemonRunningInternal(false);
        setOverlayVisibleInternal(false);
        loadLocalSettings();
    });

    connectDaemonSignals();
    QTimer::singleShot(0, this, [this]() {
        if (m_active && !m_refreshedOnce) {
            refresh();
        }
    });
}

AppController::~AppController()
{
    disconnectDaemonSignals();
}

bool AppController::active() const { return m_active; }

void AppController::setActive(bool active)
{
    if (m_active == active) {
        return;
    }
    m_active = active;
    emit activeChanged();

    if (!m_active) {
        m_dirty = true;
        disconnectDaemonSignals();
        if (m_serviceWatcher) {
            m_serviceWatcher->setWatchedServices(QStringList());
        }
        return;
    }

    if (m_serviceWatcher) {
        m_serviceWatcher->setWatchedServices(QStringList{ QString::fromLatin1(SnapShare::DBUS_SERVICE) });
    }
    connectDaemonSignals();
    if (m_dirty) {
        m_dirty = false;
        refresh();
    }
}

void AppController::setDaemonRunningInternal(bool running)
{
    if (m_daemonRunning != running) {
        m_daemonRunning = running;
        emit daemonRunningChanged();
    }
}

void AppController::setServiceEnabledInternal(bool enabled)
{
    if (m_serviceEnabled != enabled) {
        m_serviceEnabled = enabled;
        emit serviceEnabledChanged();
    }
}

void AppController::setModeInternal(const QString &mode)
{
    if (m_mode != mode) {
        m_mode = mode;
        emit modeChanged();
    }
}

void AppController::setOverlayVisibleInternal(bool visible)
{
    if (m_overlayVisible != visible) {
        m_overlayVisible = visible;
        emit overlayVisibleChanged();
    }
}

void AppController::setWatchedDirsInternal(const QStringList &dirs)
{
    if (m_watchedDirs != dirs) {
        m_watchedDirs = dirs;
        emit watchedDirsChanged();
    }
}

bool AppController::daemonRunning() const { return m_daemonRunning; }
bool AppController::serviceEnabled() const { return m_serviceEnabled; }
QString AppController::mode() const { return m_mode; }
bool AppController::overlayVisible() const { return m_overlayVisible; }
QStringList AppController::watchedDirs() const { return m_watchedDirs; }
QString AppController::defaultCameraDir() const { return PhotoWatcher::defaultCameraDirectory(); }
QString AppController::defaultScreenshotsDir() const { return PhotoWatcher::defaultScreenshotsDirectory(); }
QString AppController::defaultDownloadsDir() const { return PhotoWatcher::defaultDownloadsDirectory(); }
QString AppController::errorMessage() const { return m_errorMessage; }

void AppController::refresh()
{
    m_refreshedOnce = true;
    m_dirty = false;
    queryUnitFileState();
    queryDaemonStatus();
}

void AppController::startDaemon()
{
    QDBusMessage msg = createSystemdCall(QStringLiteral("StartUnit"));
    msg << QString::fromLatin1(SnapShare::SYSTEMD_UNIT) << QStringLiteral("replace");
    QDBusConnection::sessionBus().call(msg, QDBus::NoBlock);
}

void AppController::stopDaemon()
{
    QDBusMessage msg = createSystemdCall(QStringLiteral("StopUnit"));
    msg << QString::fromLatin1(SnapShare::SYSTEMD_UNIT) << QStringLiteral("replace");
    QDBusConnection::sessionBus().call(msg, QDBus::NoBlock);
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
            setServiceEnabledInternal(enabled);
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
        setModeInternal(normalized);
        if (!m_daemonRunning) {
            saveLocalSettings();
        }
    }
    if (m_daemonRunning) {
        QDBusMessage msg = createDaemonCall(QStringLiteral("setMode"));
        msg << normalized;
        QDBusConnection::sessionBus().call(msg, QDBus::NoBlock);
    }
}

void AppController::setWatchedDirs(const QStringList &dirs)
{
    const QStringList normalized = normalizeDirs(dirs);
    if (m_watchedDirs != normalized) {
        setWatchedDirsInternal(normalized);
        if (!m_daemonRunning) {
            saveLocalSettings();
        }
    }
    if (m_daemonRunning) {
        QDBusMessage msg = createDaemonCall(QStringLiteral("setWatchedDirs"));
        msg << normalized;
        QDBusConnection::sessionBus().call(msg, QDBus::NoBlock);
    }
}

bool AppController::addWatchedDir(const QString &dir)
{
    const QString clean = PhotoWatcher::normalizeDirectoryPath(dir);
    if (clean.isEmpty()) {
        return false;
    }

    const QStringList autoCreateDefaults = {
        PhotoWatcher::defaultCameraDirectory(),
        PhotoWatcher::defaultScreenshotsDirectory(),
        PhotoWatcher::defaultDownloadsDirectory()
    };
    if (!QDir(clean).exists() && autoCreateDefaults.contains(clean)) {
        QDir().mkpath(clean);
    }

    if (!PhotoWatcher::isAccessibleDirectory(clean)) {
        const QString err = QStringLiteral("Cannot monitor %1: folder is not accessible").arg(clean);
        if (m_errorMessage != err) {
            m_errorMessage = err;
            emit errorMessageChanged();
        }
        return false;
    }

    clearError();
    QStringList next = m_watchedDirs;
    if (!next.contains(clean)) {
        next.append(clean);
        setWatchedDirs(next);
    }
    return true;
}

void AppController::removeWatchedDir(const QString &dir)
{
    clearError();
    const QString clean = PhotoWatcher::normalizeDirectoryPath(dir);
    QStringList next = m_watchedDirs;
    if (next.removeAll(clean) > 0) {
        setWatchedDirs(next);
    }
}

void AppController::resetWatchedDirs()
{
    clearError();
    setWatchedDirs(QStringList{ PhotoWatcher::defaultCameraDirectory() });
}

void AppController::clearError()
{
    if (!m_errorMessage.isEmpty()) {
        m_errorMessage.clear();
        emit errorMessageChanged();
    }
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
    QDBusConnection::sessionBus().call(createDaemonCall(QStringLiteral("dismiss")), QDBus::NoBlock);
}

void AppController::onModeChanged(const QString &mode)
{
    if (!m_active) {
        m_dirty = true;
        return;
    }
    setModeInternal(mode);
}

void AppController::onWatchedDirsChanged(const QStringList &dirs)
{
    if (!m_active) {
        m_dirty = true;
        return;
    }
    setWatchedDirsInternal(normalizeDirs(dirs));
}

void AppController::onOverlayVisibleChanged(bool visible)
{
    if (!m_active) {
        m_dirty = true;
        return;
    }
    setOverlayVisibleInternal(visible);
}

void AppController::connectDaemonSignals()
{
    if (m_daemonSignalsConnected) {
        return;
    }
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
    m_daemonSignalsConnected = true;
}

void AppController::disconnectDaemonSignals()
{
    if (!m_daemonSignalsConnected) {
        return;
    }
    QDBusConnection bus = QDBusConnection::sessionBus();
    const QString service = QString::fromLatin1(SnapShare::DBUS_SERVICE);
    const QString path = QString::fromLatin1(SnapShare::DBUS_PATH);
    const QString iface = QString::fromLatin1(SnapShare::DBUS_INTERFACE);

    bus.disconnect(service, path, iface, QStringLiteral("modeChanged"),
                   this, SLOT(onModeChanged(QString)));
    bus.disconnect(service, path, iface, QStringLiteral("watchedDirsChanged"),
                   this, SLOT(onWatchedDirsChanged(QStringList)));
    bus.disconnect(service, path, iface, QStringLiteral("overlayVisibleChanged"),
                   this, SLOT(onOverlayVisibleChanged(bool)));
    m_daemonSignalsConnected = false;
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
        setServiceEnabledInternal(nextEnabled);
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
                setDaemonRunningInternal(obj.value(QStringLiteral("running")).toBool(true));
                setModeInternal(obj.value(QStringLiteral("mode")).toString(m_mode));
                setOverlayVisibleInternal(obj.value(QStringLiteral("overlayVisible")).toBool(false));

                QStringList dirs;
                const QJsonArray arr = obj.value(QStringLiteral("watchedDirs")).toArray();
                for (const QJsonValue &v : arr) {
                    dirs.append(v.toString());
                }
                setWatchedDirsInternal(normalizeDirs(dirs));
                w->deleteLater();
                return;
            }
        }

        setDaemonRunningInternal(false);
        setOverlayVisibleInternal(false);
        loadLocalSettings();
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
        setWatchedDirsInternal(normalizeDirs(settings.value(kWatchedDirsKey).toStringList()));
    } else {
        setWatchedDirsInternal(QStringList{ PhotoWatcher::defaultCameraDirectory() });
    }

    const QString savedMode = settings.value(kModeKey).toString().trimmed().toLower();
    if (savedMode == QLatin1String(SnapShare::MODE_OVERLAY)
        || savedMode == QLatin1String(SnapShare::MODE_NOTIFICATION)
        || savedMode == QLatin1String(SnapShare::MODE_BOTH)) {
        setModeInternal(savedMode);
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
