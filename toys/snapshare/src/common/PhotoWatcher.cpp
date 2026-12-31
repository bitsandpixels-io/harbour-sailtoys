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
#include <sys/inotify.h>
#include <unistd.h>

namespace {
constexpr int kMaxRetryAttempts = 3;
constexpr int kRetryDelaysMs[kMaxRetryAttempts] = { 100, 400, 1000 };
constexpr uint32_t kWatchMask = IN_CLOSE_WRITE | IN_MOVED_TO | IN_DELETE_SELF | IN_MOVE_SELF;
} // namespace

PhotoWatcher::PhotoWatcher(QObject *parent)
    : QObject(parent)
{
    m_inotifyFd = ::inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (m_inotifyFd < 0) {
        qWarning() << "PhotoWatcher: inotify_init1 failed:" << errno;
        return;
    }

    m_notifier = new QSocketNotifier(m_inotifyFd, QSocketNotifier::Read, this);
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
        const QString cleanDir = QDir::cleanPath(rawDir.trimmed());
        if (!cleanDir.isEmpty() && !nextDirs.contains(cleanDir)) {
            nextDirs.append(cleanDir);
            absNextDirs.append(QDir(cleanDir).absolutePath());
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
            const QString prefix = removedDir + QLatin1Char('/');
            const QList<QString> pendingKeys = m_pending.keys();
            for (const QString &pendingPath : pendingKeys) {
                if (pendingPath.startsWith(prefix)) {
                    clearPending(pendingPath);
                }
            }
        }
    }

    QStringList activeDirs;
    for (const QString &cleanDir : nextDirs) {
        QDir dir(cleanDir);
        if (!dir.exists()) {
            dir.mkpath(QStringLiteral("."));
        }
        if (!dir.exists()) {
            continue;
        }
        const QString absPath = dir.absolutePath();
        activeDirs.append(cleanDir);

        bool alreadyWatched = false;
        for (auto it = m_wdToDir.constBegin(); it != m_wdToDir.constEnd(); ++it) {
            if (it.value() == absPath) {
                alreadyWatched = true;
                break;
            }
        }
        if (!alreadyWatched && m_inotifyFd >= 0) {
            const QByteArray encoded = QFile::encodeName(absPath);
            const int wd = ::inotify_add_watch(m_inotifyFd, encoded.constData(), kWatchMask);
            if (wd >= 0) {
                m_wdToDir.insert(wd, absPath);
            } else {
                qWarning() << "PhotoWatcher: inotify_add_watch failed for" << cleanDir << "errno:" << errno;
            }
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
                m_wdToDir.remove(event->wd);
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
}

void PhotoWatcher::handleCandidateFile(const QString &filePath)
{
    clearPending(filePath);

    const QFileInfo fi(filePath);
    if (!fi.exists() || !fi.isReadable()) {
        return;
    }

    if (!QImageReader::imageFormat(filePath).isEmpty()) {
        emit photoCaptured(filePath, detectMimeType(filePath));
        return;
    }

    scheduleRetry(filePath);
}

void PhotoWatcher::scheduleRetry(const QString &filePath)
{
    PendingEntry entry;
    entry.attempts = 0;
    entry.timer = new QTimer(this);
    entry.timer->setSingleShot(true);
    entry.timer->setTimerType(Qt::CoarseTimer);
    connect(entry.timer, &QTimer::timeout, this, [this, filePath]() {
        checkPendingFile(filePath);
    });
    m_pending.insert(filePath, entry);
    entry.timer->start(kRetryDelaysMs[0]);
}

void PhotoWatcher::checkPendingFile(const QString &filePath)
{
    auto it = m_pending.find(filePath);
    if (it == m_pending.end()) {
        return;
    }

    const QFileInfo fi(filePath);
    if (!fi.exists() || !fi.isReadable()) {
        clearPending(filePath);
        return;
    }

    if (!QImageReader::imageFormat(filePath).isEmpty()) {
        clearPending(filePath);
        emit photoCaptured(filePath, detectMimeType(filePath));
        return;
    }

    it->attempts += 1;
    if (it->attempts >= kMaxRetryAttempts) {
        clearPending(filePath);
        return;
    }

    it->timer->start(kRetryDelaysMs[it->attempts]);
}

void PhotoWatcher::clearPending(const QString &filePath)
{
    auto it = m_pending.find(filePath);
    if (it != m_pending.end()) {
        if (it->timer) {
            it->timer->stop();
            it->timer->deleteLater();
        }
        m_pending.erase(it);
    }
}

void PhotoWatcher::clearAllPending()
{
    for (auto it = m_pending.begin(); it != m_pending.end(); ++it) {
        if (it->timer) {
            it->timer->stop();
            it->timer->deleteLater();
        }
    }
    m_pending.clear();
}
