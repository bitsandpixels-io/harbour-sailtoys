#include "SystemdUserManager.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

#include <memory>

namespace {

const QLatin1String kSystemdService("org.freedesktop.systemd1");
const QLatin1String kSystemdManagerPath("/org/freedesktop/systemd1");
const QLatin1String kSystemdManagerInterface("org.freedesktop.systemd1.Manager");
const QLatin1String kSystemdUnitInterface("org.freedesktop.systemd1.Unit");
const QLatin1String kSystemdServiceInterface("org.freedesktop.systemd1.Service");
const QLatin1String kDBusPropertiesInterface("org.freedesktop.DBus.Properties");
const QLatin1String kIconDir("/usr/share/icons/hicolor/128x128/apps");

QString normalizedIconBase(const QString &fileName)
{
    QString base = QFileInfo(fileName).fileName();
    if (base.endsWith(QLatin1String(".png"), Qt::CaseInsensitive)) {
        base.chop(4);
    }
    return base;
}

QString formatExecStartValue(const QString &raw)
{
    const QString trimmed = raw.trimmed();
    if (!trimmed.startsWith(QLatin1Char('{'))) {
        return trimmed;
    }

    // systemd `show` prints ExecStart as:
    // { path=/usr/bin/foo ; argv[]=/usr/bin/foo --arg ; ignore_errors=no ; ... }
    const QRegularExpression argvRe(QStringLiteral("argv\\[\\]=([^;}\\n]+)"));
    const QRegularExpressionMatch argvMatch = argvRe.match(trimmed);
    if (argvMatch.hasMatch()) {
        return argvMatch.captured(1).trimmed();
    }

    const QRegularExpression pathRe(QStringLiteral("path=([^;}\\n]+)"));
    const QRegularExpressionMatch pathMatch = pathRe.match(trimmed);
    if (pathMatch.hasMatch()) {
        return pathMatch.captured(1).trimmed();
    }

    return trimmed;
}

QString formatTimestampVariant(const QVariant &value)
{
    if (!value.isValid()) {
        return QString();
    }
    if (value.type() == QVariant::String) {
        return value.toString();
    }
    bool ok = false;
    const quint64 usec = value.toULongLong(&ok);
    if (!ok || usec == 0) {
        return QString();
    }
    const QDateTime dt = QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(usec / 1000));
    return dt.isValid()
        ? dt.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
        : QString();
}

} // namespace

QDBusArgument &operator<<(QDBusArgument &argument, const SystemdUnitInfo &unit)
{
    argument.beginStructure();
    argument << unit.id
             << unit.description
             << unit.loadState
             << unit.activeState
             << unit.subState
             << unit.following
             << unit.unitPath
             << unit.jobId
             << unit.jobType
             << unit.jobPath;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, SystemdUnitInfo &unit)
{
    argument.beginStructure();
    argument >> unit.id
             >> unit.description
             >> unit.loadState
             >> unit.activeState
             >> unit.subState
             >> unit.following
             >> unit.unitPath
             >> unit.jobId
             >> unit.jobType
             >> unit.jobPath;
    argument.endStructure();
    return argument;
}

QDBusArgument &operator<<(QDBusArgument &argument, const SystemdUnitFileInfo &file)
{
    argument.beginStructure();
    argument << file.unitFilePath << file.state;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, SystemdUnitFileInfo &file)
{
    argument.beginStructure();
    argument >> file.unitFilePath >> file.state;
    argument.endStructure();
    return argument;
}

QDBusArgument &operator<<(QDBusArgument &argument, const SystemdExecStartEntry &entry)
{
    argument.beginStructure();
    argument << entry.path
             << entry.argv
             << entry.ignoreErrors
             << entry.startTimestamp
             << entry.startTimestampMonotonic
             << entry.exitTimestamp
             << entry.exitTimestampMonotonic
             << entry.pid
             << entry.exitCode
             << entry.exitStatus;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, SystemdExecStartEntry &entry)
{
    argument.beginStructure();
    argument >> entry.path
             >> entry.argv
             >> entry.ignoreErrors
             >> entry.startTimestamp
             >> entry.startTimestampMonotonic
             >> entry.exitTimestamp
             >> entry.exitTimestampMonotonic
             >> entry.pid
             >> entry.exitCode
             >> entry.exitStatus;
    argument.endStructure();
    return argument;
}

SystemdUserManager::SystemdUserManager(QObject *parent)
    : QObject(parent)
    , m_model(new ServiceModel(this))
    , m_refreshCoalesceTimer(new QTimer(this))
{
    registerDBusMetaTypes();

    m_refreshCoalesceTimer->setSingleShot(true);
    m_refreshCoalesceTimer->setTimerType(Qt::CoarseTimer);
    m_refreshCoalesceTimer->setInterval(200);
    connect(m_refreshCoalesceTimer, &QTimer::timeout, this, [this]() {
        refreshInternal(m_metadataDirty || m_unitFilesDirty || !m_unitFilesLoaded);
    });

    subscribeToSystemd();
}

SystemdUserManager::~SystemdUserManager()
{
    for (auto it = m_pendingJobs.begin(); it != m_pendingJobs.end(); ++it) {
        if (it->fallbackTimer) {
            it->fallbackTimer->stop();
            it->fallbackTimer->deleteLater();
        }
    }
    m_pendingJobs.clear();
    unsubscribeFromSystemd();
}

void SystemdUserManager::registerDBusMetaTypes()
{
    static bool registered = false;
    if (registered) {
        return;
    }
    registered = true;
    qDBusRegisterMetaType<SystemdUnitInfo>();
    qDBusRegisterMetaType<QList<SystemdUnitInfo>>();
    qDBusRegisterMetaType<SystemdUnitFileInfo>();
    qDBusRegisterMetaType<QList<SystemdUnitFileInfo>>();
    qDBusRegisterMetaType<SystemdExecStartEntry>();
    qDBusRegisterMetaType<QList<SystemdExecStartEntry>>();
}

void SystemdUserManager::subscribeToSystemd()
{
    if (m_systemdSubscribed) {
        return;
    }
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return;
    }

    bus.connect(kSystemdService,
                kSystemdManagerPath,
                kSystemdManagerInterface,
                QStringLiteral("UnitNew"),
                this,
                SLOT(onUnitNew(QString,QDBusObjectPath)));
    bus.connect(kSystemdService,
                kSystemdManagerPath,
                kSystemdManagerInterface,
                QStringLiteral("UnitRemoved"),
                this,
                SLOT(onUnitRemoved(QString,QDBusObjectPath)));
    bus.connect(kSystemdService,
                kSystemdManagerPath,
                kSystemdManagerInterface,
                QStringLiteral("JobRemoved"),
                this,
                SLOT(onJobRemoved(uint,QDBusObjectPath,QString,QString)));
    bus.connect(kSystemdService,
                kSystemdManagerPath,
                kSystemdManagerInterface,
                QStringLiteral("UnitFilesChanged"),
                this,
                SLOT(onUnitFilesChanged()));

    QDBusMessage msg = QDBusMessage::createMethodCall(
        kSystemdService,
        kSystemdManagerPath,
        kSystemdManagerInterface,
        QStringLiteral("Subscribe"));
    bus.call(msg, QDBus::NoBlock);
    m_systemdSubscribed = true;
}

