#pragma once

#include "PhotoWatcher.h"
#include "SnapShareConstants.h"

#include <QDBusContext>
#include <QObject>
#include <QPoint>
#include <QRect>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

class QQuickView;
class OverlayController;

class ShareReceiver : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.sailfishos.share")

public:
    explicit ShareReceiver(OverlayController *controller, QObject *parent = nullptr);

public slots:
    void share(const QVariantMap &configuration);

private:
    OverlayController *m_controller = nullptr;
};

class OverlayController : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bitsandpixels.snapshare")

    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY modeChanged)
    Q_PROPERTY(QStringList watchedDirs READ watchedDirs WRITE setWatchedDirs NOTIFY watchedDirsChanged)
    Q_PROPERTY(QString lastPhotoPath READ lastPhotoPath NOTIFY lastPhotoChanged)
    Q_PROPERTY(QString lastMimeType READ lastMimeType NOTIFY lastPhotoChanged)
    Q_PROPERTY(bool overlayVisible READ overlayVisible NOTIFY overlayVisibleChanged)
    Q_PROPERTY(int shareCount READ shareCount NOTIFY shareCountChanged)
    Q_PROPERTY(QVariantList stagedImages READ stagedImages NOTIFY stagedImagesChanged)
    Q_PROPERTY(int stagedCount READ stagedCount NOTIFY stagedImagesChanged)
    Q_PROPERTY(int buttonX READ buttonX NOTIFY buttonPosChanged)
    Q_PROPERTY(int buttonY READ buttonY NOTIFY buttonPosChanged)

public:
    explicit OverlayController(PhotoWatcher *watcher, QObject *parent = nullptr);
    ~OverlayController() override;

    bool init();
    ShareReceiver *shareReceiver() const;

    QString mode() const;
    QStringList watchedDirs() const;
    QString lastPhotoPath() const;
    QString lastMimeType() const;
    bool overlayVisible() const;
    int shareCount() const;
    QVariantList stagedImages() const;
    int stagedCount() const;
    int buttonX() const;
    int buttonY() const;

    bool receiveShareConfiguration(const QVariantMap &configuration);

    Q_INVOKABLE QString stagedFilePath(int index) const;
    Q_INVOKABLE void setInteractiveRect(int x, int y, int width, int height);
    Q_INVOKABLE void setInteractiveRects(int bx, int by, int bw, int bh,
                                         int px, int py, int pw, int ph);
    Q_INVOKABLE void saveButtonPosition(int x, int y);
    Q_INVOKABLE void notifyOverlayDismissed();
    Q_INVOKABLE void notifyShareTriggered(const QString &filePath);

public slots:
    QString statusJson() const;
    void showPhoto(const QString &filePath);
    void dismiss();
    void dismissImage(const QString &filePath);
    void dismissAll();
    void setMode(const QString &mode);
    void setWatchedDirs(const QStringList &dirs);
    void triggerShare();
    QString simulatePhoto();
    void quit();

signals:
    void modeChanged(const QString &mode);
    void watchedDirsChanged(const QStringList &dirs);
    void lastPhotoChanged(const QString &filePath, const QString &mimeType);
    void overlayVisibleChanged(bool visible);
    void stagedImagesChanged();
    void buttonPosChanged();
    void photoDetected(const QString &filePath);
    void shareTriggered(const QString &filePath);
    void shareCountChanged(int count);

private slots:
    void onDisplayStatusChanged(const QString &status);
    void onNotificationActionInvoked(uint id, const QString &actionKey);
    void onNotificationClosed(uint id, uint reason);
    void onWatcherDirectoriesChanged(const QStringList &dirs);
    void releaseView();

private:
    struct StagedImage {
        QString filePath;
        QString fileName;
        QString mimeType;
    };

    void loadSettings();
    void saveSettings() const;
    void updateWatchedDirectories();
    void updateMceSubscription();
    void connectNotificationListener();
    void disconnectNotificationListener();
    void publishNotification(const QString &filePath, const QString &fileName);
    bool stageImageFile(const QString &filePath, const QString &hintMimeType = QString());
    void rebuildStagedImagesCache();
    void presentOverlay();
    void hideAndScheduleRelease();
    void ensureViewCreated();
    void applyWindowCategory();
    void applyInputMask();

    PhotoWatcher *m_watcher = nullptr;
    ShareReceiver *m_shareReceiver = nullptr;
    QQuickView *m_view = nullptr;
    QTimer m_releaseViewTimer;
    QString m_mode = QString::fromLatin1(SnapShare::MODE_OVERLAY);
    QStringList m_watchedDirs;
    QString m_lastPhotoPath;
    QString m_lastMimeType;
    QList<StagedImage> m_stagedImages;
    QVariantList m_cachedStagedImages;
    bool m_overlayVisible = false;
    bool m_shareProxyActive = false;
    bool m_displayOff = false;
    bool m_mceSubscribed = false;
    bool m_mceQueryInFlight = false;
    bool m_pendingPresentOnDisplayCheck = false;
    bool m_notifListenerConnected = false;
    uint m_lastNotificationId = 0;
    QRect m_buttonRect;
    QRect m_panelRect;
    QPoint m_buttonPos = QPoint(-1, -1);
    int m_shareCount = 0;
};
