#pragma once

#include <QHash>
#include <QObject>
#include <QStringList>

class QSocketNotifier;
class QTimer;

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
    static bool isSupportedImageFile(const QString &filePath);
    static QString detectMimeType(const QString &filePath);
    static bool createSamplePhoto(const QString &filePath, const QString &label = QString());

signals:
    void photoCaptured(const QString &filePath, const QString &mimeType);

private slots:
    void onInotifyActivated();
    void checkPendingFile(const QString &filePath);

private:
    struct PendingEntry {
        int attempts = 0;
        QTimer *timer = nullptr;
    };

    void clearWatches();
    void handleCandidateFile(const QString &filePath);
    void scheduleRetry(const QString &filePath);
    void clearPending(const QString &filePath);
    void clearAllPending();

    int m_inotifyFd = -1;
    QSocketNotifier *m_notifier = nullptr;
    QStringList m_dirs;
    QHash<int, QString> m_wdToDir;
    QHash<QString, PendingEntry> m_pending;
};