void SystemdUserManager::unsubscribeFromSystemd()
{
    if (!m_systemdSubscribed) {
        return;
    }
    m_systemdSubscribed = false;

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return;
    }

    bus.disconnect(kSystemdService,
                   kSystemdManagerPath,
                   kSystemdManagerInterface,
                   QStringLiteral("UnitNew"),
                   this,
                   SLOT(onUnitNew(QString,QDBusObjectPath)));
    bus.disconnect(kSystemdService,
                   kSystemdManagerPath,
                   kSystemdManagerInterface,
                   QStringLiteral("UnitRemoved"),
                   this,
                   SLOT(onUnitRemoved(QString,QDBusObjectPath)));
    bus.disconnect(kSystemdService,
                   kSystemdManagerPath,
                   kSystemdManagerInterface,
                   QStringLiteral("JobRemoved"),
                   this,
                   SLOT(onJobRemoved(uint,QDBusObjectPath,QString,QString)));
    bus.disconnect(kSystemdService,
                   kSystemdManagerPath,
                   kSystemdManagerInterface,
                   QStringLiteral("UnitFilesChanged"),
                   this,
                   SLOT(onUnitFilesChanged()));

    QDBusMessage msg = QDBusMessage::createMethodCall(
        kSystemdService,
        kSystemdManagerPath,
        kSystemdManagerInterface,
        QStringLiteral("Unsubscribe"));
    bus.call(msg, QDBus::NoBlock);
}

void SystemdUserManager::maybeUnsubscribeWhenIdle()
{
    if (!m_appActive && m_pendingJobs.isEmpty() && m_inFlightControlCalls == 0) {
        unsubscribeFromSystemd();
    }
}

bool SystemdUserManager::shouldIgnoreRuntimeSignal(const QString &unitName) const
{
    if (m_metadataDirty || !m_iconsScanned) {
        return false;
    }
    const auto it = m_metaCache.constFind(unitName);
    if (it != m_metaCache.constEnd()) {
        return !it->isToy;
    }
    return !isToyUnit(unitName);
}

ServiceModel *SystemdUserManager::serviceModel() const
{
    return m_model;
}

bool SystemdUserManager::busy() const
{
    return m_busy;
}

QString SystemdUserManager::lastError() const
{
    return m_lastError;
}

QString SystemdUserManager::statusMessage() const
{
    return m_statusMessage;
}

bool SystemdUserManager::appActive() const
{
    return m_appActive;
}

void SystemdUserManager::setAppActive(bool active)
{
    if (m_appActive == active) {
        return;
    }
    m_appActive = active;
    emit appActiveChanged();

    if (!m_appActive) {
        if (m_refreshCoalesceTimer->isActive()) {
            m_refreshCoalesceTimer->stop();
        }
        m_pendingRefresh = true;
        maybeUnsubscribeWhenIdle();
        return;
    }

    subscribeToSystemd();
    if (m_pendingRefresh) {
        m_pendingRefresh = false;
        refresh();
    }
}

bool SystemdUserManager::pendingRefresh() const
{
    return m_pendingRefresh;
}

bool SystemdUserManager::metadataDirty() const
{
    return m_metadataDirty;
}

void SystemdUserManager::setBusy(bool busy)
{
    if (m_busy == busy) {
        return;
    }
    m_busy = busy;
    emit busyChanged();
}

void SystemdUserManager::setLastError(const QString &error)
{
    if (m_lastError == error) {
        return;
    }
    m_lastError = error;
    emit lastErrorChanged();
}

void SystemdUserManager::setStatusMessage(const QString &message)
{
    if (m_statusMessage == message) {
        return;
    }
    m_statusMessage = message;
    emit statusMessageChanged();
}

void SystemdUserManager::scheduleRefresh()
{
    if (!m_appActive) {
        m_pendingRefresh = true;
        return;
    }
    m_refreshCoalesceTimer->start();
}

void SystemdUserManager::onUnitNew(const QString &unitName, const QDBusObjectPath &)
{
    if (!unitName.endsWith(QLatin1String(".service"), Qt::CaseInsensitive)) {
        return;
    }
    if (shouldIgnoreRuntimeSignal(unitName)) {
        return;
    }
    scheduleRefresh();
}

void SystemdUserManager::onUnitRemoved(const QString &unitName, const QDBusObjectPath &)
{
    if (!unitName.endsWith(QLatin1String(".service"), Qt::CaseInsensitive)) {
        return;
    }
    if (shouldIgnoreRuntimeSignal(unitName)) {
        return;
    }
    scheduleRefresh();
}

void SystemdUserManager::onJobRemoved(uint,
                                      const QDBusObjectPath &jobPath,
                                      const QString &unitName,
                                      const QString &result)
{
    const QString path = jobPath.path();
    bool wasPending = false;
    if (!path.isEmpty() && m_pendingJobs.contains(path)) {
        const PendingJob job = m_pendingJobs.take(path);
        if (job.fallbackTimer) {
            job.fallbackTimer->stop();
            job.fallbackTimer->deleteLater();
        }
        wasPending = true;
        completeServiceAction(job.unitName,
                              job.action,
                              result == QLatin1String("done"),
                              result);
        maybeUnsubscribeWhenIdle();
    } else if (!path.isEmpty()) {
        if (m_recentCompletedJobs.size() >= 32) {
            m_recentCompletedJobs.clear();
        }
        m_recentCompletedJobs.insert(path, result);
    }

    if (!wasPending && unitName.endsWith(QLatin1String(".service"), Qt::CaseInsensitive)) {
        if (shouldIgnoreRuntimeSignal(unitName)) {
            return;
        }
        scheduleRefresh();
    }
}

void SystemdUserManager::onUnitFilesChanged()
{
    m_metadataDirty = true;
    m_unitFilesDirty = true;
    scheduleRefresh();
}

QString SystemdUserManager::formatDisplayName(const QString &unitName)
{
    QString name = unitName.trimmed();
    if (name.endsWith(QLatin1String(".service"), Qt::CaseInsensitive)) {
        name.chop(8);
    }
    const QLatin1String toyPrefix("harbour-sailtoys-");
    if (name.startsWith(toyPrefix, Qt::CaseInsensitive) && name.size() > toyPrefix.size()) {
        name = name.mid(toyPrefix.size());
    }
    return name;
}

