#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QStringList>
#include <QTimer>

class QSocketNotifier;

class PhotoWatcher : public QObject
{
    Q_OBJECT

public:
    explicit PhotoWatcher(QObject *parent = nullptr);
    ~PhotoWatcher() override;

    void setWatchedDirectories(const QStringList &dirs);
    QStringList watchedDirectories() const;

    static QString defaultCameraDirectory();
    static QString defaultScreenshotsDirectory();
    static QString defaultDownloadsDirectory();
    static QString normalizeDirectoryPath(const QString &dirPath);
    static bool isAccessibleDirectory(const QString &dirPath);
    static bool isSupportedImageFile(const QString &filePath);
    static QString detectMimeType(const QString &filePath);
    static bool createSamplePhoto(const QString &filePath, const QString &label = QString());

signals:
    void photoCaptured(const QString &filePath, const QString &mimeType);
    void watchedDirectoriesChanged(const QStringList &dirs);

private slots:
    void onInotifyActivated();
    void onRetryTimeout();

private:
    struct PendingEntry {
        int attempts = 0;
        qint64 nextCheckMs = 0;
    };

    void clearWatches();
    void handleCandidateFile(const QString &filePath);
    void scheduleRetry(const QString &filePath);
    void rescheduleRetryTimer();
    void clearPending(const QString &filePath);
    void clearPendingForDirectory(const QString &absDir);
    void clearAllPending();

    int m_inotifyFd = -1;
    QSocketNotifier *m_notifier = nullptr;
    QElapsedTimer m_clock;
    QTimer m_retryTimer;
    QStringList m_dirs;
    QHash<int, QString> m_wdToDir;
    QHash<QString, PendingEntry> m_pending;
};
