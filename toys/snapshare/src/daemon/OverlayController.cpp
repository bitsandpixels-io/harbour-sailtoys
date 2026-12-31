#include "OverlayController.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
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
constexpr int kMaxStagedImages = 24;
const QLatin1String kSettingsOrg("org.bitsandpixels");
const QLatin1String kSettingsApp("harbour-sailtoys-snapshare");
const QLatin1String kWatchedDirsKey("watchedDirs");
const QLatin1String kModeKey("mode");

QStringList normalizeWatchedDirs(const QStringList &rawDirs)
{
    QStringList normalized;
    for (const QString &raw : rawDirs) {
        const QString clean = PhotoWatcher::normalizeDirectoryPath(raw);
        if (!clean.isEmpty() && !normalized.contains(clean)) {
            normalized.append(clean);
        }
    }
    return normalized;
}

QVariantMap unpackVariantMap(const QVariant &v)
{
    if (v.canConvert<QDBusArgument>()) {
        const QDBusArgument arg = v.value<QDBusArgument>();
        if (arg.currentType() == QDBusArgument::MapType) {
            QVariantMap out;
            arg.beginMap();
            while (!arg.atEnd()) {
                arg.beginMapEntry();
                QString key;
                QVariant val;
                arg >> key >> val;
                out.insert(key, val);
                arg.endMapEntry();
            }
            arg.endMap();
            return out;
        }
    }
    return v.toMap();
}

QVariantList unpackVariantList(const QVariant &v)
{
    if (v.canConvert<QDBusArgument>()) {
        const QDBusArgument arg = v.value<QDBusArgument>();
        if (arg.currentType() == QDBusArgument::ArrayType) {
            const QString sig = arg.currentSignature();
            QVariantList out;
            arg.beginArray();
            while (!arg.atEnd()) {
                if (sig == QLatin1String("as")) {
                    QString s;
                    arg >> s;
                    out.append(s);
                } else if (sig == QLatin1String("aa{sv}")) {
                    QVariantMap m;
                    arg.beginMap();
                    while (!arg.atEnd()) {
                        arg.beginMapEntry();
                        QString k;
                        QVariant val;
                        arg >> k >> val;
                        m.insert(k, val);
                        arg.endMapEntry();
                    }
                    arg.endMap();
                    out.append(m);
                } else {
                    QVariant item;
                    arg >> item;
                    out.append(item);
                }
            }
            arg.endArray();
            return out;
        }
    }
    return v.toList();
}

QString normalizeLocalImagePath(const QString &raw)
{
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty()) {
        return QString();
    }
    if (trimmed.startsWith(QLatin1String("file://"), Qt::CaseInsensitive)) {
        return QUrl(trimmed).toLocalFile();
    }
    return trimmed;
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

ShareReceiver::ShareReceiver(OverlayController *controller, QObject *parent)
    : QObject(parent)
    , m_controller(controller)
{
}

void ShareReceiver::share(const QVariantMap &configuration)
{
    if (!m_controller || !m_controller->receiveShareConfiguration(configuration)) {
        if (calledFromDBus()) {
            sendErrorReply(QDBusError::InvalidArgs,
                           QStringLiteral("No supported image files provided"));
        }
    }
}

OverlayController::OverlayController(PhotoWatcher *watcher, QObject *parent)
    : QObject(parent)
    , m_watcher(watcher)
    , m_shareReceiver(new ShareReceiver(this, this))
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
        connect(m_watcher, &PhotoWatcher::watchedDirectoriesChanged,
                this, &OverlayController::onWatcherDirectoriesChanged);
    }
}

OverlayController::~OverlayController()
{
    m_releaseViewTimer.stop();
    disconnectNotificationListener();
    if (m_view) {
        m_view->close();
        m_view->releaseResources();
        delete m_view;
        m_view = nullptr;
    }
    m_stagedImages.clear();
    updateMceSubscription();
}

bool OverlayController::init()
{
    loadSettings();
    updateWatchedDirectories();
    return true;
}

ShareReceiver *OverlayController::shareReceiver() const
{
    return m_shareReceiver;
}