QVector<ServiceUnit> SystemdUserManager::parseListUnitsOutput(const QString &output)
{
    QVector<ServiceUnit> units;
    const QStringList lines = output.split(QLatin1Char('\n'), QString::SkipEmptyParts);
    const QRegularExpression wsRe(QStringLiteral("\\s+"));

    for (const QString &rawLine : lines) {
        QString line = rawLine.trimmed();
        if (line.isEmpty()) {
            continue;
        }
        // Strip leading bullet symbol if present (unicode bullet or ASCII '*')
        if (line.startsWith(QChar(0x25CF)) || line.startsWith(QLatin1Char('*'))) {
            line = line.mid(1).trimmed();
        }

        const QStringList tokens = line.split(wsRe, QString::SkipEmptyParts);
        if (tokens.size() < 4) {
            continue;
        }

        const QString unitName = tokens.at(0);
        if (!unitName.endsWith(QLatin1String(".service"), Qt::CaseInsensitive)) {
            continue;
        }

        ServiceUnit u;
        u.unitName = unitName;
        u.displayName = formatDisplayName(unitName);
        u.loadState = tokens.at(1);
        u.activeState = tokens.at(2);
        u.subState = tokens.at(3);
        if (tokens.size() > 4) {
            u.description = QStringList(tokens.mid(4)).join(QLatin1Char(' '));
        }
        units.append(u);
    }
    return units;
}

QMap<QString, QString> SystemdUserManager::parseListUnitFilesOutput(const QString &output)
{
    QMap<QString, QString> unitFiles;
    const QStringList lines = output.split(QLatin1Char('\n'), QString::SkipEmptyParts);
    const QRegularExpression wsRe(QStringLiteral("\\s+"));

    for (const QString &rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty()) {
            continue;
        }
        const QStringList tokens = line.split(wsRe, QString::SkipEmptyParts);
        if (tokens.size() < 2) {
            continue;
        }
        const QString unitName = tokens.at(0);
        if (!unitName.endsWith(QLatin1String(".service"), Qt::CaseInsensitive)) {
            continue;
        }
        // Ignore template unit files ending in @.service
        if (unitName.endsWith(QLatin1String("@.service"), Qt::CaseInsensitive)) {
            continue;
        }
        unitFiles.insert(unitName, tokens.at(1));
    }
    return unitFiles;
}

QVector<ServiceUnit> SystemdUserManager::unitsFromDBus(const QList<SystemdUnitInfo> &dbusUnits)
{
    QVector<ServiceUnit> units;
    units.reserve(dbusUnits.size());

    for (const SystemdUnitInfo &info : dbusUnits) {
        if (!info.id.endsWith(QLatin1String(".service"), Qt::CaseInsensitive)) {
            continue;
        }
        ServiceUnit u;
        u.unitName = info.id;
        u.displayName = formatDisplayName(info.id);
        u.description = info.description;
        u.loadState = info.loadState;
        u.activeState = info.activeState;
        u.subState = info.subState;
        units.append(u);
    }
    return units;
}

QMap<QString, QString> SystemdUserManager::unitFilesFromDBus(
    const QList<SystemdUnitFileInfo> &dbusFiles,
    QMap<QString, QString> *fragmentPathsOut)
{
    QMap<QString, QString> unitFiles;
    for (const SystemdUnitFileInfo &info : dbusFiles) {
        const QString unitName = QFileInfo(info.unitFilePath).fileName();
        if (!unitName.endsWith(QLatin1String(".service"), Qt::CaseInsensitive)) {
            continue;
        }
        if (unitName.endsWith(QLatin1String("@.service"), Qt::CaseInsensitive)) {
            continue;
        }
        if (!unitFiles.contains(unitName)) {
            unitFiles.insert(unitName, info.state);
            if (fragmentPathsOut) {
                fragmentPathsOut->insert(unitName, info.unitFilePath);
            }
        }
    }
    return unitFiles;
}

QVector<ServiceUnit> SystemdUserManager::mergeUnits(const QVector<ServiceUnit> &loadedUnits,
                                                    const QMap<QString, QString> &unitFiles)
{
    QVector<ServiceUnit> merged;
    merged.reserve(loadedUnits.size() + unitFiles.size());

    QMap<QString, int> indexByName;
    for (const ServiceUnit &unit : loadedUnits) {
        ServiceUnit copy = unit;
        if (copy.displayName.isEmpty()) {
            copy.displayName = formatDisplayName(copy.unitName);
        }
        if (unitFiles.contains(copy.unitName)) {
            copy.unitFileState = unitFiles.value(copy.unitName);
        }
        indexByName.insert(copy.unitName, merged.size());
        merged.append(copy);
    }

    for (auto it = unitFiles.constBegin(); it != unitFiles.constEnd(); ++it) {
        if (indexByName.contains(it.key())) {
            continue;
        }
        ServiceUnit u;
        u.unitName = it.key();
        u.displayName = formatDisplayName(u.unitName);
        u.loadState = QStringLiteral("loaded");
        u.activeState = QStringLiteral("inactive");
        u.subState = QStringLiteral("dead");
        u.unitFileState = it.value();
        merged.append(u);
    }

    return merged;
}

QVariantMap SystemdUserManager::parseShowOutput(const QString &output)
{
    QMap<QString, QString> rawProps;
    const QStringList lines = output.split(QLatin1Char('\n'), QString::SkipEmptyParts);
    for (const QString &rawLine : lines) {
        const int eqIdx = rawLine.indexOf(QLatin1Char('='));
        if (eqIdx <= 0) {
            continue;
        }
        const QString key = rawLine.left(eqIdx).trimmed();
        const QString val = rawLine.mid(eqIdx + 1).trimmed();
        rawProps.insert(key, val);
    }

    const QString unitFileState = rawProps.value(QStringLiteral("UnitFileState"));
    const QString mainPidStr = rawProps.value(QStringLiteral("MainPID"));
    bool pidOk = false;
    const int mainPid = mainPidStr.toInt(&pidOk);

    QVariantMap result;
    result.insert(QStringLiteral("id"), rawProps.value(QStringLiteral("Id")));
    result.insert(QStringLiteral("description"), rawProps.value(QStringLiteral("Description")));
    result.insert(QStringLiteral("loadState"), rawProps.value(QStringLiteral("LoadState")));
    result.insert(QStringLiteral("activeState"), rawProps.value(QStringLiteral("ActiveState")));
    result.insert(QStringLiteral("subState"), rawProps.value(QStringLiteral("SubState")));
    result.insert(QStringLiteral("unitFileState"), unitFileState);
    result.insert(QStringLiteral("fragmentPath"), rawProps.value(QStringLiteral("FragmentPath")));
    result.insert(QStringLiteral("execStart"),
                  formatExecStartValue(rawProps.value(QStringLiteral("ExecStart"))));
    result.insert(QStringLiteral("mainPid"), pidOk ? mainPid : 0);
    result.insert(QStringLiteral("activeSince"),
                  rawProps.value(QStringLiteral("ActiveEnterTimestamp")));
    result.insert(QStringLiteral("canToggleEnable"),
                  unitFileState == QLatin1String("enabled")
                      || unitFileState == QLatin1String("disabled"));
    return result;
}

