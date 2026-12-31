#include "PhotoWatcher.h"

#include <QColor>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QImage>
#include <QImageReader>
#include <QPainter>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QTimer>

#include <cerrno>
#include <limits>
#include <sys/inotify.h>
#include <unistd.h>

namespace {
constexpr int kMaxRetryAttempts = 3;
constexpr int kRetryDelaysMs[kMaxRetryAttempts] = { 200, 600, 1500 };
constexpr int kMaxPendingFiles = 16;
constexpr qint64 kRetryCoalesceWindowMs = 25;
constexpr uint32_t kWatchMask = IN_CLOSE_WRITE | IN_MOVED_TO | IN_DELETE_SELF | IN_MOVE_SELF;

QByteArray probeImageFormat(const QString &filePath)
{
    QImageReader reader(filePath);
    reader.setDecideFormatFromContent(true);
    return reader.format().toLower();
}
} // namespace

PhotoWatcher::PhotoWatcher(QObject *parent)
    : QObject(parent)
{
    m_clock.start();
    m_retryTimer.setSingleShot(true);
    m_retryTimer.setTimerType(Qt::CoarseTimer);
    connect(&m_retryTimer, &QTimer::timeout, this, &PhotoWatcher::onRetryTimeout);

    m_inotifyFd = ::inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (m_inotifyFd < 0) {
        qWarning() << "PhotoWatcher: inotify_init1 failed:" << errno;
        return;
    }

    m_notifier = new QSocketNotifier(m_inotifyFd, QSocketNotifier::Read, this);
    m_notifier->setEnabled(false);
    connect(m_notifier, SIGNAL(activated(int)),
            this, SLOT(onInotifyActivated()));
}

PhotoWatcher::~PhotoWatcher()
{
    clearAllPending();
    clearWatches();

    if (m_notifier) {
        m_notifier->setEnabled(false);
        delete m_notifier;
        m_notifier = nullptr;
    }
    if (m_inotifyFd >= 0) {
        ::close(m_inotifyFd);
        m_inotifyFd = -1;
    }
}

void PhotoWatcher::setWatchedDirectories(const QStringList &dirs)
{
    QStringList nextDirs;
    QStringList absNextDirs;
    for (const QString &rawDir : dirs) {
        const QString cleanDir = normalizeDirectoryPath(rawDir);
        if (cleanDir.isEmpty()) {
            continue;
        }
        const QString absPath = QDir(cleanDir).absolutePath();
        if (!absNextDirs.contains(absPath)) {
            nextDirs.append(cleanDir);
            absNextDirs.append(absPath);
        }
    }

    if (nextDirs == m_dirs && (!m_dirs.isEmpty() || m_wdToDir.isEmpty())) {
        return;
    }

    // Remove watches and pending file retries only for directories no longer watched.
    if (m_inotifyFd >= 0) {
        QList<int> toRemove;
        for (auto it = m_wdToDir.constBegin(); it != m_wdToDir.constEnd(); ++it) {
            if (!absNextDirs.contains(it.value())) {
                toRemove.append(it.key());
            }
        }
        for (int wd : toRemove) {
            const QString removedDir = m_wdToDir.take(wd);
            ::inotify_rm_watch(m_inotifyFd, wd);
            clearPendingForDirectory(removedDir);
        }
    }

    const QStringList autoCreateDefaults = {
        defaultCameraDirectory(),
        defaultScreenshotsDirectory(),
        defaultDownloadsDirectory()
    };

    QStringList activeDirs;
    for (const QString &cleanDir : nextDirs) {
        QDir dir(cleanDir);
        if (!dir.exists() && autoCreateDefaults.contains(cleanDir)) {
            dir.mkpath(QStringLiteral("."));
        }
        if (!isAccessibleDirectory(cleanDir)) {
            qWarning() << "PhotoWatcher: directory is not accessible:" << cleanDir;
            continue;
        }

        const QString absPath = dir.absolutePath();
        bool watched = false;
        for (auto it = m_wdToDir.constBegin(); it != m_wdToDir.constEnd(); ++it) {
            if (it.value() == absPath) {
                watched = true;
                break;
            }
        }
        if (!watched && m_inotifyFd >= 0) {
            const QByteArray encoded = QFile::encodeName(absPath);
            const int wd = ::inotify_add_watch(m_inotifyFd, encoded.constData(), kWatchMask);
            if (wd >= 0) {
                m_wdToDir.insert(wd, absPath);
                watched = true;
            } else {
                qWarning() << "PhotoWatcher: inotify_add_watch failed for" << cleanDir << "errno:" << errno;
            }
        }

        if (watched) {
            activeDirs.append(cleanDir);
        }
    }

    m_dirs = activeDirs;
    if (m_notifier) {
        m_notifier->setEnabled(!m_wdToDir.isEmpty());
    }
}

