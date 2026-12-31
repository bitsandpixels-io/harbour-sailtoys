#include "OverlayController.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QRegion>
#include <QScreen>
#include <QSettings>
#include <QUrl>
#include <QVariantMap>
#include <qpa/qplatformnativeinterface.h>

namespace {
constexpr int kViewReleaseDelayMs = 2500;
const QLatin1String kSettingsOrg("org.bitsandpixels");
const QLatin1String kSettingsApp("harbour-sailtoys-snapshare");
const QLatin1String kWatchedDirsKey("watchedDirs");
const QLatin1String kModeKey("mode");

QStringList normalizeWatchedDirs(const QStringList &rawDirs)
{
    QStringList normalized;
    for (const QString &raw : rawDirs) {
        const QString clean = QDir::cleanPath(raw.trimmed());
        if (!clean.isEmpty() && !normalized.contains(clean)) {
            normalized.append(clean);
        }
    }
    return normalized;
}

QString resolveQmlPath(const QString &relativePath)
{
    const QByteArray overrideDir = qgetenv("SNAPSHARE_DATADIR");
    if (!overrideDir.isEmpty()) {
        const QString p = QDir::cleanPath(QString::fromLocal8Bit(overrideDir) + QLatin1Char('/') + relativePath);
        if (QFileInfo::exists(p)) {
            return p;
        }
    }
    const QString compiledPath = QStringLiteral(SNAPSHARE_DATADIR "/") + relativePath;
    if (QFileInfo::exists(compiledPath)) {
        return compiledPath;
    }
    return QCoreApplication::applicationDirPath() + QLatin1String("/../share/harbour-sailtoys-snapshare/") + relativePath;
}
} // namespace

OverlayController::OverlayController(PhotoWatcher *watcher, QObject *parent)
    : QObject(parent)
    , m_watcher(watcher)
{
    m_releaseViewTimer.setSingleShot(true);
    m_releaseViewTimer.setTimerType(Qt::VeryCoarseTimer);
    m_releaseViewTimer.setInterval(kViewReleaseDelayMs);
    connect(&m_releaseViewTimer, &QTimer::timeout, this, &OverlayController::releaseView);

    if (m_watcher) {
        connect(m_watcher, &PhotoWatcher::photoCaptured,
                this, [this](const QString &path, const QString &) {
                    showPhoto(path);
                });
    }
}

OverlayController::~OverlayController()
{
    m_releaseViewTimer.stop();
    delete m_view;
    m_view = nullptr;
}

bool OverlayController::init()
{
    loadSettings();
    updateWatchedDirectories();
    setupMceMonitoring();
    setupNotificationListener();
    return true;
}

QString OverlayController::mode() const
{
    return m_mode;
}

QStringList OverlayController::watchedDirs() const
{
    return m_watchedDirs;
}

QString OverlayController::lastPhotoPath() const
{
    return m_lastPhotoPath;
}

QString OverlayController::lastMimeType() const
{
    return m_lastMimeType;
}

bool OverlayController::overlayVisible() const
{
    return m_overlayVisible;
}

int OverlayController::shareCount() const
{
    return m_shareCount;
}

void OverlayController::setInteractiveRect(int x, int y, int width, int height)
{
    const QRect nextRect = (width > 0 && height > 0) ? QRect(x, y, width, height) : QRect();
    if (m_interactiveRect == nextRect) {
        return;
    }
    m_interactiveRect = nextRect;
    applyInputMask();
}

void OverlayController::notifyOverlayDismissed()
{
    if (m_overlayVisible) {
        m_overlayVisible = false;
        emit overlayVisibleChanged(false);
    }
    m_interactiveRect = QRect();
    if (m_view) {
        if (m_view->isVisible()) {
            m_view->hide();
        }
        m_releaseViewTimer.start();
    }
}

void OverlayController::notifyShareTriggered(const QString &filePath)
{
    m_shareCount += 1;
    emit shareCountChanged(m_shareCount);
    emit shareTriggered(filePath);
}

QString OverlayController::statusJson() const
{
    QJsonObject obj;
    obj.insert(QStringLiteral("running"), true);
    obj.insert(QStringLiteral("mode"), m_mode);
    obj.insert(QStringLiteral("lastPhotoPath"), m_lastPhotoPath);
    obj.insert(QStringLiteral("lastMimeType"), m_lastMimeType);
    obj.insert(QStringLiteral("overlayVisible"), m_overlayVisible);
    obj.insert(QStringLiteral("shareCount"), m_shareCount);

    QJsonArray dirs;
    if (m_watcher) {
        for (const QString &d : m_watcher->watchedDirectories()) {
            dirs.append(d);
        }
    }
    obj.insert(QStringLiteral("watchedDirs"), dirs);

    QJsonObject rect;
    rect.insert(QStringLiteral("x"), m_interactiveRect.x());
    rect.insert(QStringLiteral("y"), m_interactiveRect.y());
    rect.insert(QStringLiteral("width"), m_interactiveRect.width());
    rect.insert(QStringLiteral("height"), m_interactiveRect.height());
    obj.insert(QStringLiteral("overlayRect"), rect);

    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
}