QString SystemdUserManager::parseExecStartVariant(const QVariant &value)
{
    if (!value.isValid()) {
        return QString();
    }
    if (value.type() == QVariant::String) {
        return formatExecStartValue(value.toString());
    }
    if (value.canConvert<QList<SystemdExecStartEntry>>()) {
        const QList<SystemdExecStartEntry> entries = value.value<QList<SystemdExecStartEntry>>();
        for (const SystemdExecStartEntry &entry : entries) {
            if (!entry.argv.isEmpty()) {
                return entry.argv.join(QLatin1Char(' '));
            }
            if (!entry.path.isEmpty()) {
                return entry.path;
            }
        }
    }
    if (value.canConvert<QDBusArgument>()) {
        const QDBusArgument arg = value.value<QDBusArgument>();
        if (arg.currentType() == QDBusArgument::ArrayType) {
            QList<SystemdExecStartEntry> entries;
            arg.beginArray();
            while (!arg.atEnd()) {
                SystemdExecStartEntry entry;
                arg >> entry;
                entries.append(entry);
            }
            arg.endArray();

            for (const SystemdExecStartEntry &entry : entries) {
                if (!entry.argv.isEmpty()) {
                    return entry.argv.join(QLatin1Char(' '));
                }
                if (!entry.path.isEmpty()) {
                    return entry.path;
                }
            }
        }
    }
    return QString();
}

QVariantMap SystemdUserManager::buildUnitDetailsMap(const QVariantMap &unitProps,
                                                    const QVariantMap &serviceProps)
{
    const QString unitFileState = unitProps.value(QStringLiteral("UnitFileState")).toString();
    const uint mainPid = serviceProps.value(QStringLiteral("MainPID")).toUInt();

    QVariantMap result;
    result.insert(QStringLiteral("id"), unitProps.value(QStringLiteral("Id")).toString());
    result.insert(QStringLiteral("description"),
                  unitProps.value(QStringLiteral("Description")).toString());
    result.insert(QStringLiteral("loadState"),
                  unitProps.value(QStringLiteral("LoadState")).toString());
    result.insert(QStringLiteral("activeState"),
                  unitProps.value(QStringLiteral("ActiveState")).toString());
    result.insert(QStringLiteral("subState"),
                  unitProps.value(QStringLiteral("SubState")).toString());
    result.insert(QStringLiteral("unitFileState"), unitFileState);
    result.insert(QStringLiteral("fragmentPath"),
                  unitProps.value(QStringLiteral("FragmentPath")).toString());
    result.insert(QStringLiteral("execStart"),
                  parseExecStartVariant(serviceProps.value(QStringLiteral("ExecStart"))));
    result.insert(QStringLiteral("mainPid"), static_cast<int>(mainPid));
    result.insert(QStringLiteral("activeSince"),
                  formatTimestampVariant(unitProps.value(QStringLiteral("ActiveEnterTimestamp"))));
    result.insert(QStringLiteral("canToggleEnable"),
                  unitFileState == QLatin1String("enabled")
                      || unitFileState == QLatin1String("disabled"));
    return result;
}

QStringList SystemdUserManager::iconCandidatesForUnit(const QString &unitName)
{
    QString base = unitName.trimmed();
    if (base.endsWith(QLatin1String(".service"), Qt::CaseInsensitive)) {
        base.chop(8);
    }
    if (base.isEmpty()) {
        return QStringList();
    }

    QStringList candidates;
    auto addCandidate = [&candidates](const QString &cand) {
        if (!cand.isEmpty() && !candidates.contains(cand)) {
            candidates.append(cand);
        }
    };

    addCandidate(base);
    if (base.endsWith(QLatin1String("-daemon"), Qt::CaseInsensitive)) {
        addCandidate(base.left(base.size() - 7));
    }

    const QLatin1String toyPrefix("harbour-sailtoys-");
    if (base.startsWith(toyPrefix, Qt::CaseInsensitive)) {
        const QString stripped = base.mid(toyPrefix.size());
        addCandidate(stripped);
        if (stripped.endsWith(QLatin1String("-daemon"), Qt::CaseInsensitive)) {
            const QString core = stripped.left(stripped.size() - 7);
            addCandidate(core);
            addCandidate(QStringLiteral("harbour-") + core);
        } else {
            addCandidate(QStringLiteral("harbour-") + stripped);
        }
    } else if (!base.startsWith(QLatin1String("harbour-"), Qt::CaseInsensitive)) {
        addCandidate(QStringLiteral("harbour-") + base);
        if (base.endsWith(QLatin1String("-daemon"), Qt::CaseInsensitive)) {
            addCandidate(QStringLiteral("harbour-") + base.left(base.size() - 7));
        }
    }

    return candidates;
}

bool SystemdUserManager::isToyUnit(const QString &unitName,
                                   const QString &unitFileContent,
                                   const QStringList &installedIcons)
{
    Q_UNUSED(installedIcons);
    const QString trimmedName = unitName.trimmed();
    if (trimmedName.compare(QLatin1String("harbour-sailtoys-ui.service"), Qt::CaseInsensitive) == 0) {
        return false;
    }
    if (trimmedName.startsWith(QLatin1String("harbour-sailtoys-"), Qt::CaseInsensitive)) {
        return true;
    }
    if (trimmedName.contains(QLatin1String("snapshare"), Qt::CaseInsensitive)) {
        return true;
    }
    if (unitFileContent.contains(QLatin1String("X-SailToys"), Qt::CaseInsensitive)) {
        return true;
    }

    return false;
}

QString SystemdUserManager::resolveUnitIcon(const QString &unitName,
                                            bool isToy,
                                            const QStringList &installedIcons,
                                            const QString &iconDir)
{
    if (!installedIcons.isEmpty()) {
        QMap<QString, QString> byLowerBase;
        for (const QString &entry : installedIcons) {
            const QString fileName = QFileInfo(entry).fileName();
            const QString base = normalizedIconBase(fileName);
            if (!base.isEmpty()) {
                byLowerBase.insert(base.toLower(), fileName);
            }
        }

        const QStringList candidates = iconCandidatesForUnit(unitName);
        for (const QString &cand : candidates) {
            const QString key = cand.toLower();
            if (byLowerBase.contains(key)) {
                QString fileName = byLowerBase.value(key);
                if (!fileName.endsWith(QLatin1String(".png"), Qt::CaseInsensitive)) {
                    fileName += QLatin1String(".png");
                }
                const QString fullPath = QDir(iconDir).filePath(fileName);
                return QUrl::fromLocalFile(fullPath).toString();
            }
        }
    }

    return isToy
        ? QStringLiteral("image://theme/icon-m-developer-mode")
        : QStringLiteral("image://theme/icon-m-service-devices");
}