QStringList PhotoWatcher::watchedDirectories() const
{
    return m_dirs;
}

QString PhotoWatcher::defaultCameraDirectory()
{
    const QByteArray overrideEnv = qgetenv("SNAPSHARE_WATCH_DIR");
    if (!overrideEnv.isEmpty()) {
        return QDir::cleanPath(QString::fromLocal8Bit(overrideEnv));
    }
    QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (pictures.isEmpty()) {
        pictures = QDir::homePath() + QStringLiteral("/Pictures");
    }
    return QDir::cleanPath(pictures + QStringLiteral("/Camera"));
}

QString PhotoWatcher::defaultScreenshotsDirectory()
{
    QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (pictures.isEmpty()) {
        pictures = QDir::homePath() + QStringLiteral("/Pictures");
    }
    return QDir::cleanPath(pictures + QStringLiteral("/Screenshots"));
}

QString PhotoWatcher::defaultDownloadsDirectory()
{
    QString downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (downloads.isEmpty()) {
        downloads = QDir::homePath() + QStringLiteral("/Downloads");
    }
    return QDir::cleanPath(downloads);
}

QString PhotoWatcher::normalizeDirectoryPath(const QString &dirPath)
{
    QString trimmed = dirPath.trimmed();
    if (trimmed.isEmpty()) {
        return QString();
    }
    if (trimmed == QLatin1String("~")) {
        trimmed = QDir::homePath();
    } else if (trimmed.startsWith(QLatin1String("~/"))) {
        trimmed = QDir::homePath() + trimmed.mid(1);
    }
    return QDir::cleanPath(trimmed);
}

bool PhotoWatcher::isAccessibleDirectory(const QString &dirPath)
{
    const QString clean = normalizeDirectoryPath(dirPath);
    if (clean.isEmpty()) {
        return false;
    }
    const QFileInfo fi(clean);
    if (!fi.exists() || !fi.isDir()) {
        return false;
    }
    const QByteArray encoded = QFile::encodeName(fi.absoluteFilePath());
    return ::access(encoded.constData(), R_OK | X_OK) == 0;
}

bool PhotoWatcher::isSupportedImageFile(const QString &filePath)
{
    const QFileInfo fi(filePath);
    const QString name = fi.fileName();
    if (name.isEmpty() || name.startsWith(QLatin1Char('.'))) {
        return false;
    }
    const QString suffix = fi.suffix().toLower();
    return suffix == QLatin1String("jpg")
        || suffix == QLatin1String("jpeg")
        || suffix == QLatin1String("png")
        || suffix == QLatin1String("webp");
}

QString PhotoWatcher::detectMimeType(const QString &filePath)
{
    const QString suffix = QFileInfo(filePath).suffix().toLower();
    if (suffix == QLatin1String("jpg") || suffix == QLatin1String("jpeg")) {
        return QStringLiteral("image/jpeg");
    }
    if (suffix == QLatin1String("png")) {
        return QStringLiteral("image/png");
    }
    if (suffix == QLatin1String("webp")) {
        return QStringLiteral("image/webp");
    }
    const QByteArray fmt = QImageReader::imageFormat(filePath).toLower();
    if (fmt == "jpeg" || fmt == "jpg") {
        return QStringLiteral("image/jpeg");
    }
    if (fmt == "png") {
        return QStringLiteral("image/png");
    }
    return QStringLiteral("image/*");
}

