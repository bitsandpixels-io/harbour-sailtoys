#pragma once

#include <QDBusServiceWatcher>
#include <QObject>
#include <QString>
#include <QStringList>

class AppController : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool daemonRunning READ daemonRunning NOTIFY stateChanged)
    Q_PROPERTY(bool serviceEnabled READ serviceEnabled NOTIFY stateChanged)
    Q_PROPERTY(QString mode READ mode NOTIFY stateChanged)
    Q_PROPERTY(bool watchScreenshots READ watchScreenshots NOTIFY stateChanged)
    Q_PROPERTY(QString lastPhotoPath READ lastPhotoPath NOTIFY stateChanged)
    Q_PROPERTY(QString lastMimeType READ lastMimeType NOTIFY stateChanged)
    Q_PROPERTY(bool overlayVisible READ overlayVisible NOTIFY stateChanged)
    Q_PROPERTY(int shareCount READ shareCount NOTIFY stateChanged)
    Q_PROPERTY(QStringList watchedDirs READ watchedDirs NOTIFY stateChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY stateChanged)
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)

public:
    explicit AppController(QObject *parent = nullptr);

    bool active() const;
    void setActive(bool active);
    bool daemonRunning() const;
    bool serviceEnabled() const;
    QString mode() const;
    bool watchScreenshots() const;
    QString lastPhotoPath() const;
    QString lastMimeType() const;
    bool overlayVisible() const;
    int shareCount() const;
    QStringList watchedDirs() const;
    QString statusMessage() const;

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void startDaemon();
    Q_INVOKABLE void stopDaemon();
    Q_INVOKABLE void setServiceEnabled(bool enabled);
    Q_INVOKABLE void setMode(const QString &mode);
    Q_INVOKABLE void setWatchScreenshots(bool enabled);
    Q_INVOKABLE void simulateNewPhoto();
    Q_INVOKABLE void dismissOverlay();

signals:
    void stateChanged();
    void activeChanged();

private slots:
    void onModeChanged(const QString &mode);
    void onWatchScreenshotsChanged(bool enabled);
    void onLastPhotoChanged(const QString &filePath, const QString &mimeType);
    void onOverlayVisibleChanged(bool visible);
    void onShareCountChanged(int count);

private:
    void connectDaemonSignals();
    void queryUnitFileState();
    void queryDaemonStatus();
    void reloadSystemdAndQueryUnitState();
    void simulatePhotoOfflineFallback();

    QDBusServiceWatcher *m_serviceWatcher = nullptr;
    bool m_active = true;
    bool m_dirty = false;
    bool m_daemonRunning = false;
    bool m_serviceEnabled = false;
    QString m_mode = QStringLiteral("overlay");
    bool m_watchScreenshots = false;
    QString m_lastPhotoPath;
    QString m_lastMimeType = QStringLiteral("image/png");
    bool m_overlayVisible = false;
    int m_shareCount = 0;
    QStringList m_watchedDirs;
    QString m_statusMessage;
};