QStringList SystemdUserManager::defaultToyDirs()
{
    const QString dataHome = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    QStringList dirs;
    if (!dataHome.isEmpty()) {
        dirs << QDir(dataHome).filePath(QStringLiteral("harbour-sailtoys/toys"));
    }
    dirs << QStringLiteral("/usr/share/harbour-sailtoys/toys")
         << QStringLiteral("/usr/local/share/harbour-sailtoys/toys");
    return dirs;
}

QString SystemdUserManager::resolveToyPage(const QString &unitName,
                                             const QString &unitFileContent,
                                             const QStringList &toyDirs)
{
    auto tryPagePath = [](const QString &candidatePath) -> QString {
        if (candidatePath.isEmpty()) {
            return QString();
        }
        const QFileInfo info(candidatePath);
        if (!info.exists() || !info.isFile()) {
            return QString();
        }
        if (!info.fileName().endsWith(QLatin1String(".qml"), Qt::CaseInsensitive)) {
            return QString();
        }
        return QUrl::fromLocalFile(info.absoluteFilePath()).toString();
    };

    if (!unitFileContent.isEmpty()) {
        const QStringList lines = unitFileContent.split(QLatin1Char('\n'), QString::SkipEmptyParts);
        for (const QString &rawLine : lines) {
            const QString line = rawLine.trimmed();
            if (line.startsWith(QLatin1String("X-SailToys-Page="))) {
                const QString target = line.mid(16).trimmed();
                if (target.isEmpty() || target.contains(QLatin1String(".."))) {
                    continue;
                }
                if (QFileInfo(target).isAbsolute()) {
                    const QString resolved = tryPagePath(target);
                    if (!resolved.isEmpty()) {
                        return resolved;
                    }
                } else {
                    for (const QString &dir : toyDirs) {
                        const QString resolved = tryPagePath(QDir(dir).filePath(target));
                        if (!resolved.isEmpty()) {
                            return resolved;
                        }
                    }
                }
            }
        }
    }

    const QStringList candidates = iconCandidatesForUnit(unitName);
    for (const QString &cand : candidates) {
        if (cand == QLatin1String("harbour-sailtoys")) {
            continue;
        }
        for (const QString &dir : toyDirs) {
            const QStringList relPaths = {
                cand + QStringLiteral("/MainPage.qml"),
                cand + QStringLiteral("/Page.qml"),
                cand + QStringLiteral(".qml")
            };
            for (const QString &rel : relPaths) {
                const QString resolved = tryPagePath(QDir(dir).filePath(rel));
                if (!resolved.isEmpty()) {
                    return resolved;
                }
            }
        }
    }

    return QString();
}

QStringList SystemdUserManager::scanInstalledAppIcons(const QString &iconDir)
{
    QDir dir(iconDir);
    if (!dir.exists()) {
        return QStringList();
    }
    return dir.entryList(QStringList() << QStringLiteral("*.png"), QDir::Files | QDir::Readable);
}

QHash<QString, QString> SystemdUserManager::buildIconMap(const QStringList &installedIcons)
{
    QHash<QString, QString> map;
    map.reserve(installedIcons.size());
    for (const QString &entry : installedIcons) {
        const QString fileName = QFileInfo(entry).fileName();
        const QString base = normalizedIconBase(fileName);
        if (!base.isEmpty()) {
            map.insert(base.toLower(), fileName);
        }
    }
    return map;
}

QHash<QString, QString> SystemdUserManager::scanToyPages(const QStringList &toyDirs)
{
    QHash<QString, QString> index;
    // Iterate in reverse so higher-priority earlier dirs overwrite later dirs.
    for (int i = toyDirs.size() - 1; i >= 0; --i) {
        const QDir dir(toyDirs.at(i));
        if (!dir.exists()) {
            continue;
        }
        const QFileInfoList entries = dir.entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot);
        for (const QFileInfo &fi : entries) {
            if (fi.isFile() && fi.fileName().endsWith(QLatin1String(".qml"), Qt::CaseInsensitive)) {
                QString stem = fi.fileName();
                stem.chop(4);
                index.insert(stem.toLower(), QUrl::fromLocalFile(fi.absoluteFilePath()).toString());
            } else if (fi.isDir()) {
                const QDir subDir(fi.absoluteFilePath());
                const QString mainQml = subDir.filePath(QStringLiteral("MainPage.qml"));
                const QString pageQml = subDir.filePath(QStringLiteral("Page.qml"));
                if (QFileInfo::exists(mainQml)) {
                    index.insert(fi.fileName().toLower(), QUrl::fromLocalFile(mainQml).toString());
                } else if (QFileInfo::exists(pageQml)) {
                    index.insert(fi.fileName().toLower(), QUrl::fromLocalFile(pageQml).toString());
                }
            }
        }
    }
    return index;
}

QString SystemdUserManager::resolveUnitIconFast(const QString &unitName,
                                                bool isToy,
                                                const QHash<QString, QString> &iconMap,
                                                const QString &iconDir)
{
    if (!isToy) {
        return QStringLiteral("image://theme/icon-m-service-devices");
    }
    if (!iconMap.isEmpty()) {
        const QStringList candidates = iconCandidatesForUnit(unitName);
        for (const QString &cand : candidates) {
            const auto it = iconMap.constFind(cand.toLower());
            if (it != iconMap.constEnd()) {
                QString fileName = it.value();
                if (!fileName.endsWith(QLatin1String(".png"), Qt::CaseInsensitive)) {
                    fileName += QLatin1String(".png");
                }
                return QUrl::fromLocalFile(QDir(iconDir).filePath(fileName)).toString();
            }
        }
    }
    return QStringLiteral("image://theme/icon-m-developer-mode");
}

QString SystemdUserManager::resolveToyPageFast(const QString &unitName,
                                               const QString &unitFileContent,
                                               const QHash<QString, QString> &toyPageIndex,
                                               const QStringList &toyDirs)
{
    if (!unitFileContent.isEmpty()
        && unitFileContent.contains(QLatin1String("X-SailToys-Page="))) {
        const QString explicitPage = resolveToyPage(unitName, unitFileContent, toyDirs);
        if (!explicitPage.isEmpty()) {
            return explicitPage;
        }
    }
    if (toyPageIndex.isEmpty()) {
        return QString();
    }
    const QStringList candidates = iconCandidatesForUnit(unitName);
    for (const QString &cand : candidates) {
        if (cand == QLatin1String("harbour-sailtoys")) {
            continue;
        }
        const auto it = toyPageIndex.constFind(cand.toLower());
        if (it != toyPageIndex.constEnd()) {
            return it.value();
        }
    }
    return QString();
}

QString SystemdUserManager::findUnitFilePath(const QString &unitName)
{
    const QString configHome = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    const QStringList searchDirs = {
        configHome + QStringLiteral("/systemd/user"),
        QStringLiteral("/etc/systemd/user"),
        QStringLiteral("/usr/local/lib/systemd/user"),
        QStringLiteral("/usr/lib/systemd/user"),
        QStringLiteral("/lib/systemd/user")
    };

    for (const QString &dir : searchDirs) {
        const QString candidate = QDir(dir).filePath(unitName);
        if (QFileInfo::exists(candidate)) {
            return candidate;
        }
    }
    return QString();
}