bool PhotoWatcher::createSamplePhoto(const QString &filePath, const QString &label)
{
    const QFileInfo fi(filePath);
    QDir().mkpath(fi.absolutePath());

    QImage img(640, 480, QImage::Format_ARGB32);
    img.fill(QColor(14, 118, 148));

    QPainter painter(&img);
    painter.setRenderHint(QPainter::Antialiasing, true);

    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(94, 224, 212, 220));
    painter.drawEllipse(QPoint(320, 210), 110, 110);

    painter.setBrush(QColor(255, 200, 87, 235));
    painter.drawEllipse(QPoint(480, 120), 42, 42);

    painter.setPen(QColor(255, 255, 255));
    QFont font;
    font.setPixelSize(34);
    font.setBold(true);
    painter.setFont(font);
    const QString caption = label.isEmpty()
        ? QStringLiteral("SnapShare %1").arg(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss")))
        : label;
    painter.drawText(QRect(24, 350, 592, 96), Qt::AlignCenter, caption);
    painter.end();

    const QString suffix = fi.suffix().toLower();
    const char *format = (suffix == QLatin1String("jpg") || suffix == QLatin1String("jpeg"))
        ? "JPEG"
        : "PNG";
    return img.save(filePath, format, 92);
}

void PhotoWatcher::clearWatches()
{
    if (m_inotifyFd >= 0) {
        for (auto it = m_wdToDir.constBegin(); it != m_wdToDir.constEnd(); ++it) {
            ::inotify_rm_watch(m_inotifyFd, it.key());
        }
    }
    m_wdToDir.clear();
}