QString OverlayController::mode() const { return m_mode; }
QStringList OverlayController::watchedDirs() const { return m_watchedDirs; }
QString OverlayController::lastPhotoPath() const { return m_lastPhotoPath; }
QString OverlayController::lastMimeType() const { return m_lastMimeType; }
bool OverlayController::overlayVisible() const { return m_overlayVisible; }
int OverlayController::shareCount() const { return m_shareCount; }
int OverlayController::stagedCount() const { return m_stagedImages.size(); }
int OverlayController::buttonX() const { return m_buttonPos.x(); }
int OverlayController::buttonY() const { return m_buttonPos.y(); }

QVariantList OverlayController::stagedImages() const
{
    return m_cachedStagedImages;
}

QString OverlayController::stagedFilePath(int index) const
{
    if (index < 0 || index >= m_stagedImages.size()) {
        return QString();
    }
    return m_stagedImages.at(index).filePath;
}

void OverlayController::rebuildStagedImagesCache()
{
    QVariantList out;
    out.reserve(m_stagedImages.size());
    for (const StagedImage &img : m_stagedImages) {
        QVariantMap m;
        m.insert(QStringLiteral("filePath"), img.filePath);
        m.insert(QStringLiteral("fileName"), img.fileName);
        m.insert(QStringLiteral("mimeType"), img.mimeType);
        out.append(m);
    }
    m_cachedStagedImages = out;
}

bool OverlayController::receiveShareConfiguration(const QVariantMap &configuration)
{
    const QString hintMime = configuration.value(QStringLiteral("mimeType")).toString();
    const QVariantList resources = unpackVariantList(configuration.value(QStringLiteral("resources")));

    QStringList candidatePaths;
    for (const QVariant &entry : resources) {
        if (entry.type() == QVariant::String) {
            const QString p = normalizeLocalImagePath(entry.toString());
            if (!p.isEmpty()) {
                candidatePaths.append(p);
            }
            continue;
        }
        const QVariantMap map = unpackVariantMap(entry);
        const QVariant typeVar = map.value(QStringLiteral("type"));
        const QString typeStr = typeVar.toString();
        const bool isFilePath = typeStr.isEmpty()
            || typeStr == QLatin1String("filePath")
            || typeVar.toInt() == 2
            || map.contains(QStringLiteral("path"))
            || map.contains(QStringLiteral("filePath"));
        if (!isFilePath) {
            continue;
        }
        QString p = map.value(QStringLiteral("path")).toString();
        if (p.isEmpty()) {
            p = map.value(QStringLiteral("filePath")).toString();
        }
        p = normalizeLocalImagePath(p);
        if (!p.isEmpty()) {
            candidatePaths.append(p);
        }
    }

    int accepted = 0;
    for (const QString &path : candidatePaths) {
        if (stageImageFile(path, hintMime)) {
            ++accepted;
        }
    }

    if (accepted == 0) {
        return false;
    }

    m_shareProxyActive = true;
    updateMceSubscription();
    if (!m_displayOff) {
        presentOverlay();
    }
    return true;
}

void OverlayController::setInteractiveRect(int x, int y, int width, int height)
{
    setInteractiveRects(x, y, width, height, 0, 0, 0, 0);
}

void OverlayController::setInteractiveRects(int bx, int by, int bw, int bh,
                                            int px, int py, int pw, int ph)
{
    const QRect nextBtn = (bw > 0 && bh > 0) ? QRect(bx, by, bw, bh) : QRect();
    const QRect nextPanel = (pw > 0 && ph > 0) ? QRect(px, py, pw, ph) : QRect();
    if (m_buttonRect == nextBtn && m_panelRect == nextPanel) {
        return;
    }
    m_buttonRect = nextBtn;
    m_panelRect = nextPanel;
    applyInputMask();
}

void OverlayController::saveButtonPosition(int x, int y)
{
    const QPoint nextPos(x, y);
    if (m_buttonPos == nextPos) {
        return;
    }
    m_buttonPos = nextPos;
    emit buttonPosChanged();
}

