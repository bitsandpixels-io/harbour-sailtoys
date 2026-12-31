#pragma once

#include "PhotoWatcher.h"
#include "SnapShareConstants.h"

#include <QObject>
#include <QRect>
#include <QString>
#include <QTimer>

class QQuickView;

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

public:
    explicit OverlayController(PhotoWatcher *watcher, QObject *parent = nullptr);
    ~OverlayController() override;

    bool init();

    QString mode() const;
    QStringList watchedDirs() const;
    QString lastPhotoPath() const;
    QString lastMimeType() const;
    bool overlayVisible() const;
    int shareCount() const;

    Q_INVOKABLE void setInteractiveRect(int x, int y, int width, int height);
    Q_INVOKABLE void notifyOverlayDismissed();
    Q_INVOKABLE void notifyShareTriggered(const QString &filePath);

public slots:
    QString statusJson() const;
    void showPhoto(const QString &filePath);
    void dismiss();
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
    void photoDetected(const QString &filePath);
    void shareTriggered(const QString &filePath);
    void shareCountChanged(int count);

private slots:
    void onDisplayStatusChanged(const QString &status);
    void onNotificationActionInvoked(uint id, const QString &actionKey);
    void releaseView();

private:
    void loadSettings();
    void saveSettings() const;
    void updateWatchedDirectories();
    void setupMceMonitoring();
    void setupNotificationListener();
    void publishNotification(const QString &filePath, const QString &fileName);
    void ensureViewCreated();
    void applyWindowCategory();
    void applyInputMask();
    void triggerOverlayInQml(const QString &filePath, const QString &mimeType);

    PhotoWatcher *m_watcher = nullptr;
    QQuickView *m_view = nullptr;
    QTimer m_releaseViewTimer;
    QString m_mode = QString::fromLatin1(SnapShare::MODE_OVERLAY);
    QStringList m_watchedDirs;
    QString m_lastPhotoPath;
    QString m_lastMimeType;
    bool m_overlayVisible = false;
    bool m_displayOff = false;
    uint m_lastNotificationId = 0;
    QRect m_interactiveRect;
    int m_shareCount = 0;
};