QString SystemdUserManager::readUnitFileText(const QString &path)
{
    if (path.isEmpty()) {
        return QString();
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QString();
    }
    return QString::fromUtf8(file.read(65536));
}

QString SystemdUserManager::extractDescriptionFromUnitFile(const QString &content)
{
    const QStringList lines = content.split(QLatin1Char('\n'), QString::SkipEmptyParts);
    for (const QString &line : lines) {
        const QString trimmed = line.trimmed();
        if (trimmed.startsWith(QLatin1String("Description="))) {
            return trimmed.mid(12).trimmed();
        }
    }
    return QString();
}

void SystemdUserManager::refresh()
{
    m_unitFilesDirty = true;
    refreshInternal(true);
}

void SystemdUserManager::refreshInternal(bool includeUnitFiles)
{
    if (m_appActive) {
        m_pendingRefresh = false;
    }
    if (m_refreshCoalesceTimer->isActive()) {
        m_refreshCoalesceTimer->stop();
    }

    const bool queryFiles = includeUnitFiles || m_unitFilesDirty || m_metadataDirty || !m_unitFilesLoaded;

    if (m_refreshInProgress) {
        m_refreshQueued = true;
        m_refreshQueuedIncludeFiles = m_refreshQueuedIncludeFiles || queryFiles;
        return;
    }

    m_refreshInProgress = true;
    m_refreshQueued = false;
    m_refreshQueuedIncludeFiles = false;
    m_refreshPendingCalls = queryFiles ? 2 : 1;
    m_refreshUnitsOk = false;
    m_refreshFilesOk = !queryFiles;
    m_refreshError.clear();
    m_pendingUnits.clear();
    if (queryFiles) {
        m_pendingUnitFiles.clear();
        m_pendingFragmentPaths.clear();
    } else {
        m_pendingUnitFiles = m_cachedUnitFiles;
        m_pendingFragmentPaths = m_cachedFragmentPaths;
    }

    setBusy(true);
    setLastError(QString());

    QDBusConnection bus = QDBusConnection::sessionBus();

    QDBusMessage listUnitsMsg = QDBusMessage::createMethodCall(
        kSystemdService,
        kSystemdManagerPath,
        kSystemdManagerInterface,
        QStringLiteral("ListUnits"));
    auto *unitsWatcher = new QDBusPendingCallWatcher(bus.asyncCall(listUnitsMsg), this);
    connect(unitsWatcher, &QDBusPendingCallWatcher::finished,
            this, [this, unitsWatcher]() {
        const QDBusPendingReply<QList<SystemdUnitInfo>> reply = *unitsWatcher;
        unitsWatcher->deleteLater();

        if (reply.isError()) {
            m_refreshError = reply.error().message();
        } else {
            m_refreshUnitsOk = true;
            m_pendingUnits = unitsFromDBus(reply.value());
        }

        if (--m_refreshPendingCalls == 0) {
            finishRefresh();
        }
    });

    if (queryFiles) {
        QDBusMessage listFilesMsg = QDBusMessage::createMethodCall(
            kSystemdService,
            kSystemdManagerPath,
            kSystemdManagerInterface,
            QStringLiteral("ListUnitFiles"));
        auto *filesWatcher = new QDBusPendingCallWatcher(bus.asyncCall(listFilesMsg), this);
        connect(filesWatcher, &QDBusPendingCallWatcher::finished,
                this, [this, filesWatcher]() {
            const QDBusPendingReply<QList<SystemdUnitFileInfo>> reply = *filesWatcher;
            filesWatcher->deleteLater();

            if (reply.isError()) {
                if (m_refreshError.isEmpty()) {
                    m_refreshError = reply.error().message();
                }
            } else {
                m_refreshFilesOk = true;
                m_pendingUnitFiles = unitFilesFromDBus(reply.value(), &m_pendingFragmentPaths);
                m_cachedUnitFiles = m_pendingUnitFiles;
                m_cachedFragmentPaths = m_pendingFragmentPaths;
                m_unitFilesLoaded = true;
                m_unitFilesDirty = false;
            }

            if (--m_refreshPendingCalls == 0) {
                finishRefresh();
            }
        });
    }
}

void SystemdUserManager::finishRefresh()
{
    m_refreshInProgress = false;

    if (!m_refreshUnitsOk && !m_refreshFilesOk) {
        setLastError(m_refreshError.isEmpty()
                         ? QStringLiteral("Failed to query systemd --user")
                         : m_refreshError);
    }

    QVector<ServiceUnit> merged = mergeUnits(m_pendingUnits, m_pendingUnitFiles);

    const QStringList toyDirs = defaultToyDirs();
    QHash<QString, UnitMetaCache> prevMetaCache;
    if (m_metadataDirty || !m_iconsScanned) {
        m_cachedInstalledIcons = scanInstalledAppIcons(kIconDir);
        m_iconByLowerBase = buildIconMap(m_cachedInstalledIcons);
        m_toyPageIndex = scanToyPages(toyDirs);
        m_iconsScanned = true;
        prevMetaCache = m_metaCache;
        m_metaCache.clear();
        m_metadataDirty = false;
    }

    for (ServiceUnit &unit : merged) {
        const auto cachedIt = m_metaCache.constFind(unit.unitName);
        if (cachedIt != m_metaCache.constEnd()) {
            unit.fragmentPath = cachedIt->fragmentPath;
            unit.isToy = cachedIt->isToy;
            unit.iconSource = cachedIt->iconSource;
            unit.uiPage = cachedIt->uiPage;
            if (unit.description.isEmpty()) {
                unit.description = cachedIt->description;
            }
            continue;
        }

        QString path = m_pendingFragmentPaths.value(unit.unitName);
        if (path.isEmpty()) {
            path = findUnitFilePath(unit.unitName);
        }
        const qint64 mtimeMs = path.isEmpty()
            ? -1
            : QFileInfo(path).lastModified().toMSecsSinceEpoch();

        const auto prevIt = prevMetaCache.constFind(unit.unitName);
        if (prevIt != prevMetaCache.constEnd()
            && prevIt->fragmentPath == path
            && prevIt->mtimeMs == mtimeMs) {
            UnitMetaCache reused = *prevIt;
            if (reused.uiPage.isEmpty() && !m_toyPageIndex.isEmpty()) {
                reused.uiPage = resolveToyPageFast(unit.unitName, QString(), m_toyPageIndex, toyDirs);
                if (!reused.uiPage.isEmpty()) {
                    reused.isToy = true;
                }
            }
            if (reused.isToy) {
                reused.iconSource = resolveUnitIconFast(unit.unitName, true, m_iconByLowerBase, kIconDir);
            }
            unit.fragmentPath = reused.fragmentPath;
            unit.isToy = reused.isToy;
            unit.iconSource = reused.iconSource;
            unit.uiPage = reused.uiPage;
            if (unit.description.isEmpty()) {
                unit.description = reused.description;
            }
            m_metaCache.insert(unit.unitName, reused);
            continue;
        }

        unit.fragmentPath = path;
        const QString content = readUnitFileText(path);
        if (unit.description.isEmpty() && !content.isEmpty()) {
            unit.description = extractDescriptionFromUnitFile(content);
        }
        unit.uiPage = resolveToyPageFast(unit.unitName, content, m_toyPageIndex, toyDirs);
        unit.isToy = isToyUnit(unit.unitName, content, m_cachedInstalledIcons) || !unit.uiPage.isEmpty();
        unit.iconSource = resolveUnitIconFast(unit.unitName, unit.isToy, m_iconByLowerBase, kIconDir);

        UnitMetaCache entry;
        entry.fragmentPath = unit.fragmentPath;
        entry.mtimeMs = mtimeMs;
        entry.isToy = unit.isToy;
        entry.iconSource = unit.iconSource;
        entry.uiPage = unit.uiPage;
        entry.description = unit.description;
        m_metaCache.insert(unit.unitName, entry);
    }

    m_model->setAllServices(merged);
    setStatusMessage(QStringLiteral("%1 SailToys services")
                         .arg(m_model->toyCount()));
    setBusy(false);
    emit refreshCompleted();

    if (m_refreshQueued) {
        const bool includeFiles = m_refreshQueuedIncludeFiles;
        m_refreshQueued = false;
        m_refreshQueuedIncludeFiles = false;
        refreshInternal(includeFiles);
    }
}

