#pragma once

#include <QDBusServiceWatcher>
#include <QObject>
#include <QString>
#include <QStringList>

class AppController : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool daemonRunning READ daemonRunning NOTIFY daemonRunningChanged)
    Q_PROPERTY(bool serviceEnabled READ serviceEnabled NOTIFY serviceEnabledChanged)
    Q_PROPERTY(QString mode READ mode NOTIFY modeChanged)
    Q_PROPERTY(bool overlayVisible READ overlayVisible NOTIFY overlayVisibleChanged)
    Q_PROPERTY(QStringList watchedDirs READ watchedDirs NOTIFY watchedDirsChanged)
    Q_PROPERTY(QString defaultCameraDir READ defaultCameraDir CONSTANT)
    Q_PROPERTY(QString defaultScreenshotsDir READ defaultScreenshotsDir CONSTANT)
    Q_PROPERTY(QString defaultDownloadsDir READ defaultDownloadsDir CONSTANT)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY errorMessageChanged)
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)

public:
    explicit AppController(QObject *parent = nullptr);
    ~AppController() override;

    bool active() const;
    void setActive(bool active);
    bool daemonRunning() const;
    bool serviceEnabled() const;
    QString mode() const;
    bool overlayVisible() const;
    QStringList watchedDirs() const;
    QString defaultCameraDir() const;
    QString defaultScreenshotsDir() const;
    QString defaultDownloadsDir() const;
    QString errorMessage() const;

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void startDaemon();
    Q_INVOKABLE void stopDaemon();
    Q_INVOKABLE void setServiceEnabled(bool enabled);
    Q_INVOKABLE void setMode(const QString &mode);
    Q_INVOKABLE void setWatchedDirs(const QStringList &dirs);
    Q_INVOKABLE bool addWatchedDir(const QString &dir);
    Q_INVOKABLE void removeWatchedDir(const QString &dir);
    Q_INVOKABLE void resetWatchedDirs();
    Q_INVOKABLE void clearError();
    Q_INVOKABLE void simulateNewPhoto();
    Q_INVOKABLE void dismissOverlay();

signals:
    void daemonRunningChanged();
    void serviceEnabledChanged();
    void modeChanged();
    void overlayVisibleChanged();
    void watchedDirsChanged();
    void activeChanged();
    void errorMessageChanged();

private slots:
    void onModeChanged(const QString &mode);
    void onWatchedDirsChanged(const QStringList &dirs);
    void onOverlayVisibleChanged(bool visible);

private:
    void connectDaemonSignals();
    void disconnectDaemonSignals();
    void setDaemonRunningInternal(bool running);
    void setServiceEnabledInternal(bool enabled);
    void setModeInternal(const QString &mode);
    void setOverlayVisibleInternal(bool visible);
    void setWatchedDirsInternal(const QStringList &dirs);
    void queryUnitFileState();
    void queryDaemonStatus();
    void reloadSystemdAndQueryUnitState();
    void loadLocalSettings();
    void saveLocalSettings() const;
    void simulatePhotoOfflineFallback();

    QDBusServiceWatcher *m_serviceWatcher = nullptr;
    bool m_active = true;
    bool m_dirty = false;
    bool m_refreshedOnce = false;
    bool m_daemonSignalsConnected = false;
    bool m_daemonRunning = false;
    bool m_serviceEnabled = false;
    QString m_mode = QStringLiteral("overlay");
    bool m_overlayVisible = false;
    QStringList m_watchedDirs;
    QString m_errorMessage;
};