void OverlayController::notifyOverlayDismissed()
{
    hideAndScheduleRelease();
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
    obj.insert(QStringLiteral("stagedCount"), m_stagedImages.size());
    obj.insert(QStringLiteral("shareCount"), m_shareCount);

    QJsonArray stagedArr;
    for (const StagedImage &img : m_stagedImages) {
        stagedArr.append(img.filePath);
    }
    obj.insert(QStringLiteral("stagedImages"), stagedArr);

    QJsonArray dirs;
    if (m_watcher) {
        for (const QString &d : m_watcher->watchedDirectories()) {
            dirs.append(d);
        }
    }
    obj.insert(QStringLiteral("watchedDirs"), dirs);

    QJsonObject rect;
    rect.insert(QStringLiteral("x"), m_buttonRect.x());
    rect.insert(QStringLiteral("y"), m_buttonRect.y());
    rect.insert(QStringLiteral("width"), m_buttonRect.width());
    rect.insert(QStringLiteral("height"), m_buttonRect.height());
    obj.insert(QStringLiteral("overlayRect"), rect);

    QJsonObject panel;
    panel.insert(QStringLiteral("x"), m_panelRect.x());
    panel.insert(QStringLiteral("y"), m_panelRect.y());
    panel.insert(QStringLiteral("width"), m_panelRect.width());
    panel.insert(QStringLiteral("height"), m_panelRect.height());
    obj.insert(QStringLiteral("panelRect"), panel);

    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
}

void OverlayController::showPhoto(const QString &filePath)
{
    if (!stageImageFile(filePath)) {
        return;
    }

    const bool useOverlay = (m_mode == QLatin1String(SnapShare::MODE_OVERLAY)
                             || m_mode == QLatin1String(SnapShare::MODE_BOTH));
    const bool useNotification = (m_mode == QLatin1String(SnapShare::MODE_NOTIFICATION)
                                  || m_mode == QLatin1String(SnapShare::MODE_BOTH));

    if (useOverlay && !m_displayOff) {
        presentOverlay();
    } else if (!useOverlay && m_overlayVisible) {
        hideAndScheduleRelease();
    }

    if (useNotification) {
        publishNotification(m_lastPhotoPath, QFileInfo(m_lastPhotoPath).fileName());
    }
}

void OverlayController::dismiss()
{
    dismissAll();
}

void OverlayController::dismissImage(const QString &filePath)
{
    const QString absPath = QFileInfo(filePath).absoluteFilePath();
    int removed = 0;
    for (int i = m_stagedImages.size() - 1; i >= 0; --i) {
        if (m_stagedImages.at(i).filePath == filePath
            || (!absPath.isEmpty() && m_stagedImages.at(i).filePath == absPath)) {
            m_stagedImages.removeAt(i);
            ++removed;
        }
    }
    if (removed == 0) {
        return;
    }
    rebuildStagedImagesCache();
    emit stagedImagesChanged();
    if (m_stagedImages.isEmpty()) {
        m_shareProxyActive = false;
        hideAndScheduleRelease();
    }
    updateMceSubscription();
}

void OverlayController::dismissAll()
{
    m_shareProxyActive = false;
    if (!m_stagedImages.isEmpty()) {
        m_stagedImages.clear();
        rebuildStagedImagesCache();
        emit stagedImagesChanged();
    }
    if (m_view && m_view->rootObject()) {
        QMetaObject::invokeMethod(m_view->rootObject(), "resetUiState");
    }
    hideAndScheduleRelease();
    updateMceSubscription();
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
    if (m_mode == QLatin1String(SnapShare::MODE_OVERLAY)) {
        m_lastNotificationId = 0;
        disconnectNotificationListener();
    }
    if (m_mode == QLatin1String(SnapShare::MODE_NOTIFICATION) && !m_shareProxyActive) {
        m_pendingPresentOnDisplayCheck = false;
        hideAndScheduleRelease();
    } else if (!m_stagedImages.isEmpty() && !m_displayOff) {
        presentOverlay();
    }
    updateMceSubscription();
}