void PhotoWatcher::onInotifyActivated()
{
    if (m_inotifyFd < 0) {
        return;
    }

    bool dirsPruned = false;
    alignas(struct inotify_event) char buffer[4096];
    for (;;) {
        const ssize_t bytesRead = ::read(m_inotifyFd, buffer, sizeof(buffer));
        if (bytesRead < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if (bytesRead == 0) {
            break;
        }

        const char *ptr = buffer;
        const char *end = buffer + bytesRead;
        while (ptr < end) {
            const auto *event = reinterpret_cast<const struct inotify_event *>(ptr);
            const size_t step = sizeof(struct inotify_event) + event->len;

            if (event->mask & (IN_DELETE_SELF | IN_MOVE_SELF | IN_IGNORED)) {
                if (!(event->mask & IN_IGNORED)) {
                    ::inotify_rm_watch(m_inotifyFd, event->wd);
                }
                const QString removedDir = m_wdToDir.take(event->wd);
                if (!removedDir.isEmpty()) {
                    clearPendingForDirectory(removedDir);
                    for (int i = m_dirs.size() - 1; i >= 0; --i) {
                        if (QDir(m_dirs.at(i)).absolutePath() == removedDir) {
                            m_dirs.removeAt(i);
                            dirsPruned = true;
                        }
                    }
                }
                if (m_notifier && m_wdToDir.isEmpty()) {
                    m_notifier->setEnabled(false);
                }
            } else if ((event->mask & (IN_CLOSE_WRITE | IN_MOVED_TO))
                       && !(event->mask & IN_ISDIR)
                       && event->len > 0) {
                const auto dirIt = m_wdToDir.constFind(event->wd);
                if (dirIt != m_wdToDir.constEnd()) {
                    const QString fileName = QFile::decodeName(event->name);
                    const QString fullPath = QDir(dirIt.value()).absoluteFilePath(fileName);
                    if (isSupportedImageFile(fullPath)) {
                        handleCandidateFile(fullPath);
                    }
                }
            }

            ptr += step;
        }
    }

    if (dirsPruned) {
        emit watchedDirectoriesChanged(m_dirs);
    }
}

void PhotoWatcher::handleCandidateFile(const QString &filePath)
{
    clearPending(filePath);

    const QFileInfo fi(filePath);
    if (!fi.exists() || !fi.isReadable()) {
        return;
    }

    if (!probeImageFormat(filePath).isEmpty()) {
        emit photoCaptured(filePath, detectMimeType(filePath));
        return;
    }

    scheduleRetry(filePath);
}

void PhotoWatcher::scheduleRetry(const QString &filePath)
{
    if (!m_pending.contains(filePath) && m_pending.size() >= kMaxPendingFiles) {
        // Evict the entry with the most attempts (or earliest due time) to keep retries bounded.
        QString victimKey;
        int maxAttempts = -1;
        qint64 earliestDue = std::numeric_limits<qint64>::max();
        for (auto it = m_pending.constBegin(); it != m_pending.constEnd(); ++it) {
            if (it->attempts > maxAttempts
                || (it->attempts == maxAttempts && it->nextCheckMs < earliestDue)) {
                maxAttempts = it->attempts;
                earliestDue = it->nextCheckMs;
                victimKey = it.key();
            }
        }
        if (!victimKey.isEmpty()) {
            m_pending.remove(victimKey);
        }
    }

    PendingEntry entry;
    entry.attempts = 0;
    entry.nextCheckMs = m_clock.elapsed() + kRetryDelaysMs[0];
    m_pending.insert(filePath, entry);
    rescheduleRetryTimer();
}

void PhotoWatcher::rescheduleRetryTimer()
{
    if (m_pending.isEmpty()) {
        m_retryTimer.stop();
        return;
    }

    const qint64 now = m_clock.elapsed();
    qint64 minNext = std::numeric_limits<qint64>::max();
    for (auto it = m_pending.constBegin(); it != m_pending.constEnd(); ++it) {
        if (it->nextCheckMs < minNext) {
            minNext = it->nextCheckMs;
        }
    }

    const int delayMs = static_cast<int>(qMax<qint64>(20, minNext - now));
    m_retryTimer.start(delayMs);
}

void PhotoWatcher::onRetryTimeout()
{
    if (m_pending.isEmpty()) {
        return;
    }

    const qint64 now = m_clock.elapsed();
    QStringList duePaths;
    for (auto it = m_pending.constBegin(); it != m_pending.constEnd(); ++it) {
        if (it->nextCheckMs <= now + kRetryCoalesceWindowMs) {
            duePaths.append(it.key());
        }
    }

    QStringList capturedPaths;
    for (const QString &filePath : duePaths) {
        auto it = m_pending.find(filePath);
        if (it == m_pending.end()) {
            continue;
        }

        const QFileInfo fi(filePath);
        if (!fi.exists() || !fi.isReadable()) {
            m_pending.erase(it);
            continue;
        }

        if (!probeImageFormat(filePath).isEmpty()) {
            m_pending.erase(it);
            capturedPaths.append(filePath);
            continue;
        }

        it->attempts += 1;
        if (it->attempts >= kMaxRetryAttempts) {
            m_pending.erase(it);
        } else {
            it->nextCheckMs = now + kRetryDelaysMs[it->attempts];
        }
    }

    rescheduleRetryTimer();

    for (const QString &filePath : capturedPaths) {
        emit photoCaptured(filePath, detectMimeType(filePath));
    }
}

void PhotoWatcher::clearPending(const QString &filePath)
{
    if (m_pending.remove(filePath) > 0) {
        rescheduleRetryTimer();
    }
}

void PhotoWatcher::clearPendingForDirectory(const QString &absDir)
{
    if (absDir.isEmpty() || m_pending.isEmpty()) {
        return;
    }
    const QString prefix = absDir + QLatin1Char('/');
    bool removed = false;
    for (auto it = m_pending.begin(); it != m_pending.end();) {
        if (it.key().startsWith(prefix)) {
            it = m_pending.erase(it);
            removed = true;
        } else {
            ++it;
        }
    }
    if (removed) {
        rescheduleRetryTimer();
    }
}

void PhotoWatcher::clearAllPending()
{
    m_pending.clear();
    m_retryTimer.stop();
}