void OverlayController::showPhoto(const QString &filePath)
{
    const QFileInfo fi(filePath);
    if (!fi.exists() || !fi.isReadable()) {
        return;
    }

    const QString absPath = fi.absoluteFilePath();
    const QString mimeType = PhotoWatcher::detectMimeType(absPath);

    m_lastPhotoPath = absPath;
    m_lastMimeType = mimeType;
    emit lastPhotoChanged(absPath, mimeType);
    emit photoDetected(absPath);

    const bool useOverlay = (m_mode == QLatin1String(SnapShare::MODE_OVERLAY)
                             || m_mode == QLatin1String(SnapShare::MODE_BOTH));
    const bool useNotification = (m_mode == QLatin1String(SnapShare::MODE_NOTIFICATION)
                                  || m_mode == QLatin1String(SnapShare::MODE_BOTH));

    if (useOverlay && !m_displayOff) {
        m_releaseViewTimer.stop();
        ensureViewCreated();
        if (m_view) {
            if (QScreen *screen = QGuiApplication::primaryScreen()) {
                m_view->setGeometry(screen->geometry());
            }
            applyWindowCategory();
            if (!m_overlayVisible) {
                m_overlayVisible = true;
                emit overlayVisibleChanged(true);
            }
            if (!m_view->isVisible()) {
                m_view->show();
            }
            triggerOverlayInQml(absPath, mimeType);
            applyInputMask();
        }
    } else if (m_overlayVisible) {
        dismiss();
    }

    if (useNotification) {
        publishNotification(absPath, fi.fileName());
    }
}

void OverlayController::dismiss()
{
    if (m_view && m_view->rootObject()) {
        QMetaObject::invokeMethod(m_view->rootObject(), "dismissOverlay");
    } else {
        notifyOverlayDismissed();
    }
}

void OverlayController::setMode(const QString &mode)
{
    const QString normalized = mode.trimmed().toLower();
    if (normalized != QLatin1String(SnapShare::MODE_OVERLAY)
        && normalized != QLatin1String(SnapShare::MODE_NOTIFICATION)
        && normalized != QLatin1String(SnapShare::MODE_BOTH)) {
        return;
    }
    if (m_mode == normalized) {
        return;
    }
    m_mode = normalized;
    saveSettings();
    emit modeChanged(m_mode);
    if (m_mode == QLatin1String(SnapShare::MODE_NOTIFICATION)) {
        dismiss();
    }
}

void OverlayController::setWatchedDirs(const QStringList &dirs)
{
    const QStringList next = normalizeWatchedDirs(dirs);
    if (m_watchedDirs == next) {
        return;
    }
    m_watchedDirs = next;
    saveSettings();
    updateWatchedDirectories();
    emit watchedDirsChanged(m_watchedDirs);
}

void OverlayController::triggerShare()
{
    if (m_lastPhotoPath.isEmpty()) {
        return;
    }
    m_releaseViewTimer.stop();
    ensureViewCreated();
    if (m_view && m_view->rootObject()) {
        QMetaObject::invokeMethod(
            m_view->rootObject(),
            "triggerSharePhoto",
            Q_ARG(QVariant, m_lastPhotoPath),
            Q_ARG(QVariant, m_lastMimeType)
        );
    }
}

QString OverlayController::simulatePhoto()
{
    const QString dir = (m_watcher && !m_watcher->watchedDirectories().isEmpty())
        ? m_watcher->watchedDirectories().first()
        : PhotoWatcher::defaultCameraDirectory();
    const QString fileName = QStringLiteral("SnapShare_%1.png")
        .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss_zzz")));
    const QString fullPath = QDir(dir).filePath(fileName);
    if (PhotoWatcher::createSamplePhoto(fullPath)) {
        return fullPath;
    }
    return QString();
}

void OverlayController::quit()
{
    QCoreApplication::quit();
}

void OverlayController::onDisplayStatusChanged(const QString &status)
{
    const bool nextOff = (status == QLatin1String("off"));
    if (m_displayOff == nextOff) {
        return;
    }
    m_displayOff = nextOff;
    if (!m_displayOff) {
        return;
    }
    if (m_overlayVisible) {
        dismiss();
    } else if (m_view) {
        m_releaseViewTimer.stop();
        releaseView();
    }
}

void OverlayController::onNotificationActionInvoked(uint id, const QString &actionKey)
{
    if (m_lastNotificationId != 0
        && id == m_lastNotificationId
        && actionKey == QLatin1String("default")) {
        m_lastNotificationId = 0;
        triggerShare();
    }
}

void OverlayController::releaseView()
{
    if (m_overlayVisible || !m_view) {
        return;
    }
    if (QQmlEngine *engine = m_view->engine()) {
        engine->clearComponentCache();
    }
    m_view->deleteLater();
    m_view = nullptr;
}

