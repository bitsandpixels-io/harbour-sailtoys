#pragma once

#include "ServiceModel.h"
#include "ServiceUnit.h"

#include <QDBusArgument>
#include <QDBusObjectPath>
#include <QHash>
#include <QList>
#include <QMap>
#include <QObject>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

class QTimer;

struct SystemdUnitInfo
{
    QString id;
    QString description;
    QString loadState;
    QString activeState;
    QString subState;
    QString following;
    QDBusObjectPath unitPath;
    quint32 jobId = 0;
    QString jobType;
    QDBusObjectPath jobPath;
};

struct SystemdUnitFileInfo
{
    QString unitFilePath;
    QString state;
};

struct SystemdExecStartEntry
{
    QString path;
    QStringList argv;
    bool ignoreErrors = false;
    quint64 startTimestamp = 0;
    quint64 startTimestampMonotonic = 0;
    quint64 exitTimestamp = 0;
    quint64 exitTimestampMonotonic = 0;
    quint32 pid = 0;
    qint32 exitCode = 0;
    qint32 exitStatus = 0;
};

Q_DECLARE_METATYPE(SystemdUnitInfo)
Q_DECLARE_METATYPE(SystemdUnitFileInfo)
Q_DECLARE_METATYPE(SystemdExecStartEntry)
Q_DECLARE_METATYPE(QList<SystemdExecStartEntry>)

QDBusArgument &operator<<(QDBusArgument &argument, const SystemdUnitInfo &unit);
const QDBusArgument &operator>>(const QDBusArgument &argument, SystemdUnitInfo &unit);
QDBusArgument &operator<<(QDBusArgument &argument, const SystemdUnitFileInfo &file);
const QDBusArgument &operator>>(const QDBusArgument &argument, SystemdUnitFileInfo &file);
QDBusArgument &operator<<(QDBusArgument &argument, const SystemdExecStartEntry &entry);
const QDBusArgument &operator>>(const QDBusArgument &argument, SystemdExecStartEntry &entry);

class SystemdUserManager : public QObject
{
    Q_OBJECT
    Q_PROPERTY(ServiceModel *serviceModel READ serviceModel CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusMessageChanged)
    Q_PROPERTY(bool appActive READ appActive WRITE setAppActive NOTIFY appActiveChanged)

public:
    explicit SystemdUserManager(QObject *parent = nullptr);
    ~SystemdUserManager() override;

    ServiceModel *serviceModel() const;
    bool busy() const;
    QString lastError() const;
    QString statusMessage() const;
    bool appActive() const;
    void setAppActive(bool active);

    bool pendingRefresh() const;
    bool metadataDirty() const;

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void startService(const QString &unitName);
    Q_INVOKABLE void stopService(const QString &unitName);
    Q_INVOKABLE void restartService(const QString &unitName);
    Q_INVOKABLE void setServiceEnabled(const QString &unitName, bool enabled);
    Q_INVOKABLE void getUnitDetails(const QString &unitName);

    // Pure static parsing & classification helpers (deterministically unit-testable)
    static QString formatDisplayName(const QString &unitName);
    static QVector<ServiceUnit> parseListUnitsOutput(const QString &output);
    static QMap<QString, QString> parseListUnitFilesOutput(const QString &output);
    static QVector<ServiceUnit> unitsFromDBus(const QList<SystemdUnitInfo> &dbusUnits);
    static QMap<QString, QString> unitFilesFromDBus(const QList<SystemdUnitFileInfo> &dbusFiles,
                                                    QMap<QString, QString> *fragmentPathsOut = nullptr);
    static QVector<ServiceUnit> mergeUnits(const QVector<ServiceUnit> &loadedUnits,
                                           const QMap<QString, QString> &unitFiles);
    static QVariantMap parseShowOutput(const QString &output);
    static QVariantMap buildUnitDetailsMap(const QVariantMap &unitProps,
                                             const QVariantMap &serviceProps);
    static QString parseExecStartVariant(const QVariant &value);
    static QStringList iconCandidatesForUnit(const QString &unitName);
    static bool isToyUnit(const QString &unitName,
                          const QString &unitFileContent = QString(),
                          const QStringList &installedIcons = QStringList());
    static QString resolveUnitIcon(const QString &unitName,
                                   bool isToy,
                                   const QStringList &installedIcons = QStringList(),
                                   const QString &iconDir = QStringLiteral("/usr/share/icons/hicolor/128x128/apps"));
    static QStringList defaultToyDirs();
    static QString resolveToyPage(const QString &unitName,
                                  const QString &unitFileContent = QString(),
                                  const QStringList &toyDirs = defaultToyDirs());

signals:
    void busyChanged();
    void lastErrorChanged();
    void statusMessageChanged();
    void appActiveChanged();
    void refreshCompleted();
    void unitDetailsLoaded(const QString &unitName, const QVariantMap &details);
    void serviceActionCompleted(const QString &unitName,
                                const QString &action,
                                bool success,
                                const QString &message);

private slots:
    void onUnitNew(const QString &unitName, const QDBusObjectPath &unitPath);
    void onUnitRemoved(const QString &unitName, const QDBusObjectPath &unitPath);
    void onJobRemoved(uint id,
                      const QDBusObjectPath &jobPath,
                      const QString &unitName,
                      const QString &result);
    void onUnitFilesChanged();

private:
    struct UnitMetaCache {
        QString fragmentPath;
        qint64 mtimeMs = -1;
        bool isToy = false;
        QString iconSource;
        QString uiPage;
        QString description;
    };