void OverlayController::setWatchedDirs(const QStringList &dirs)
{
    const QStringList requested = normalizeWatchedDirs(dirs);
    if (m_watcher) {
        m_watcher->setWatchedDirectories(requested);
    }
    const QStringList effective = m_watcher ? m_watcher->watchedDirectories() : requested;
    if (m_watchedDirs == effective) {
        return;
    }
    m_watchedDirs = effective;
    saveSettings();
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
    if (!m_overlayVisible && m_view) {
        m_releaseViewTimer.start();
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
    if (m_displayOff) {
        if (m_overlayVisible) {
            hideAndScheduleRelease();
        }
        if (m_view) {
            m_releaseViewTimer.stop();
            releaseView();
        }
        return;
    }

    if (!m_stagedImages.isEmpty()
        && (m_shareProxyActive
            || m_mode == QLatin1String(SnapShare::MODE_OVERLAY)
            || m_mode == QLatin1String(SnapShare::MODE_BOTH))) {
        presentOverlay();
    }
}

void OverlayController::onNotificationActionInvoked(uint id, const QString &actionKey)
{
    if (m_lastNotificationId != 0
        && id == m_lastNotificationId
        && actionKey == QLatin1String("default")) {
        m_lastNotificationId = 0;
        disconnectNotificationListener();
        triggerShare();
    }
}

void OverlayController::onNotificationClosed(uint id, uint)
{
    if (m_lastNotificationId != 0 && id == m_lastNotificationId) {
        m_lastNotificationId = 0;
        disconnectNotificationListener();
    }
}

void OverlayController::onWatcherDirectoriesChanged(const QStringList &dirs)
{
    if (m_watchedDirs == dirs) {
        return;
    }
    m_watchedDirs = dirs;
    saveSettings();
    emit watchedDirsChanged(m_watchedDirs);
}

void OverlayController::releaseView()
{
    if (m_overlayVisible || !m_view) {
        return;
    }
    if (QQmlEngine *engine = m_view->engine()) {
        engine->clearComponentCache();
    }
    m_view->close();
    m_view->releaseResources();
    m_view->deleteLater();
    m_view = nullptr;
    updateMceSubscription();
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
    const QStringList effective = m_watcher->watchedDirectories();
    if (m_watchedDirs != effective) {
        m_watchedDirs = effective;
        saveSettings();
        emit watchedDirsChanged(m_watchedDirs);
    }
}

void OverlayController::updateMceSubscription()
{
    const bool overlayEligible = !m_stagedImages.isEmpty()
        && (m_shareProxyActive
            || m_mode == QLatin1String(SnapShare::MODE_OVERLAY)
            || m_mode == QLatin1String(SnapShare::MODE_BOTH));
    const bool needMce = overlayEligible || (m_view != nullptr);
    if (needMce == m_mceSubscribed) {
        return;
    }

    QDBusConnection sysBus = QDBusConnection::systemBus();
    if (needMce) {
        m_mceSubscribed = true;
        m_mceQueryInFlight = true;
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
            m_mceQueryInFlight = false;
            const bool pendingPresent = m_pendingPresentOnDisplayCheck;
            m_pendingPresentOnDisplayCheck = false;
            if (m_mceSubscribed) {
                if (reply.isValid()) {
                    onDisplayStatusChanged(reply.value());
                }
                if (pendingPresent && !m_displayOff && !m_stagedImages.isEmpty()) {
                    presentOverlay();
                }
            }
            w->deleteLater();
        });
    } else {
        m_mceSubscribed = false;
        m_mceQueryInFlight = false;
        m_pendingPresentOnDisplayCheck = false;
        m_displayOff = false;
        sysBus.disconnect(
            QStringLiteral("com.nokia.mce"),
            QStringLiteral("/com/nokia/mce/signal"),
            QStringLiteral("com.nokia.mce.signal"),
            QStringLiteral("display_status_ind"),
            this,
            SLOT(onDisplayStatusChanged(QString))
        );
    }
}

void OverlayController::connectNotificationListener()
{
    if (m_notifListenerConnected) {
        return;
    }
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("/org/freedesktop/Notifications"),
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("ActionInvoked"),
        this,
        SLOT(onNotificationActionInvoked(uint,QString))
    );
    bus.connect(
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("/org/freedesktop/Notifications"),
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("NotificationClosed"),
        this,
        SLOT(onNotificationClosed(uint,uint))
    );
    m_notifListenerConnected = true;
}