void OverlayController::loadSettings()
{
    QSettings settings(kSettingsOrg, kSettingsApp);
    if (settings.contains(kWatchedDirsKey)) {
        m_watchedDirs = normalizeWatchedDirs(settings.value(kWatchedDirsKey).toStringList());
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

void OverlayController::saveSettings() const
{
    QSettings settings(kSettingsOrg, kSettingsApp);
    settings.setValue(kWatchedDirsKey, m_watchedDirs);
    settings.setValue(kModeKey, m_mode);
}

void OverlayController::updateWatchedDirectories()
{
    if (!m_watcher) {
        return;
    }
    m_watcher->setWatchedDirectories(m_watchedDirs);
}

void OverlayController::setupMceMonitoring()
{
    QDBusConnection sysBus = QDBusConnection::systemBus();
    sysBus.connect(
        QStringLiteral("com.nokia.mce"),
        QStringLiteral("/com/nokia/mce/signal"),
        QStringLiteral("com.nokia.mce.signal"),
        QStringLiteral("display_status_ind"),
        this,
        SLOT(onDisplayStatusChanged(QString))
    );

    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("com.nokia.mce"),
        QStringLiteral("/com/nokia/mce/request"),
        QStringLiteral("com.nokia.mce.request"),
        QStringLiteral("get_display_status")
    );
    QDBusPendingCall pending = sysBus.asyncCall(msg);
    auto *watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<QString> reply = *w;
        if (reply.isValid()) {
            onDisplayStatusChanged(reply.value());
        }
        w->deleteLater();
    });
}

void OverlayController::setupNotificationListener()
{
    QDBusConnection::sessionBus().connect(
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("/org/freedesktop/Notifications"),
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("ActionInvoked"),
        this,
        SLOT(onNotificationActionInvoked(uint,QString))
    );
}

void OverlayController::publishNotification(const QString &filePath, const QString &fileName)
{
    QVariantMap hints;
    hints.insert(QStringLiteral("urgency"), QVariant(1));
    hints.insert(QStringLiteral("x-nemo-preview-summary"), QStringLiteral("New photo captured"));
    hints.insert(QStringLiteral("x-nemo-preview-body"), fileName);
    hints.insert(QStringLiteral("x-nemo-icon"), filePath);

    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("/org/freedesktop/Notifications"),
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("Notify")
    );
    msg << QStringLiteral("SnapShare")
        << static_cast<quint32>(0)
        << filePath
        << QStringLiteral("Photo ready to share")
        << fileName
        << QStringList{ QStringLiteral("default"), QStringLiteral("Share") }
        << hints
        << static_cast<qint32>(-1);

    QDBusPendingCall pending = QDBusConnection::sessionBus().asyncCall(msg);
    auto *watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<uint> reply = *w;
        if (reply.isValid()) {
            m_lastNotificationId = reply.value();
        }
        w->deleteLater();
    });
}

void OverlayController::ensureViewCreated()
{
    m_releaseViewTimer.stop();
    if (m_view) {
        return;
    }

    m_view = new QQuickView();
    m_view->setPersistentOpenGLContext(false);
    m_view->setPersistentSceneGraph(false);
    m_view->setTitle(QStringLiteral("SnapShare Overlay"));
    m_view->setFlags(Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
    m_view->setColor(Qt::transparent);
    m_view->setResizeMode(QQuickView::SizeRootObjectToView);

    if (QScreen *screen = QGuiApplication::primaryScreen()) {
        m_view->setGeometry(screen->geometry());
    }

    m_view->rootContext()->setContextProperty(QStringLiteral("overlayController"), this);
    m_view->setSource(QUrl::fromLocalFile(resolveQmlPath(QStringLiteral("qml/overlay/OverlayWindow.qml"))));
    if (m_view->status() == QQuickView::Error) {
        qWarning() << "SnapShare daemon failed to load OverlayWindow.qml:" << m_view->errors();
    }

    m_view->create();
    applyWindowCategory();
}

void OverlayController::applyWindowCategory()
{
    if (!m_view) {
        return;
    }
    if (!m_view->handle()) {
        m_view->create();
    }
    if (QPlatformNativeInterface *native = QGuiApplication::platformNativeInterface()) {
        native->setWindowProperty(m_view->handle(), QLatin1String("CATEGORY"), QStringLiteral("notification"));
    }
}

void OverlayController::applyInputMask()
{
    if (!m_view || !m_view->isVisible() || !m_overlayVisible) {
        return;
    }
    if (m_interactiveRect.isValid() && !m_interactiveRect.isEmpty()) {
        m_view->setMask(QRegion(m_interactiveRect));
    } else {
        m_view->setMask(QRegion(0, 0, 1, 1));
    }
}

void OverlayController::triggerOverlayInQml(const QString &filePath, const QString &mimeType)
{
    if (!m_view || !m_view->rootObject()) {
        return;
    }
    QMetaObject::invokeMethod(
        m_view->rootObject(),
        "presentPhoto",
        Q_ARG(QVariant, filePath),
        Q_ARG(QVariant, mimeType)
    );
}