void SystemdUserManager::completeServiceAction(const QString &unitName,
                                               const QString &action,
                                               bool success,
                                               const QString &detail,
                                               bool unitFilesChanged)
{
    QString msg;
    if (success) {
        msg = QStringLiteral("%1: %2 succeeded").arg(unitName, action);
    } else if (!detail.isEmpty()) {
        msg = QStringLiteral("%1: %2 failed (%3)").arg(unitName, action, detail);
    } else {
        msg = QStringLiteral("%1: %2 failed").arg(unitName, action);
    }

    if (!success) {
        setLastError(msg);
    }
    setStatusMessage(msg);
    setBusy(false);

    if (unitFilesChanged) {
        m_unitFilesDirty = true;
    }
    if (m_appActive) {
        refreshInternal(unitFilesChanged);
    } else {
        m_pendingRefresh = true;
    }
    emit serviceActionCompleted(unitName, action, success, msg);
}

void SystemdUserManager::runUnitControlAction(const QString &unitName,
                                              const QString &action,
                                              const QString &dbusMethod)
{
    if (unitName.trimmed().isEmpty()) {
        return;
    }

    setBusy(true);
    setLastError(QString());

    QDBusMessage msg = QDBusMessage::createMethodCall(
        kSystemdService,
        kSystemdManagerPath,
        kSystemdManagerInterface,
        dbusMethod);
    msg << unitName << QStringLiteral("replace");

    ++m_inFlightControlCalls;
    auto *watcher = new QDBusPendingCallWatcher(
        QDBusConnection::sessionBus().asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished,
            this, [this, watcher, unitName, action]() {
        const QDBusPendingReply<QDBusObjectPath> reply = *watcher;
        watcher->deleteLater();
        m_inFlightControlCalls = qMax(0, m_inFlightControlCalls - 1);

        if (reply.isError()) {
            const QString errMsg = reply.error().message().trimmed().isEmpty()
                ? QStringLiteral("%1: %2 failed").arg(unitName, action)
                : reply.error().message().trimmed();
            setLastError(errMsg);
            setStatusMessage(errMsg);
            setBusy(false);
            if (m_appActive) {
                refreshInternal(false);
            } else {
                m_pendingRefresh = true;
            }
            emit serviceActionCompleted(unitName, action, false, errMsg);
            maybeUnsubscribeWhenIdle();
            return;
        }

        const QString jobPath = reply.value().path();
        if (jobPath.isEmpty() || jobPath == QLatin1String("/")) {
            completeServiceAction(unitName, action, true);
            maybeUnsubscribeWhenIdle();
            return;
        }

        if (m_recentCompletedJobs.contains(jobPath)) {
            const QString result = m_recentCompletedJobs.take(jobPath);
            completeServiceAction(unitName,
                                  action,
                                  result == QLatin1String("done"),
                                  result);
            maybeUnsubscribeWhenIdle();
            return;
        }

        // Cancellable safety fallback in case JobRemoved is missed (e.g. Subscribe failed).
        auto *fallbackTimer = new QTimer(this);
        fallbackTimer->setSingleShot(true);
        fallbackTimer->setTimerType(Qt::VeryCoarseTimer);
        fallbackTimer->setInterval(8000);
        connect(fallbackTimer, &QTimer::timeout, this, [this, jobPath]() {
            if (!m_pendingJobs.contains(jobPath)) {
                return;
            }
            const PendingJob job = m_pendingJobs.take(jobPath);
            if (job.fallbackTimer) {
                job.fallbackTimer->deleteLater();
            }
            completeServiceAction(job.unitName, job.action, true);
            maybeUnsubscribeWhenIdle();
        });
        m_pendingJobs.insert(jobPath, PendingJob{unitName, action, fallbackTimer});
        fallbackTimer->start();
    });
}

void SystemdUserManager::startService(const QString &unitName)
{
    runUnitControlAction(unitName, QStringLiteral("start"), QStringLiteral("StartUnit"));
}

void SystemdUserManager::stopService(const QString &unitName)
{
    runUnitControlAction(unitName, QStringLiteral("stop"), QStringLiteral("StopUnit"));
}

void SystemdUserManager::restartService(const QString &unitName)
{
    runUnitControlAction(unitName, QStringLiteral("restart"), QStringLiteral("RestartUnit"));
}