void OverlayController::disconnectNotificationListener()
{
    if (!m_notifListenerConnected) {
        return;
    }
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.disconnect(
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("/org/freedesktop/Notifications"),
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("ActionInvoked"),
        this,
        SLOT(onNotificationActionInvoked(uint,QString))
    );
    bus.disconnect(
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("/org/freedesktop/Notifications"),
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("NotificationClosed"),
        this,
        SLOT(onNotificationClosed(uint,uint))
    );
    m_notifListenerConnected = false;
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
        << static_cast<quint32>(m_lastNotificationId)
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
        if (reply.isValid() && reply.value() != 0
            && m_mode != QLatin1String(SnapShare::MODE_OVERLAY)) {
            m_lastNotificationId = reply.value();
            connectNotificationListener();
        }
        w->deleteLater();
    });
}

bool OverlayController::stageImageFile(const QString &filePath, const QString &hintMimeType)
{
    const QFileInfo fi(filePath);
    if (!fi.exists() || !fi.isFile() || !fi.isReadable()) {
        return false;
    }

    const QString absPath = fi.absoluteFilePath();
    const bool mimeIsImage = hintMimeType.startsWith(QLatin1String("image/"), Qt::CaseInsensitive);
    if (!PhotoWatcher::isSupportedImageFile(absPath)
        && !mimeIsImage
        && QImageReader::imageFormat(absPath).isEmpty()) {
        return false;
    }

    QString mimeType = PhotoWatcher::detectMimeType(absPath);
    if (mimeType == QLatin1String("image/*") && mimeIsImage) {
        mimeType = hintMimeType;
    }

    m_lastPhotoPath = absPath;
    m_lastMimeType = mimeType;
    emit lastPhotoChanged(absPath, mimeType);
    emit photoDetected(absPath);

    for (int i = 0; i < m_stagedImages.size(); ++i) {
        if (m_stagedImages.at(i).filePath == absPath) {
            if (i != 0) {
                m_stagedImages.move(i, 0);
                rebuildStagedImagesCache();
                emit stagedImagesChanged();
            }
            updateMceSubscription();
            return true;
        }
    }

    StagedImage entry;
    entry.filePath = absPath;
    entry.fileName = fi.fileName();
    entry.mimeType = mimeType;
    m_stagedImages.prepend(entry);
    while (m_stagedImages.size() > kMaxStagedImages) {
        m_stagedImages.removeLast();
    }
    rebuildStagedImagesCache();
    emit stagedImagesChanged();
    updateMceSubscription();
    return true;
}

void OverlayController::presentOverlay()
{
    if (m_stagedImages.isEmpty() || m_displayOff) {
        return;
    }
    updateMceSubscription();
    if (m_mceQueryInFlight && !m_view) {
        m_pendingPresentOnDisplayCheck = true;
        return;
    }
    m_releaseViewTimer.stop();
    ensureViewCreated();
    if (!m_view) {
        return;
    }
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
    if (m_view->rootObject()) {
        QMetaObject::invokeMethod(m_view->rootObject(), "syncMaskNow");
    }
    applyInputMask();
}

void OverlayController::hideAndScheduleRelease()
{
    m_pendingPresentOnDisplayCheck = false;
    if (m_overlayVisible) {
        m_overlayVisible = false;
        emit overlayVisibleChanged(false);
    }
    m_buttonRect = QRect();
    m_panelRect = QRect();
    if (m_view) {
        if (m_view->isVisible()) {
            m_view->hide();
        }
        m_releaseViewTimer.start();
    }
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
    updateMceSubscription();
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
    QRegion mask;
    if (m_buttonRect.isValid() && !m_buttonRect.isEmpty()) {
        mask += m_buttonRect;
    }
    if (m_panelRect.isValid() && !m_panelRect.isEmpty()) {
        mask += m_panelRect;
    }
    if (!mask.isEmpty()) {
        m_view->setMask(mask);
    } else {
        m_view->setMask(QRegion(0, 0, 1, 1));
    }
}