    struct PendingJob {
        QString unitName;
        QString action;
        QTimer *fallbackTimer = nullptr;
    };

    void registerDBusMetaTypes();
    void subscribeToSystemd();
    void unsubscribeFromSystemd();
    void maybeUnsubscribeWhenIdle();
    bool shouldIgnoreRuntimeSignal(const QString &unitName) const;
    void scheduleRefresh();
    void refreshInternal(bool includeUnitFiles);
    void finishRefresh();
    void runUnitControlAction(const QString &unitName,
                              const QString &action,
                              const QString &dbusMethod);
    void completeServiceAction(const QString &unitName,
                               const QString &action,
                               bool success,
                               const QString &detail = QString(),
                               bool unitFilesChanged = false);

    void setBusy(bool busy);
    void setLastError(const QString &error);
    void setStatusMessage(const QString &message);

    static QStringList scanInstalledAppIcons(const QString &iconDir);
    static QHash<QString, QString> buildIconMap(const QStringList &installedIcons);
    static QHash<QString, QString> scanToyPages(const QStringList &toyDirs);
    static QString resolveUnitIconFast(const QString &unitName,
                                       bool isToy,
                                       const QHash<QString, QString> &iconMap,
                                       const QString &iconDir);
    static QString resolveToyPageFast(const QString &unitName,
                                      const QString &unitFileContent,
                                      const QHash<QString, QString> &toyPageIndex,
                                      const QStringList &toyDirs);
    static QString findUnitFilePath(const QString &unitName);
    static QString readUnitFileText(const QString &path);
    static QString extractDescriptionFromUnitFile(const QString &content);

    ServiceModel *m_model;
    QTimer *m_refreshCoalesceTimer;
    bool m_busy = false;
    bool m_appActive = true;
    bool m_systemdSubscribed = false;
    bool m_pendingRefresh = false;
    bool m_metadataDirty = true;
    bool m_unitFilesLoaded = false;
    bool m_unitFilesDirty = true;
    bool m_iconsScanned = false;
    QString m_lastError;
    QString m_statusMessage;

    QStringList m_cachedInstalledIcons;
    QHash<QString, QString> m_iconByLowerBase;
    QHash<QString, QString> m_toyPageIndex;
    QHash<QString, UnitMetaCache> m_metaCache;

    bool m_refreshInProgress = false;
    bool m_refreshQueued = false;
    bool m_refreshQueuedIncludeFiles = false;
    int m_refreshPendingCalls = 0;
    bool m_refreshUnitsOk = false;
    bool m_refreshFilesOk = false;
    QString m_refreshError;
    QVector<ServiceUnit> m_pendingUnits;
    QMap<QString, QString> m_pendingUnitFiles;
    QMap<QString, QString> m_pendingFragmentPaths;
    QMap<QString, QString> m_cachedUnitFiles;
    QMap<QString, QString> m_cachedFragmentPaths;

    int m_inFlightControlCalls = 0;
    QHash<QString, PendingJob> m_pendingJobs;
    QHash<QString, QString> m_recentCompletedJobs;
};