void SystemdUserManager::setServiceEnabled(const QString &unitName, bool enabled)
{
    if (unitName.trimmed().isEmpty()) {
        return;
    }

    const QString action = enabled ? QStringLiteral("enable") : QStringLiteral("disable");
    setBusy(true);
    setLastError(QString());

    QDBusMessage msg = QDBusMessage::createMethodCall(
        kSystemdService,
        kSystemdManagerPath,
        kSystemdManagerInterface,
        enabled ? QStringLiteral("EnableUnitFiles") : QStringLiteral("DisableUnitFiles"));
    if (enabled) {
        msg << QStringList{unitName} << false << true;
    } else {
        msg << QStringList{unitName} << false;
    }

    auto *watcher = new QDBusPendingCallWatcher(
        QDBusConnection::sessionBus().asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished,
            this, [this, watcher, unitName, action]() {
        const QDBusMessage reply = watcher->reply();
        watcher->deleteLater();

        if (reply.type() == QDBusMessage::ErrorMessage) {
            const QString errMsg = reply.errorMessage().trimmed().isEmpty()
                ? QStringLiteral("%1: %2 failed").arg(unitName, action)
                : reply.errorMessage().trimmed();
            setLastError(errMsg);
            setStatusMessage(errMsg);
            setBusy(false);
            if (m_appActive) {
                refreshInternal(true);
            } else {
                m_pendingRefresh = true;
            }
            emit serviceActionCompleted(unitName, action, false, errMsg);
            return;
        }

        // Reload systemd unit state so UnitFileState reflects enable/disable changes.
        QDBusMessage reloadMsg = QDBusMessage::createMethodCall(
            kSystemdService,
            kSystemdManagerPath,
            kSystemdManagerInterface,
            QStringLiteral("Reload"));
        auto *reloadWatcher = new QDBusPendingCallWatcher(
            QDBusConnection::sessionBus().asyncCall(reloadMsg), this);
        connect(reloadWatcher, &QDBusPendingCallWatcher::finished,
                this, [this, reloadWatcher, unitName, action]() {
            const QDBusMessage reloadReply = reloadWatcher->reply();
            reloadWatcher->deleteLater();

            const bool ok = (reloadReply.type() != QDBusMessage::ErrorMessage);
            m_unitFilesDirty = true;
            if (!ok) {
                const QString errMsg = reloadReply.errorMessage().trimmed().isEmpty()
                    ? QStringLiteral("%1: %2 failed").arg(unitName, action)
                    : reloadReply.errorMessage().trimmed();
                setLastError(errMsg);
                setStatusMessage(errMsg);
                setBusy(false);
                if (m_appActive) {
                    refreshInternal(true);
                } else {
                    m_pendingRefresh = true;
                }
                emit serviceActionCompleted(unitName, action, false, errMsg);
                return;
            }

            completeServiceAction(unitName, action, true, QString(), true);
        });
    });
}

void SystemdUserManager::getUnitDetails(const QString &unitName)
{
    if (unitName.trimmed().isEmpty()) {
        emit unitDetailsLoaded(unitName, QVariantMap());
        return;
    }

    QDBusConnection bus = QDBusConnection::sessionBus();
    QDBusMessage loadMsg = QDBusMessage::createMethodCall(
        kSystemdService,
        kSystemdManagerPath,
        kSystemdManagerInterface,
        QStringLiteral("LoadUnit"));
    loadMsg << unitName;

    auto *loadWatcher = new QDBusPendingCallWatcher(bus.asyncCall(loadMsg), this);
    connect(loadWatcher, &QDBusPendingCallWatcher::finished,
            this, [this, loadWatcher, unitName]() {
        const QDBusPendingReply<QDBusObjectPath> reply = *loadWatcher;
        loadWatcher->deleteLater();

        if (reply.isError()) {
            setLastError(reply.error().message().trimmed());
            emit unitDetailsLoaded(unitName, QVariantMap());
            return;
        }

        const QString unitPath = reply.value().path();
        if (unitPath.isEmpty()) {
            emit unitDetailsLoaded(unitName, QVariantMap());
            return;
        }

        struct UnitDetailsRequest {
            QString unitName;
            QVariantMap unitProps;
            QVariantMap serviceProps;
            int remaining = 2;
            bool hadError = false;
            QString errorMessage;
        };

        auto req = std::make_shared<UnitDetailsRequest>();
        req->unitName = unitName;

        QDBusConnection sessionBus = QDBusConnection::sessionBus();

        QDBusMessage unitPropsMsg = QDBusMessage::createMethodCall(
            kSystemdService,
            unitPath,
            kDBusPropertiesInterface,
            QStringLiteral("GetAll"));
        unitPropsMsg << QString(kSystemdUnitInterface);

        auto *unitPropsWatcher = new QDBusPendingCallWatcher(
            sessionBus.asyncCall(unitPropsMsg), this);
        connect(unitPropsWatcher, &QDBusPendingCallWatcher::finished,
                this, [this, unitPropsWatcher, req]() {
            const QDBusPendingReply<QVariantMap> propsReply = *unitPropsWatcher;
            unitPropsWatcher->deleteLater();

            if (propsReply.isError()) {
                req->hadError = true;
                req->errorMessage = propsReply.error().message().trimmed();
            } else {
                req->unitProps = propsReply.value();
            }

            if (--req->remaining == 0) {
                if (req->unitProps.isEmpty() && req->hadError) {
                    setLastError(req->errorMessage);
                    emit unitDetailsLoaded(req->unitName, QVariantMap());
                } else {
                    QVariantMap details = buildUnitDetailsMap(req->unitProps, req->serviceProps);
                    QString uiPage = m_metaCache.value(req->unitName).uiPage;
                    if (uiPage.isEmpty()) {
                        const QString frag = details.value(QStringLiteral("fragmentPath")).toString();
                        uiPage = resolveToyPage(req->unitName, readUnitFileText(frag));
                    }
                    details.insert(QStringLiteral("uiPage"), uiPage);
                    details.insert(QStringLiteral("hasUi"), !uiPage.isEmpty());
                    emit unitDetailsLoaded(req->unitName, details);
                }
            }
        });

        QDBusMessage servicePropsMsg = QDBusMessage::createMethodCall(
            kSystemdService,
            unitPath,
            kDBusPropertiesInterface,
            QStringLiteral("GetAll"));
        servicePropsMsg << QString(kSystemdServiceInterface);

        auto *servicePropsWatcher = new QDBusPendingCallWatcher(
            sessionBus.asyncCall(servicePropsMsg), this);
        connect(servicePropsWatcher, &QDBusPendingCallWatcher::finished,
                this, [this, servicePropsWatcher, req]() {
            const QDBusPendingReply<QVariantMap> propsReply = *servicePropsWatcher;
            servicePropsWatcher->deleteLater();

            if (propsReply.isError()) {
                req->hadError = true;
                if (req->errorMessage.isEmpty()) {
                    req->errorMessage = propsReply.error().message().trimmed();
                }
            } else {
                req->serviceProps = propsReply.value();
            }

            if (--req->remaining == 0) {
                if (req->unitProps.isEmpty() && req->hadError) {
                    setLastError(req->errorMessage);
                    emit unitDetailsLoaded(req->unitName, QVariantMap());
                } else {
                    QVariantMap details = buildUnitDetailsMap(req->unitProps, req->serviceProps);
                    QString uiPage = m_metaCache.value(req->unitName).uiPage;
                    if (uiPage.isEmpty()) {
                        const QString frag = details.value(QStringLiteral("fragmentPath")).toString();
                        uiPage = resolveToyPage(req->unitName, readUnitFileText(frag));
                    }
                    details.insert(QStringLiteral("uiPage"), uiPage);
                    details.insert(QStringLiteral("hasUi"), !uiPage.isEmpty());
                    emit unitDetailsLoaded(req->unitName, details);
                }
            }
        });
    });
}
